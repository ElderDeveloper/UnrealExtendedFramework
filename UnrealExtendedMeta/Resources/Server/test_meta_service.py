# Copyright Moon Punch Games. All Rights Reserved.
"""No network, credentials or engine required. Run python3 -B -m unittest -v."""
import io
import json
import os
import tempfile
import unittest
from unittest.mock import Mock, patch
from uuid import uuid4

from meta_service import Mobile, Quest, Rejected, Service, Store, Temporary, graph


def uid():
    return str(uuid4())


def item(receipt="p-one", sku="Gems", expires=0):
    return {"id": receipt, "grant_time": 100, "expiration_time": expires, "item": {"sku": sku}}


class Fixture(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.now = 1800000000
        self.filename = os.path.join(temp.name, "test.db")
        self.store = Store(self.filename, lambda: self.now)
        self.rows, self.calls = [item()], []
        self.pages = None
        self.entitled = self.valid = True
        self.consume = lambda: {"success": True}
        self.products = {"Gems": {"kind": "consumable", "units": 50},
                         "Hat": {"kind": "durable", "units": 1}}
        self.quest = self.new_quest()
        self.receipt = dict(user_id="90", nonce=uid(), sku="Gems", purchase_id="p-one")
        self.send = Mock(return_value={"events_received": 1})
        self.mobile = Mobile(self.store, "123", "777", "v27.0", "dummy", {"i2": "com.test.phone", "a2": "com.test.phone"},
                             test_code="TEST", request=self.send, sleep=lambda seconds: None)
        self.decision = dict(app_id="123", anon_id=uid(), revision=1, authorized=True)
        self.event = dict(app_id="123", anon_id=self.decision["anon_id"], revision=1, platform="i2",
                          os_version="18.1.2", event_time=self.now + 1, event_id=uid(), event_name="Purchase",
                          tracking=True, cents=499, currency="USD")

    def new_quest(self):
        return Quest(Store(self.filename, lambda: self.now), "20", "dummy", self.products, self.vendor)

    def vendor(self, host, path, params, *, fetch):
        self.assertEqual(host, "graph.oculus.com")
        self.assertEqual(params["access_token"], "OC|20|dummy")
        self.calls.append(path)
        self.assertEqual(fetch, path == "/20/viewer_purchases")
        if path == "/user_nonce_validate":
            return {"is_valid": self.valid}
        if path == "/20/verify_entitlement":
            self.assertNotIn("sku", params)
            return {"success": self.entitled}
        if path == "/20/viewer_purchases":
            if self.pages is not None:
                return self.pages[params.get("after")]
            return {"data": self.rows}
        self.assertEqual(path, "/20/consume_entitlement")
        self.assertEqual(set(params), {"access_token", "user_id", "sku"})
        return self.consume()

    def grant(self, **overrides):
        return self.quest.reconcile({**self.receipt, "nonce": uid(), **overrides})

    def allow(self):
        self.mobile.decide(self.decision)
        self.now += 2


class Commerce(Fixture):
    def test_page_and_idempotent_restart(self):
        self.pages = {None: {"data": [item("other", "Hat")],
                             "paging": {"next": "https://invalid.example", "cursors": {"after": "abc"}}},
                      "abc": {"data": self.rows}}
        self.assertEqual(self.grant(), "consumed")
        self.assertEqual(self.calls, ["/user_nonce_validate", "/20/verify_entitlement",
                                      "/20/viewer_purchases", "/20/viewer_purchases", "/20/consume_entitlement"])
        self.quest, self.pages, self.rows = self.new_quest(), None, []
        self.assertEqual(self.grant(), "consumed")
        self.assertEqual(self.calls.count("/20/consume_entitlement"), 1)
        self.assertEqual(self.quest.inventory("90", "Gems"), 50)

    def test_duplicate_nonce_invalid_user_and_missing_grant(self):
        self.valid = False
        with self.assertRaises(Rejected):
            self.quest.reconcile(self.receipt)
        self.valid = True
        with self.assertRaises(Rejected):
            self.quest.reconcile(self.receipt)
        self.assertEqual(self.calls, ["/user_nonce_validate"])
        self.entitled = False
        with self.assertRaises(Rejected):
            self.grant()
        for user in ["0", "01", 3, None]:
            with self.assertRaises(Rejected):
                self.grant(user_id=user)
        self.assertNotIn("/20/viewer_purchases", self.calls)

    def test_ambiguous_expired_and_case_sensitive(self):
        for rows in [[item("0")], [item("0000")], [item(None)], [item(4)], [item("A")],
                     [item(), item("B")], [item(expires=self.now)], [item(sku="gems")], [item(), {}]]:
            self.rows = rows
            with self.assertRaises(Rejected):
                self.grant()
        self.assertNotIn("/20/consume_entitlement", self.calls)

    def test_repeating_cursor_never_credits(self):
        self.pages = {key: {"data": [], "paging": {"next": "next", "cursors": {"after": "same"}}}
                      for key in [None, "same"]}
        with self.assertRaises(Rejected):
            self.grant()
        self.assertEqual(self.quest.inventory("90", "Gems"), 0)

    def test_user_spoof_and_sku_substitution(self):
        self.grant()
        with self.assertRaises(Rejected):
            self.grant(user_id="91")
        self.rows = [item(sku="Hat")]
        with self.assertRaises(Rejected):
            self.grant(sku="Hat")

    def test_timeout_then_second_purchase(self):
        self.consume = Mock(side_effect=Temporary())
        self.assertEqual(self.grant(), "review")
        self.consume = Mock(return_value={"success": True})
        self.rows = [item("p-two")]
        self.assertEqual(self.grant(), "review")
        self.consume.assert_not_called()
        self.assertEqual(self.grant(purchase_id="p-two"), "consumed")
        self.assertEqual(self.quest.inventory("90", "Gems"), 50)
        self.quest.resolve("90", "Gems", "p-one", "consumed")
        self.assertEqual(self.quest.inventory("90", "Gems"), 100)
        self.quest.resolve("90", "Gems", "p-one", "revoked")
        self.assertEqual(self.quest.inventory("90", "Gems"), 50)

    def test_crash_after_commit_before_consume(self):
        self.consume = Mock(side_effect=RuntimeError("process stopped"))
        with self.assertRaises(RuntimeError):
            self.grant()
        self.quest = self.new_quest()
        self.assertEqual(self.grant(), "review")
        self.quest.resolve("90", "Gems", "p-one", "granted")
        self.assertEqual(self.quest.inventory("90", "Gems"), 0)
        self.consume = Mock(return_value={"success": True})
        self.assertEqual(self.grant(), "consumed")
        self.assertEqual(self.quest.inventory("90", "Gems"), 50)

    def test_grant_is_reserved_until_consume_confirmed(self):
        def consume():
            observer = self.new_quest()
            with observer.db.transaction() as db:
                row = db.execute("SELECT units,state FROM grants WHERE purchase='p-one'").fetchone()
                self.assertEqual(tuple(row), (50, "consuming"))
            self.assertEqual(observer.inventory("90","Gems"), 0)
            return {"success": True}
        self.consume = consume
        self.assertEqual(self.grant(), "consumed")
        self.assertEqual(self.new_quest().inventory("90","Gems"), 50)

    def test_changing_product_kind_cannot_reinterpret_credits(self):
        self.grant()
        self.products["Gems"] = {"kind":"durable", "units":1}
        self.assertEqual(self.new_quest().inventory("90","Gems"), 0)

    def test_concurrent_same_user_and_sku(self):
        def overlapping():
            with self.assertRaises(Rejected) as err:
                self.new_quest().reconcile(self.receipt)
            self.assertEqual(err.exception.status, 409)
            return {"success": True}
        self.consume = overlapping
        self.assertEqual(self.grant(), "consumed")
        self.assertEqual(self.quest.inventory("90", "Gems"), 50)

    def test_serial_releases_after_interrupted_request(self):
        other = Store(self.filename)
        with self.assertRaises(Temporary):
            with self.store.serial("purchase-1"):
                with self.assertRaises(Rejected) as err:
                    with other.serial("purchase-1"):
                        self.fail("A concurrent worker entered the critical section")
                self.assertEqual(err.exception.status, 409)
                raise Temporary()
        with other.serial("purchase-1"):
            pass

    def test_refund_and_expiry(self):
        self.rows = [item(sku="Hat", expires=self.now + 2)]
        self.assertEqual(self.grant(sku="Hat"), "granted")
        self.assertEqual(self.quest.inventory("90", "Hat"), 1)
        self.now += 3
        self.assertEqual(self.quest.inventory("90", "Hat"), 0)
        self.rows = []
        self.assertEqual(self.grant(sku="Hat"), "revoked")
        self.assertNotIn("/20/consume_entitlement", self.calls)


class Measurement(Fixture):
    def test_lost_decision_ack_and_conflicting_retry(self):
        self.allow()
        self.assertEqual(self.mobile.decide(self.decision), "updated")
        self.assertEqual(self.mobile.submit(self.event), "sent")
        with self.assertRaises(Rejected):
            self.mobile.decide(dict(self.decision, authorized=False))
        revoked = dict(self.decision, authorized=False, revision=2)
        self.mobile.decide(revoked)
        self.assertEqual(self.mobile.decide(revoked), "updated")
        with self.assertRaises(Rejected):
            self.mobile.decide(self.decision)
        with self.assertRaises(Rejected):
            self.mobile.submit(dict(self.event,event_id=uid(),revision=2))
        self.send.assert_called_once()

    def test_app_event_and_deduplication(self):
        self.allow()
        self.assertEqual(self.mobile.submit(self.event), "sent")
        self.assertEqual(self.mobile.submit(self.event), "sent")
        self.send.assert_called_once()
        (host, path, payload), kwargs = self.send.call_args
        self.assertEqual((host, path, kwargs), ("graph.facebook.com", "/v27.0/777/events", {"bearer": "dummy"}))
        event = payload["data"][0]
        self.assertEqual(payload["test_event_code"], "TEST")
        self.assertEqual(event["action_source"], "app")
        self.assertEqual(event["app_data"]["extinfo"], ["i2", "com.test.phone", "", "", "18.1.2"] + [""] * 11)
        self.assertEqual(event["user_data"], {"anon_id": self.event["anon_id"]})
        self.assertEqual(event["custom_data"], {"currency": "USD", "value": 4.99})
        with self.assertRaises(Rejected):
            self.mobile.submit(dict(self.event, cents=599))

    def test_preconsent_and_regrant(self):
        self.now += 2
        with self.assertRaises(Rejected):
            self.mobile.submit(self.event)
        self.allow()
        self.mobile.decide(dict(self.decision, authorized=False, revision=2))
        self.mobile.decide(dict(self.decision, revision=3))
        for rev in (1, 2, 3):
            with self.assertRaises(Rejected):
                self.mobile.submit(dict(self.event, revision=rev))
        self.send.assert_not_called()

    def test_bad_context_and_privacy(self):
        self.allow()
        for changes in [dict(sku="Gems"), dict(platform="Quest"), dict(user_id="20"), dict(tracking=False),
                        dict(event_name="Install"), dict(currency="XYZ"), dict(cents=True), dict(cents=-1),
                        dict(os_version="user@example.test"), dict(event_time=self.now + 1),
                        dict(app_id="20"), dict(anon_id="20"), dict(email="private"), dict(revision=0)]:
            with self.assertRaises(Rejected):
                self.mobile.submit({**self.event, **changes})
        self.now += 86400
        with self.assertRaises(Rejected):
            self.mobile.submit(self.event)
        self.send.assert_not_called()

    def test_revocation_during_retry(self):
        self.allow()
        self.send.side_effect = Temporary()
        self.mobile.sleep = lambda _: self.mobile.decide(dict(self.decision, authorized=False, revision=2))
        with self.assertRaises(Rejected):
            self.mobile.submit(self.event)
        self.send.assert_called_once()

    def test_throttle_then_success(self):
        self.allow()
        self.send.side_effect = [Temporary(), {"events_received": 1}]
        self.assertEqual(self.mobile.submit(self.event), "sent")
        self.assertEqual(self.send.call_count, 2)
        self.assertEqual(self.send.call_args_list[0], self.send.call_args_list[1])

    def test_permanent_error_and_attempt_limit(self):
        self.allow()
        for exc, limit in [(Rejected(502), 1), (Temporary(), 3)]:
            self.send.reset_mock()
            self.send.side_effect = exc
            event = dict(self.event, event_id=uid())
            for _ in range(2):
                with self.assertRaises(Rejected):
                    self.mobile.submit(event)
            self.assertEqual(self.send.call_count, limit)

    def test_registration_android(self):
        self.allow()
        event = dict(self.event, platform="a2", event_name="CompleteRegistration")
        del event["cents"], event["currency"]
        self.assertEqual(self.mobile.submit(event), "sent")
        self.assertNotIn("custom_data", self.send.call_args.args[2]["data"][0])


class Transport(Fixture):
    def request(self, key="a", path="/v1/quest/reconcile", request=None, body=None, scheme="https"):
        routes = {"/v1/quest/reconcile": ("a"*32, self.quest.reconcile),
                  "/v1/mobile/event": ("b"*32, self.mobile.submit)}
        raw = json.dumps(self.receipt).encode() if body is None else body
        env = dict(PATH_INFO=path, HTTP_AUTHORIZATION="Bearer " + key*32, HTTP_X_REQUEST_ID=request or uid(),
                   HTTP_X_TIMESTAMP=str(self.now), CONTENT_TYPE="application/json", CONTENT_LENGTH=str(len(raw)),
                   REQUEST_METHOD="POST")
        env.update({"wsgi.input": io.BytesIO(raw), "wsgi.url_scheme": scheme})
        start = Mock()
        result = b"".join(Service(self.store, routes)(env, start))
        self.assertNotIn(self.receipt["nonce"].encode(), result)
        return int(start.call_args.args[0].split()[0])

    def test_scopes_replay_and_payload(self):
        self.assertEqual(self.request(key="b"), 401)
        self.assertEqual(self.request(scheme="http"), 400)
        self.assertEqual(self.request(body=b'{"x":2,"x":3}'), 400)
        self.assertEqual(self.request(body=b"("*9000), 400)
        name = uid()
        self.assertEqual(self.request(request=name), 200)
        self.assertEqual(self.request(request=name), 409)

    def test_limit_and_stale_timestamp(self):
        with self.assertRaises(Rejected):
            self.store.reserve("test", uid(), str(self.now - 61))
        for _ in range(60):
            self.store.reserve("test", uid(), str(self.now))
        with self.assertRaises(Rejected) as err:
            self.store.reserve("test", uid(), str(self.now))
        self.assertEqual(err.exception.status, 429)

    @patch("meta_service.http.client.HTTPSConnection")
    def test_vendor_http_classification_and_redaction(self, connector):
        conn = connector.return_value
        response = conn.getresponse.return_value
        for status, expected in [(302, 502), (401, 502), (429, 503), (503, 503)]:
            response.status = status
            with self.assertRaises(Rejected) as error:
                graph("graph.oculus.com", "/user_nonce_validate", {"nonce": "fixture-secret"})
            self.assertEqual(error.exception.status, expected)
            self.assertNotIn("fixture-secret", str(error.exception))
        conn.request.side_effect = TimeoutError()
        with self.assertRaises(Temporary):
            graph("graph.facebook.com", "/v27.0/100/events", {}, bearer="test")
