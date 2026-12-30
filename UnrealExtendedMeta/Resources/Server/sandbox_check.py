# Copyright Moon Punch Games. All Rights Reserved.
"""Operator-only test using a dedicated test app. Never touches the production ledger."""
import os
import sys
import tempfile
import time
from uuid import uuid4

from meta_service import Mobile, Quest, Rejected, Store, require


def commerce(store, env):
    # A durable item only. This harness never invokes consume_entitlement.
    sku = env["EMETA_SANDBOX_DURABLE_SKU"]
    quest = Quest(store, env["EMETA_QUEST_APP"], env["EMETA_QUEST_SECRET"], {sku: {"kind": "durable", "units": 1}})
    receipt = dict(user_id=env["EMETA_SANDBOX_USER"], sku=sku, purchase_id=env["EMETA_SANDBOX_RECEIPT"],
                   nonce=env["EMETA_SANDBOX_PROOF"])
    require(quest.reconcile(receipt) == "granted")
    for body, code in [(receipt, 409), (dict(receipt, nonce=env["EMETA_SANDBOX_SECOND_PROOF"],
                                             purchase_id=str(uuid4())), 403)]:
        try:
            quest.reconcile(body)
        except Rejected as exc:
            require(exc.status == code)
        else:
            raise RuntimeError()
    require(quest.inventory(receipt["user_id"], sku) == 1)


def conversion(store, env):
    # The operator confirms a real, first-party test install and current permission.
    require(env["EMETA_SANDBOX_PERMISSION"] == "AUTHORIZED")
    platform = env["EMETA_SANDBOX_PLATFORM"]
    mobile = Mobile(store, env["EMETA_MOBILE_APP"], env["EMETA_DATASET"], env["EMETA_GRAPH_VERSION"],
                    env["EMETA_GRAPH_TOKEN"], {platform: env["EMETA_SANDBOX_PACKAGE"]},
                    test_code=env["EMETA_TEST_EVENT_CODE"])
    subject = dict(app_id=mobile.app, anon_id=env["EMETA_SANDBOX_INSTALL"], revision=1)
    mobile.decide(dict(subject, authorized=True))
    time.sleep(1.1)
    event = dict(subject, event_time=store.now(), event_id=str(uuid4()), event_name="CompleteRegistration",
                 platform=platform, tracking=True, os_version=env["EMETA_SANDBOX_OS_VERSION"])
    require(mobile.submit(event) == "sent" and mobile.submit(event) == "sent")


if __name__ == "__main__":
    try:
        mode = sys.argv[1]
        require(os.environ["EMETA_SANDBOX_ONLY"] == "DEDICATED_TEST_APP")
        require(os.getenv("EMETA_ALLOW_PRODUCTION") != "1")
        with tempfile.TemporaryDirectory() as folder:
            {"commerce": commerce, "conversion": conversion}[mode](Store(os.path.join(folder, "test.db")), os.environ)
    except Exception:
        sys.exit("Disabled or failed. Check test prerequisites. No request details logged.")
    print("Sandbox checks passed. Confirm the external dashboard separately.")
