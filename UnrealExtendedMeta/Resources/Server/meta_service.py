# Copyright Moon Punch Games. All Rights Reserved.
"""Internal WSGI service for authenticated game servers. Python 3.11+, Linux.

One database per project/environment. Never mount on the public game API.
Use HTTPS on both sides. The deployment guide describes trust boundaries.
"""
from contextlib import closing, contextmanager
import hashlib
import hmac
import http.client
import json
import os
import re
import sqlite3
import time
from urllib.parse import urlencode

if os.name == "nt":
    import msvcrt
else:
    import fcntl


class Rejected(Exception):
    """Only static status codes cross the public error boundary."""

    def __init__(self, status=400):
        self.status = status


class Temporary(Rejected):
    def __init__(self):
        super().__init__(503)


def require(condition, status=400):
    if not condition:
        raise Rejected(status)


def text(value, max_len=256):
    return (isinstance(value, str) and 0 < len(value) <= max_len
            and value.isprintable() and value == value.strip())


def digits(value):
    return isinstance(value, str) and bool(re.fullmatch(r"[1-9][0-9]{0,31}", value))


def identifier(value):
    return (isinstance(value, str)
            and bool(re.fullmatch(r"[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}", value))
            and bool(value.strip("0-")))


def valid_purchase(value):
    return text(value) and bool(value.strip("0"))


def exact(obj, names):
    require(isinstance(obj, dict) and set(obj) == set(names.split()))


def json_number(value):
    # Some Unreal JSON writers serialize a whole number with a .0 suffix.
    if re.fullmatch(r"-?[0-9]+\.0+", value):
        return int(value.split(".")[0])
    raise Rejected()


def unique_keys(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs))
    return obj


def digest(value):
    return hashlib.sha256(value.encode()).hexdigest()


def graph(host, path, params, *, fetch=False, bearer=None):
    """Fixed origins only. Never follow a redirect, including a Graph paging URL."""
    method, body = "POST", None
    headers = {"Accept": "application/json"}
    if fetch:
        method, path = "GET", path + "?" + urlencode(params)
    elif bearer:
        headers.update({"Authorization": "Bearer " + bearer, "Content-Type": "application/json"})
        body = json.dumps(params, allow_nan=False).encode()
    else:
        headers["Content-Type"] = "application/x-www-form-urlencoded"
        body = urlencode(params).encode()
    try:
        with closing(http.client.HTTPSConnection(host, timeout=6)) as connection:
            connection.request(method, path, body, headers)
            response = connection.getresponse()
            if response.status in (408, 429) or response.status >= 500:
                raise Temporary()
            require(response.status == 200, 502)
            raw = response.read(1024 * 1024 + 1)
            require(len(raw) <= 1024 * 1024, 502)
            data = json.loads(raw, object_pairs_hook=unique_keys)
            require(isinstance(data, dict) and "error" not in data, 502)
            return data
    except (http.client.HTTPException, OSError):
        raise Temporary() from None
    except (ValueError, RecursionError):
        raise Rejected(502) from None


SCHEMA = """
CREATE TABLE IF NOT EXISTS requests (
 scope TEXT, request_id TEXT, seen INTEGER, PRIMARY KEY (scope,request_id)
);
CREATE TABLE IF NOT EXISTS proofs (proof TEXT PRIMARY KEY, seen INTEGER);
-- A row is the actual inventory credit. Never issue a second credit on HTTP success.
CREATE TABLE IF NOT EXISTS grants (
 app TEXT, purchase TEXT, account TEXT NOT NULL, sku TEXT NOT NULL,
 kind TEXT NOT NULL, units INTEGER NOT NULL, expires INTEGER NOT NULL,
 state TEXT NOT NULL, updated INTEGER NOT NULL, PRIMARY KEY (app,purchase)
);
CREATE INDEX IF NOT EXISTS inventory ON grants(app,account,sku);
CREATE TABLE IF NOT EXISTS decisions (
 app TEXT, subject TEXT, revision INTEGER NOT NULL, enabled INTEGER NOT NULL,
 boundary INTEGER NOT NULL, PRIMARY KEY(app,subject)
);
-- Never persist device context, tokens or payloads to retry a marketing event.
CREATE TABLE IF NOT EXISTS submissions (
 dataset TEXT, event TEXT, fingerprint TEXT NOT NULL, attempts INTEGER NOT NULL,
 state TEXT NOT NULL, updated INTEGER NOT NULL, PRIMARY KEY(dataset,event)
);
"""


class Store:
    def __init__(self, filename, clock=time.time):
        require(os.path.isabs(filename))
        self.filename, self.clock = filename, clock
        with closing(self.connect()) as db:
            db.execute("PRAGMA journal_mode=WAL")
            db.executescript(SCHEMA)

    def now(self):
        return int(self.clock())

    def connect(self):
        db = sqlite3.connect(self.filename, timeout=3)
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA synchronous=FULL")
        return db

    @contextmanager
    def transaction(self):
        with closing(self.connect()) as db, db:
            db.execute("BEGIN IMMEDIATE")
            yield db

    @contextmanager
    def serial(self, key):
        # Never keep a SQLite transaction open across remote I/O. All workers
        # use the same local filesystem and release the lock on file close.
        with open(self.filename + "." + digest(key)[:2] + ".lock", "a+b") as lock:
            if os.name == "nt":
                # Windows offline tests lock the same byte on every handle.
                lock.seek(0)
                try:
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                except PermissionError:
                    raise Rejected(409) from None
            else:
                try:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except BlockingIOError:
                    raise Rejected(409) from None
            yield

    def reserve(self, scope, request_id, timestamp):
        now = self.now()
        require(identifier(request_id) and digits(timestamp) and abs(int(timestamp) - now) <= 60)
        with self.transaction() as db:
            db.execute("DELETE FROM requests WHERE seen<?", (now - 180,))
            count = db.execute("SELECT COUNT(*) FROM requests WHERE scope=? AND seen>?",
                               (scope, now - 60)).fetchone()[0]
            require(count < 60, 429)
            result = db.execute("INSERT OR IGNORE INTO requests VALUES (?,?,?)", (scope, request_id, now))
            require(result.rowcount == 1, 409)

    def use_proof(self, nonce):
        with self.transaction() as db:
            db.execute("DELETE FROM proofs WHERE seen<?", (self.now() - 86400,))
            result = db.execute("INSERT OR IGNORE INTO proofs VALUES (?,?)", (digest(nonce), self.now()))
            require(result.rowcount == 1, 409)


class Quest:
    def __init__(self, store, app_id, app_secret, products, request=graph):
        require(digits(app_id) and text(app_secret, 1024) and isinstance(products, dict) and products)
        self.db, self.app, self.request = store, app_id, request
        self.token, self.products = "OC|" + app_id + "|" + app_secret, {}
        for sku, product in products.items():
            exact(product, "kind units")
            kind, units = product["kind"], product["units"]
            require(text(sku) and kind in ("durable", "consumable") and type(units) is int
                    and 1 <= units <= (1 if kind == "durable" else 1000000))
            self.products[sku] = (kind, units)

    def call(self, method, user, **extra):
        prefix = "/" if method == "user_nonce_validate" else "/" + self.app + "/"
        return self.request("graph.oculus.com", prefix + method,
                            dict(access_token=self.token, user_id=user, **extra),
                            fetch=method == "viewer_purchases")

    def owned(self, user, sku, expected):
        options = {"fields": "id,grant_time,expiration_time,item{sku}"}
        seen, found = set(), []
        for _ in range(32):
            page = self.call("viewer_purchases", user, **options)
            entries, paging = page.get("data"), page.get("paging", {})
            require(isinstance(entries, list) and isinstance(paging, dict), 502)
            for row in entries:
                require(isinstance(row, dict) and isinstance(row.get("item"), dict)
                        and text(row["item"].get("sku")), 502)
                if row["item"]["sku"] == sku:
                    # Reject a shared / ambiguous purchase, even alongside a valid row.
                    require(valid_purchase(row.get("id")), 409)
                    expires, granted = row.get("expiration_time"), row.get("grant_time")
                    require(type(expires) is int and 0 <= expires < 2**63 and type(granted) is int
                            and 0 <= granted <= self.db.now(), 502)
                    if not expires or expires > self.db.now():
                        found.append((row["id"], expires))
                else:
                    require(row.get("id") != expected, 409)
            if "next" not in paging or paging["next"] is None:
                require(len(found) <= 1, 409)
                return found[0][1] if found and found[0][0] == expected else None
            require(text(paging["next"], 8192), 502)
            cursors = paging.get("cursors")
            after = cursors.get("after") if isinstance(cursors, dict) else None
            require(text(after, 2048) and after not in seen, 502)
            seen.add(after)
            options["after"] = after
        raise Rejected(502)

    def reconcile(self, body):
        exact(body, "user_id nonce sku purchase_id")
        user, proof, sku, purchase = (body[k] for k in ("user_id", "nonce", "sku", "purchase_id"))
        require(digits(user) and text(proof, 4096) and text(sku) and sku in self.products
                and valid_purchase(purchase))
        kind, units = self.products[sku]
        with self.db.serial("|".join((self.app, user, sku))):
            self.db.use_proof(proof)
            require(self.call("user_nonce_validate", user, nonce=proof).get("is_valid") is True, 403)
            entitled = self.call("verify_entitlement", user).get("success")
            require(type(entitled) is bool, 502)
            key = (self.app, purchase)
            if not entitled:
                raise Rejected(403)
            expires = self.owned(user, sku, purchase)
            with self.db.transaction() as db:
                row = db.execute("SELECT * FROM grants WHERE app=? AND purchase=?", key).fetchone()
                if row:
                    require((row["account"], row["sku"], row["kind"]) == (user, sku, kind), 409)
                    if row["state"] == "consumed":
                        return "consumed"
                    if row["state"] in ("revoked", "review"):
                        return row["state"]
                if expires is None:
                    require(row is not None, 403)
                    # Absence alone after an interrupted consume proves neither success
                    # nor refund. Freeze the credit for explicit operator reconciliation.
                    state = "revoked" if kind == "durable" else "review"
                    self.set_state(db, key, state)
                    return state
                if not row:
                    # Persist the grant and the consume intent in one commit. A crash
                    # must never expose spendable units for an unconfirmed consume.
                    initial = "consuming" if kind == "consumable" else "granted"
                    db.execute("INSERT INTO grants VALUES (?,?,?,?,?,?,?,?,?)",
                               (*key, user, sku, kind, units, expires, initial, self.db.now()))
                else:
                    if row["state"] == "consuming":
                        self.set_state(db, key, "review")
                        return "review"
                    db.execute("UPDATE grants SET expires=? WHERE app=? AND purchase=?", (expires, *key))
                    if kind == "consumable":
                        self.set_state(db, key, "consuming")
                require(not expires or expires > self.db.now(), 409)
            if kind == "durable":
                return "granted"
            # Grant already committed. Fresh proof + exact single-ID read on every
            # reconciliation. Never automatically retry an ambiguous consume.
            try:
                confirmed = self.call("consume_entitlement", user, sku=sku).get("success") is True
            except Rejected:
                confirmed = False
            state = "consumed" if confirmed else "review"
            with self.db.transaction() as db:
                self.set_state(db, key, state)
            return state

    def set_state(self, db, key, state):
        db.execute("UPDATE grants SET state=?, updated=? WHERE app=? AND purchase=?",
                   (state, self.db.now(), *key))

    def inventory(self, user, sku):
        """Authoritative credits for a verified and currently entitled Horizon user."""
        with closing(self.db.connect()) as db:
            total = db.execute("""
                SELECT COALESCE(SUM(units),0) FROM grants
                WHERE app=? AND account=? AND sku=? AND kind=?
                  AND ((kind='durable' AND state='granted') OR (kind='consumable' AND state='consumed'))
                  AND (expires=0 OR expires>?)""",
                (self.app, user, sku, self.products[sku][0], self.db.now())).fetchone()[0]
            return min(1, total) if self.products[sku][0] == "durable" else total

    def resolve(self, user, sku, purchase, state):
        """Operator-only after independent reconciliation. No HTTP route."""
        require(state in ("revoked", "consumed", "granted"))
        with self.db.serial("|".join((self.app, user, sku))), self.db.transaction() as db:
            row = db.execute("SELECT kind,state FROM grants WHERE app=? AND account=? AND sku=? AND purchase=?",
                             (self.app, user, sku, purchase)).fetchone()
            require(row and (state == "revoked" or (row["kind"] == "consumable"
                    and row["state"] in ("consuming", "review"))), 409)
            self.set_state(db, (self.app, purchase), state)


class Mobile:
    """Server-owned conversions only. No SDK fan-out, installs, Quest or arbitrary fields."""

    def __init__(self, store, app_id, dataset, version, token, packages, *, test_code=None,
                 production=False, request=graph, sleep=time.sleep):
        require(digits(app_id) and digits(dataset) and text(version)
                and re.fullmatch(r"v[1-9][0-9]*\.0", version) and text(token, 4096))
        require(isinstance(packages, dict) and packages and set(packages) <= {"a2", "i2"})
        require(all(text(v) and re.fullmatch(r"[A-Za-z0-9._-]+", v) for v in packages.values()))
        require((production and not test_code) or (not production and text(test_code, 128)))
        self.db, self.app, self.dataset, self.packages = store, app_id, dataset, packages
        self.request, self.sleep = request, sleep
        self.path, self.token, self.test_code = f"/{version}/{dataset}/events", token, test_code

    def subject(self, body):
        require(body["app_id"] == self.app and identifier(body["anon_id"])
                and type(body["revision"]) is int and 0 < body["revision"] < 2**63)
        return self.app, digest(body["anon_id"])

    def decide(self, body):
        exact(body, "app_id anon_id revision authorized")
        key, enabled = self.subject(body), body["authorized"]
        require(type(enabled) is bool)
        with self.db.transaction() as db:
            # A timed-out acknowledgement can be retried with a fresh HTTP request
            # ID. Only the identical decision may reuse a revision. Keep its cutoff.
            previous = db.execute("SELECT revision,enabled FROM decisions WHERE app=? AND subject=?",key).fetchone()
            if previous and previous["revision"] == body["revision"]:
                require(previous["enabled"] == enabled, 409)
                return "updated"
            updated = db.execute("""
                INSERT INTO decisions VALUES (?,?,?,?,?)
                ON CONFLICT(app,subject) DO UPDATE SET
                    revision=excluded.revision, enabled=excluded.enabled, boundary=excluded.boundary
                WHERE excluded.revision>decisions.revision
                """, (*key, body["revision"], enabled, self.db.now()))
            require(updated.rowcount == 1, 409)
        return "updated"

    def authorize(self, db, subject, body):
        row = db.execute("SELECT * FROM decisions WHERE app=? AND subject=?", subject).fetchone()
        require(row and row["enabled"] and row["revision"] == body["revision"]
                and row["boundary"] < body["event_time"] <= self.db.now()
                and self.db.now() - body["event_time"] <= 86400, 403)

    def payload(self, body):
        name = body.get("event_name")
        require(name in ("CompleteRegistration", "Purchase"))
        exact(body, "app_id anon_id revision event_time event_name event_id platform os_version tracking"
              + (" cents currency" if name == "Purchase" else ""))
        platform = body["platform"]
        require(text(platform) and platform in self.packages and body["tracking"] is True
                and identifier(body["event_id"]) and type(body["event_time"]) is int
                and text(body["os_version"], 32) and re.fullmatch(r"[0-9]+(\.[0-9]+){0,3}", body["os_version"]))
        # Only minimum device context. Positions 0 and 4 are mandatory. Preserve
        # all 16 positions and never synthesize missing device characteristics.
        extinfo = [platform, self.packages[platform], "", "", body["os_version"]] + [""] * 11
        event = dict(event_name=name, event_time=body["event_time"], event_id=body["event_id"],
                     action_source="app", user_data={"anon_id": body["anon_id"]},
                     app_data=dict(advertiser_tracking_enabled=1, application_tracking_enabled=1,
                                   extinfo=extinfo))
        if name == "Purchase":
            require(type(body["cents"]) is int and 1 <= body["cents"] <= 100000000
                    and body["currency"] in ("USD", "EUR", "GBP", "CAD", "AUD"))
            event["custom_data"] = {"currency": body["currency"], "value": body["cents"] / 100}
        result = {"data": [event]}
        if self.test_code:
            result["test_event_code"] = self.test_code
        return result

    def submit(self, body):
        payload = self.payload(body)
        key, subject = (self.dataset, body["event_id"]), self.subject(body)
        fingerprint = digest(json.dumps(body, sort_keys=True))
        with self.db.serial("|".join(key)):
            while True:
                with self.db.transaction() as db:
                    self.authorize(db, subject, body)
                    db.execute("DELETE FROM submissions WHERE updated<?", (self.db.now() - 172800,))
                    old = db.execute("SELECT * FROM submissions WHERE dataset=? AND event=?", key).fetchone()
                    attempts = 0
                    if old:
                        require(hmac.compare_digest(old["fingerprint"], fingerprint), 409)
                        if old["state"] == "sent":
                            return "sent"
                        require(old["state"] != "failed", 502)
                        attempts = old["attempts"]
                    require(attempts < 3, 503)
                    attempts += 1
                    db.execute("INSERT OR REPLACE INTO submissions VALUES (?,?,?,?,?,?)",
                               (*key, fingerprint, attempts, "pending", self.db.now()))
                try:
                    result = self.request("graph.facebook.com", self.path, payload, bearer=self.token)
                    require(type(result.get("events_received")) is int and result["events_received"] == 1, 502)
                    state = "sent"
                except Temporary:
                    if attempts >= 3:
                        raise
                    self.sleep(2 ** (attempts - 1))
                    continue
                except Rejected:
                    state = "failed"
                with self.db.transaction() as db:
                    db.execute("UPDATE submissions SET state=?, updated=? WHERE dataset=? AND event=?",
                               (state, self.db.now(), *key))
                require(state == "sent", 502)
                return "sent"


class Service:
    """Bearer tokens belong to separate trusted services, never to individual players."""

    def __init__(self, store, routes):
        keys = [key for key, handler in routes.values()]
        require(routes and len(set(keys)) == len(keys)
                and all(text(key, 256) and key.isascii() and " " not in key and len(key) >= 32 for key in keys))
        self.db, self.routes = store, routes

    def dispatch(self, environ):
        route = environ.get("PATH_INFO")
        require(environ.get("wsgi.url_scheme") == "https" and environ.get("REQUEST_METHOD") == "POST"
                and not environ.get("QUERY_STRING") and route in self.routes)
        key, handler = self.routes[route]
        auth = environ.get("HTTP_AUTHORIZATION", "")
        require(auth.isascii() and hmac.compare_digest(auth, "Bearer " + key), 401)
        self.db.reserve(route, environ.get("HTTP_X_REQUEST_ID"), environ.get("HTTP_X_TIMESTAMP"))
        size = environ.get("CONTENT_LENGTH")
        require(digits(size) and int(size) <= 8192 and
                environ.get("CONTENT_TYPE", "").split(";")[0] == "application/json")
        raw = environ["wsgi.input"].read(int(size))
        require(len(raw) == int(size))
        try:
            body = json.loads(raw.decode("utf-8"), object_pairs_hook=unique_keys,
                              parse_float=json_number, parse_constant=json_number)
        except (ValueError, RecursionError):
            raise Rejected() from None
        require(isinstance(body, dict))
        return handler(body)

    def __call__(self, environ, start_response):
        try:
            state = self.dispatch(environ)
            code = 200
        except Rejected as exc:
            state, code = "rejected", exc.status
        except Exception:
            # Do not propagate exception text, URLs, proofs, payloads or Graph error bodies.
            state, code = "unavailable", 503
        start_response(f"{code} " + ("OK" if code == 200 else "Error"),
                       [("Content-Type", "application/json"), ("Cache-Control", "no-store")])
        return [json.dumps({"state": state}).encode()]


def create_app():
    env = os.environ
    store, routes = Store(env["EMETA_DATABASE"]), {}
    if env.get("EMETA_VERIFY_PURCHASES") == "1":
        quest = Quest(store, env["EMETA_QUEST_APP"], env["EMETA_QUEST_SECRET"],
                      json.loads(env["EMETA_PRODUCTS"], object_pairs_hook=unique_keys))
        routes["/v1/quest/reconcile"] = env["EMETA_COMMERCE_KEY"], quest.reconcile
    if env.get("EMETA_CONVERSIONS") == "1":
        mobile = Mobile(store, env["EMETA_MOBILE_APP"], env["EMETA_DATASET"],
                        env["EMETA_GRAPH_VERSION"], env["EMETA_GRAPH_TOKEN"],
                        json.loads(env["EMETA_MOBILE_PACKAGES"], object_pairs_hook=unique_keys),
                        test_code=env.get("EMETA_TEST_EVENT_CODE"),
                        production=env.get("EMETA_ALLOW_PRODUCTION") == "1")
        routes["/v1/mobile/decision"] = env["EMETA_DECISION_KEY"], mobile.decide
        routes["/v1/mobile/event"] = env["EMETA_EVENTS_KEY"], mobile.submit
    return Service(store, routes)
