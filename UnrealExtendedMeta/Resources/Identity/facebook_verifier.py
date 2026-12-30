# Copyright Moon Punch Games. All Rights Reserved.
"""Optional trusted-host example. No HTTP routes, user database, account linking or gameplay grants."""
from dataclasses import dataclass, field
from hashlib import sha256
from http.client import HTTPSConnection
import json
import re
import secrets
import threading
import time
from urllib.parse import urlencode

import jwt


ISSUER = "https://www.facebook.com"
LOGIN_HOST = "limited.facebook.com"
KEYS_PATH = "/.well-known/oauth/openid/jwks/"
GRAPH_HOST = "graph.facebook.com"
DEBUG_PATH = "/v27.0/debug_token"
TTL_SECONDS = 180
MAX_REPLY = 128 * 1024


class Rejected(Exception):
    """Return the same public error for invalid credentials, service failure and stale sessions."""


def _require(ok):
    if not ok:
        raise Rejected("Facebook verification failed")


def _get(host, path, headers):
    # Default HTTPS certificate/hostname validation. Never follow redirects or log request targets.
    connection = HTTPSConnection(host, timeout=5)
    try:
        connection.request("GET", path, headers=headers)
        response = connection.getresponse()
        _require(response.status == 200)
        data = response.read(MAX_REPLY + 1)
        _require(len(data) <= MAX_REPLY)
        return json.loads(data)
    finally:
        connection.close()


@dataclass(frozen=True)
class Challenge:
    attempt: str = field(repr=False)
    raw_nonce: str | None = field(repr=False)


@dataclass(frozen=True)
class _Pending:
    attempt: str
    deadline: float
    expected_nonce: str | None


class FacebookVerifier:
    """Use one long-lived instance on a single server process. Binding is always supplied by the server."""

    def __init__(self, app_id, app_access_token=None, *, get=_get):
        _require(isinstance(app_id, str) and re.fullmatch(r"[1-9][0-9]{0,23}", app_id))
        self._app = app_id
        self._authorization = app_access_token
        self._get = get
        self._pending = {}
        self._lock = threading.Lock()

    def begin(self, binding, token_type):
        _require(isinstance(binding, str) and 0 < len(binding) <= 256)
        _require(token_type in ("AccessToken", "AuthenticationToken"))
        raw = secrets.token_hex(32) if token_type == "AuthenticationToken" else None
        digest = sha256(raw.encode("ascii")).hexdigest() if raw else None
        challenge = Challenge(secrets.token_hex(32), raw)
        with self._lock:
            now = time.monotonic()
            self._pending = {key: item for key, item in self._pending.items() if item.deadline > now}
            _require(binding in self._pending or len(self._pending) < 1024)
            self._pending[binding] = _Pending(challenge.attempt, now + TTL_SECONDS, digest)
        return challenge

    def cancel(self, binding):
        with self._lock:
            self._pending.pop(binding, None)

    def verify(self, binding, attempt, token):
        """Return only the verified Facebook app-scoped subject. Consume one attempt even on failure."""
        try:
            with self._lock:
                pending = self._pending.get(binding)
                _require(pending and isinstance(attempt, str) and secrets.compare_digest(pending.attempt, attempt))
                del self._pending[binding]
            _require(time.monotonic() < pending.deadline)
            _require(isinstance(token, str) and 0 < len(token) <= 16384 and token.isascii())
            if pending.expected_nonce is None:
                subject = self._classic(token)
            else:
                subject = self._limited(token, pending.expected_nonce)
            _require(time.monotonic() < pending.deadline)
            _require(isinstance(subject, str) and re.fullmatch(r"[1-9][0-9]{0,63}", subject))
            return subject
        except Exception:
            # A transport or JWT exception can contain credentials. Never return or log the cause.
            pass
        raise Rejected("Facebook verification failed")

    def _classic(self, token):
        _require(self._authorization and token.count(".") != 2)
        path = DEBUG_PATH + "?" + urlencode({"input_token": token})
        response = self._get(GRAPH_HOST, path, {"Authorization": "Bearer " + self._authorization})
        data = response["data"]
        _require("error" not in response and "error" not in data and data["is_valid"] is True)
        _require(data["app_id"] == self._app and not data.get("profile_id"))
        _require(data.get("type", "USER") == "USER")
        now = time.time()
        for key in ("expires_at", "data_access_expires_at"):
            _require(type(data[key]) is int and data[key] > now)
        return data["user_id"]

    def _limited(self, token, nonce):
        header = jwt.get_unverified_header(token)
        _require(header["alg"] == "RS256" and isinstance(header["kid"], str) and header["kid"])
        # The untrusted header selects only a key ID in the documented, pinned Meta key set.
        keys = self._get(LOGIN_HOST, KEYS_PATH, {})["keys"]
        matches = [key for key in keys if key["kid"] == header["kid"]]
        _require(len(matches) == 1)
        key = matches[0]
        _require(key["kty"] == "RSA" and key["alg"] == "RS256" and key["use"] == "sig")
        claims = jwt.decode(
            token, jwt.PyJWK.from_dict(key), algorithms=["RS256"], audience=self._app,
            issuer=ISSUER, options={"require": ["sub", "iss", "aud", "exp", "iat", "nonce"], "strict_aud": True},
        )
        _require(type(claims["exp"]) is int and type(claims["iat"]) is int)
        _require(isinstance(claims["nonce"], str) and secrets.compare_digest(nonce, claims["nonce"]))
        return claims["sub"]
