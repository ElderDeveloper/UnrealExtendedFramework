# Copyright Moon Punch Games. All Rights Reserved.
"""Network-free trusted-host checks with an ephemeral signing key and injected transport."""
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import time
import unittest
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit

from cryptography.hazmat.primitives.asymmetric import rsa
import jwt

from facebook_verifier import FacebookVerifier, Rejected, ISSUER, KEYS_PATH, LOGIN_HOST, GRAPH_HOST, DEBUG_PATH


class VerificationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.signer = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        cls.other = rsa.generate_private_key(public_exponent=65537, key_size=2048)

    def setUp(self):
        self.now = int(time.time())
        public = jwt.algorithms.RSAAlgorithm.to_jwk(self.signer.public_key(), as_dict=True)
        self.keys = [dict(public, kid="unit", alg="RS256", use="sig")]
        self.data = dict(app_id="123", is_valid=True, type="USER", user_id="456",
                         expires_at=self.now + 120, data_access_expires_at=self.now + 240)
        self.calls = []

        def get(host, path, headers):
            self.calls.append((host, path, headers))
            if host == LOGIN_HOST:
                return {"keys": self.keys}
            return {"data": self.data}
        self.verifier = FacebookVerifier("123", "app-test", get=get)

    def issue(self, signer=None, **changes):
        challenge = self.verifier.begin("session-A", "AuthenticationToken")
        nonce = sha256(challenge.raw_nonce.encode("ascii")).hexdigest()
        payload = dict(iss=ISSUER, sub="456", aud="123", iat=self.now, exp=self.now + 120, nonce=nonce)
        token = jwt.encode({**payload, **changes}, signer or self.signer, algorithm="RS256", headers={"kid": "unit"})
        return challenge.attempt, token

    def test_limited_binding_and_replay(self):
        attempt, token = self.issue()
        with self.assertRaises(Rejected):
            self.verifier.verify("session-B", attempt, token)
        self.assertEqual(self.verifier.verify("session-A", attempt, token), "456")
        with self.assertRaises(Rejected):
            self.verifier.verify("session-A", attempt, token)
        self.assertEqual(self.calls, [(LOGIN_HOST, KEYS_PATH, {})])

    def test_rejected_limited_claims(self):
        for changes in ({"aud": "999"}, {"aud": ["123"]}, {"iss": "https://example.invalid"},
                        {"exp": self.now - 1}, {"nonce": "other"}, {"sub": ""}, {"signer": self.other}):
            with self.subTest(field=next(iter(changes))), self.assertRaises(Rejected):
                self.verifier.verify("session-A", *self.issue(**changes))

    def test_unknown_or_ambiguous_signing_key(self):
        for keys in [[], self.keys + self.keys]:
            self.keys = keys
            with self.assertRaises(Rejected):
                self.verifier.verify("session-A", *self.issue())

    def test_classic_transport(self):
        challenge = self.verifier.begin("session-A", "AccessToken")
        self.assertIsNone(challenge.raw_nonce)
        self.assertEqual(self.verifier.verify("session-A", challenge.attempt, "token+/&"), "456")
        host, path, headers = self.calls[0]
        self.assertEqual((host, urlsplit(path).path), (GRAPH_HOST, DEBUG_PATH))
        self.assertEqual(parse_qs(urlsplit(path).query), {"input_token": ["token+/&"]})
        self.assertEqual(headers, {"Authorization": "Bearer app-test"})

    def test_classic_rejections(self):
        for field, value in [("type", "PAGE"), ("app_id", "124"), ("is_valid", False), ("expires_at", 0),
                             ("data_access_expires_at", self.now - 1), ("profile_id", "7"), ("user_id", None)]:
            with self.subTest(field=field), patch.dict(self.data, {field: value}), self.assertRaises(Rejected):
                challenge = self.verifier.begin("session-A", "AccessToken")
                self.verifier.verify("session-A", challenge.attempt, "opaque")

    def test_no_oidc_token_sent_to_graph(self):
        _, token = self.issue()
        challenge = self.verifier.begin("session-A", "AccessToken")
        with self.assertRaises(Rejected):
            self.verifier.verify("session-A", challenge.attempt, token)
        self.assertEqual(self.calls, [])

    def test_stale_cancelled_and_expired_attempts(self):
        old, token = self.issue()
        attempt, fresh = self.issue()
        with self.assertRaises(Rejected):
            self.verifier.verify("session-A", old, token)
        self.verifier.cancel("session-A")
        with self.assertRaises(Rejected):
            self.verifier.verify("session-A", attempt, fresh)
        with patch("facebook_verifier.time.monotonic", return_value=0):
            expired, token = self.issue()
        with patch("facebook_verifier.time.monotonic", return_value=181), self.assertRaises(Rejected):
            self.verifier.verify("session-A", expired, token)
        self.assertFalse(self.calls)

    def test_concurrent_attempt_consumed_once(self):
        attempt, token = self.issue()
        def submit(_):
            try:
                return self.verifier.verify("session-A", attempt, token)
            except Rejected:
                return None
        with ThreadPoolExecutor(max_workers=2) as pool:
            self.assertCountEqual(pool.map(submit, range(2)), ["456", None])
        self.assertEqual(len(self.calls), 1)

    def test_failure_redacted_and_consumed(self):
        def failure(*_):
            raise OSError("sensitive-token")
        self.verifier = FacebookVerifier("123", "app-test", get=failure)
        challenge = self.verifier.begin("session-A", "AccessToken")
        for _ in range(2):
            with self.assertRaises(Rejected) as result:
                self.verifier.verify("session-A", challenge.attempt, "sensitive-token")
            self.assertNotIn("sensitive-token", str(result.exception))
            self.assertIsNone(result.exception.__context__)


if __name__ == "__main__":
    unittest.main()
