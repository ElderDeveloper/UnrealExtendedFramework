# Copyright Moon Punch Games. All Rights Reserved.
"""Exercise the real WSGI factory, scopes, request shapes, ledger and HTTP encoding offline."""
from contextlib import ExitStack
from io import BytesIO
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch
from urllib.parse import parse_qs, urlsplit
from uuid import uuid4

from meta_service import create_app, Store


class ServiceRoutes(unittest.TestCase):
    def setUp(self):
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        directory = Path(self.stack.enter_context(tempfile.TemporaryDirectory()))
        self.clock = 1800000000
        self.db = str(directory/"ledger.db")
        self.keys = {"/v1/quest/reconcile":"Q"*32, "/v1/mobile/decision":"D"*32, "/v1/mobile/event":"E"*32}
        self.stack.enter_context(patch.dict(os.environ, {
            "EMETA_DATABASE": self.db, "EMETA_VERIFY_PURCHASES":"1","EMETA_CONVERSIONS":"1",
            "EMETA_QUEST_APP":"100","EMETA_QUEST_SECRET":"fixture-secret",
            "EMETA_PRODUCTS":json.dumps({"Gems":{"kind":"consumable","units":3}}),
            "EMETA_MOBILE_APP":"200", "EMETA_DATASET":"300","EMETA_GRAPH_VERSION":"v27.0",
            "EMETA_GRAPH_TOKEN":"fixture-graph", "EMETA_TEST_EVENT_CODE":"TEST",
            "EMETA_MOBILE_PACKAGES":json.dumps({"a2":"com.game.phone"}),
            "EMETA_COMMERCE_KEY":self.keys["/v1/quest/reconcile"],
            "EMETA_DECISION_KEY":self.keys["/v1/mobile/decision"],
            "EMETA_EVENTS_KEY":self.keys["/v1/mobile/event"],
        },clear=True))
        self.stack.enter_context(patch.object(Store, "now", lambda _: self.clock))
        self.connect = self.stack.enter_context(patch("meta_service.http.client.HTTPSConnection"))
        self.app = create_app()

    def invoke(self, route, body, key=None, expected=200):
        raw=json.dumps(body).encode()
        env = {"REQUEST_METHOD":"POST", "PATH_INFO":route, "QUERY_STRING":"",
               "CONTENT_TYPE":"application/json", "CONTENT_LENGTH":str(len(raw)), "wsgi.input":BytesIO(raw),
               "wsgi.url_scheme":"https","HTTP_AUTHORIZATION":"Bearer "+(key or self.keys[route]),
               "HTTP_X_REQUEST_ID":str(uuid4()),"HTTP_X_TIMESTAMP":str(self.clock)}
        start = Mock()
        reply = b"".join(self.app(env,start))
        self.assertEqual(int(start.call_args.args[0].split()[0]),expected)
        self.assertIn(("Cache-Control","no-store"),start.call_args.args[1])
        parsed=json.loads(reply)
        self.assertEqual(set(parsed), {"state"})
        return parsed["state"]

    def replies(self,*rows):
        response=self.connect.return_value.getresponse.return_value
        response.status=200
        response.read.side_effect=[json.dumps(row).encode() for row in rows]

    def test_two_pages_with_untrusted_next_url(self):
        receipt={"sku":"Gems","purchase_id":"opaque1","nonce":"fixture nonce+A/","user_id":"900"}
        self.replies({"is_valid":True},{"success":True},
                     {"data":[],"paging":{"next":"https://invalid.example","cursors":{"after":"cursor+/"}}},
                     {"data":[{"id":"opaque1","grant_time":self.clock,"expiration_time":0,"item":{"sku":"Gems"}}]},
                     {"success":True})
        self.assertEqual(self.invoke("/v1/quest/reconcile",receipt), "consumed")
        self.assertEqual(self.invoke("/v1/quest/reconcile",receipt,expected=409), "rejected")
        self.assertEqual([c.args[0] for c in self.connect.call_args_list],["graph.oculus.com"]*5)
        calls=self.connect.return_value.request.call_args_list
        self.assertEqual([(c.args[0],urlsplit(c.args[1]).path) for c in calls],[
            ("POST","/user_nonce_validate"),("POST","/100/verify_entitlement"),
            ("GET","/100/viewer_purchases"),("GET","/100/viewer_purchases"),("POST","/100/consume_entitlement")])
        self.assertEqual(parse_qs(calls[0].args[2].decode())["nonce"],[receipt["nonce"]])
        self.assertEqual(parse_qs(urlsplit(calls[3].args[1]).query)["after"],["cursor+/"])
        self.assertEqual(parse_qs(calls[4].args[2].decode())["sku"],["Gems"])
        with self.app.db.transaction() as db:
            self.assertEqual(tuple(db.execute("SELECT state,units FROM grants").fetchone()), ("consumed",3))
            self.assertNotIn(receipt["nonce"], "".join(db.iterdump()))

    def test_mobile_scopes_and_restart(self):
        identity={"app_id":"200","anon_id":str(uuid4()),"revision":1.0}
        auth=dict(identity,authorized=True)
        decision="/v1/mobile/decision"
        submit="/v1/mobile/event"
        self.assertEqual(self.invoke(decision,auth,key=self.keys[submit],expected=401),"rejected")
        self.assertEqual(self.invoke(decision,auth),"updated")
        self.clock+=1
        body=dict(identity,platform="a2",tracking=True,event_name="Purchase",event_id=str(uuid4()),
                  currency="USD",cents=55.0,os_version="16",event_time=float(self.clock))
        self.replies({"events_received":1})
        self.assertEqual(self.invoke(submit,body),"sent")
        self.app=create_app()
        self.assertEqual(self.invoke(submit,body),"sent")
        self.connect.assert_called_once_with("graph.facebook.com",timeout=6)
        method,path,payload,headers=self.connect.return_value.request.call_args.args
        self.assertEqual((method,path,headers["Authorization"]),("POST","/v27.0/300/events","Bearer fixture-graph"))
        event=json.loads(payload)["data"][0]
        self.assertEqual(event["custom_data"],{"value":0.55,"currency":"USD"})
        self.assertEqual(event["app_data"]["extinfo"][:5],["a2","com.game.phone","","","16"])
        with self.app.db.transaction() as db:
            dump="".join(db.iterdump())
            for forbidden in ("fixture-graph",identity["anon_id"],"com.game.phone"):
                self.assertNotIn(forbidden,dump)

    def test_disable_routes_and_unknown_errors(self):
        os.environ["EMETA_VERIFY_PURCHASES"]="0"
        self.app=create_app()
        self.assertEqual(self.invoke("/v1/quest/reconcile",{},expected=400),"rejected")
        self.connect.assert_not_called()
