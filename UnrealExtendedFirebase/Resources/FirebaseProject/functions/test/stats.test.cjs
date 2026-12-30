// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
const { test } = require("node:test");
const assert = require("node:assert/strict");

process.env.GCLOUD_PROJECT = "demo-efb-tests";
process.env.FIRESTORE_EMULATOR_HOST = "127.0.0.1:1";
const { DocumentReference, FieldValue } = require("firebase-admin/firestore");
const { updatePlayerStats } = require("../lib/index.js");

const add = (statId, value) => ({ statId, value, mode: "increment" });
const set = (statId, value) => ({ statId, value, mode: "set" });
const run = (updates) => updatePlayerStats.run({ auth: { uid: "tester" }, data: { updates } });

test("one atomic merge per batch preserves repeated stat order", async (t) => {
  const writes = [];
  t.mock.method(DocumentReference.prototype, "set", async function (fields, options) {
    writes.push({ path: this.path, fields, options });
  });
  const result = await run([
    add("xp", 10), set("level", 50), add("coins", 5), set("quest.count", 1),
    add("xp", 20), add("level", 5), set("coins", 50), set("quest.count", 9),
    add("quest.count", -2), add("offset", -5), add("offset", 5),
  ]);
  assert.deepEqual(result, { updated: 5 });
  assert.deepEqual(writes, [{
    path: "stats/tester",
    options: { merge: true },
    fields: {
      xp: FieldValue.increment(30), level: 55, coins: 50,
      "quest.count": 7, offset: FieldValue.increment(0),
    },
  }]);
});

test("invalid batch members reject the whole request before any write", async (t) => {
  const write = t.mock.method(DocumentReference.prototype, "set", async () => {});
  for (const invalid of [
    [], Array(51).fill(add("xp", 1)), [set("xp", 1.5)], [set("__proto__", 42)],
    [set("xp", 3), { statId: "xp", mode: "unknown", value: 1 }],
    [set("xp", Number.MAX_SAFE_INTEGER), add("xp", 1)],
    [add("xp", Number.MIN_SAFE_INTEGER), add("xp", -1)],
    [set("xp", Number.MAX_SAFE_INTEGER + 1), set("xp", 2)],
  ]) {
    await assert.rejects(run(invalid), { code: "invalid-argument" });
  }
  assert.equal(write.mock.callCount(), 0);
});

test("receipts deduplicate deliveries per user and operation, including a lost reply", async (t) => {
  const { getFirestore } = require("firebase-admin/firestore");
  const receipts = new Map();
  const writes = [];
  let loseReply = true;
  t.mock.method(getFirestore(), "runTransaction", async (body) => {
    const staged = [];
    await body({
      get: async (ref) => ({
        exists: receipts.has(ref.path),
        get: (key) => receipts.get(ref.path)[key],
      }),
      create(ref, fields) {
        assert.equal(receipts.has(ref.path), false);
        assert.ok(fields.expiresAt instanceof Date);
        staged.push(() => receipts.set(ref.path, fields));
      },
      set(ref, fields, options) {
        assert.deepEqual(options, { merge: true });
        staged.push(() => writes.push({ path: ref.path, fields }));
      },
    });
    staged.forEach(commit => commit());
    if (loseReply) {
      loseReply = false;
      throw new Error("lost reply after commit");
    }
  });

  const key = "a".repeat(32);
  const deliver = (id, updates, uid = "one") =>
    updatePlayerStats.run({ auth: { uid }, data: { operationId: id, updates } });
  const batch = [add("xp", 5), set("level", 2), add("xp", 5)];
  await assert.rejects(deliver(key, batch), /lost reply/);
  await assert.rejects(updatePlayerStats.run({
    auth: { uid: "one" }, app: { alreadyConsumed: true }, data: { operationId: key, updates: batch },
  }), { code: "failed-precondition" });
  assert.deepEqual(await deliver(key.toUpperCase(), [set("level", 2), add("xp", 10)]), { updated: 2 });
  await assert.rejects(deliver(key, [add("xp", 20)]), { code: "already-exists" });
  for (const invalid of [null, "", "../", "z".repeat(32), 12]) {
    await assert.rejects(deliver(invalid, batch), { code: "invalid-argument" });
  }
  assert.equal(writes.length, 1);
  await deliver("b".repeat(32), batch);
  await deliver(key, batch, "two");
  assert.deepEqual([...receipts.keys()], [
    "stats/one/statOperations/" + key, "stats/one/statOperations/" + "b".repeat(32),
    "stats/two/statOperations/" + key,
  ]);
  assert.deepEqual(writes.map(w => w.path), ["stats/one", "stats/one", "stats/two"]);
  for (const write of writes) {
    assert.deepEqual(write.fields, { xp: FieldValue.increment(10), level: 2 });
  }
});

test("a Firestore transaction retry reads the winning receipt before writing again", async (t) => {
  const { getFirestore } = require("firebase-admin/firestore");
  let receipt;
  let stagedWrites = 0;
  t.mock.method(getFirestore(), "runTransaction", async (body) => {
    // Two deliveries initially see no receipt. The other commits first, so Firestore
    // discards this attempt and invokes its callback again with the winning receipt.
    await body({
      get: async () => ({ exists: false }),
      set() { ++stagedWrites; },
      create(ref, data) { receipt = { path: ref.path, data }; },
    });
    assert.equal(stagedWrites, 1);
    await body({
      get: async (ref) => {
        assert.equal(ref.path, receipt.path);
        return { exists: true, get: (key) => receipt.data[key] };
      },
      set() { assert.fail("staged another increment after observing the receipt"); },
      create() { assert.fail("replaced the winning receipt"); },
    });
  });
  const data = { operationId: "c".repeat(32), updates: [add("xp", 10)] };
  assert.deepEqual(await updatePlayerStats.run({ auth: { uid: "one" }, data }), { updated: 1 });
});
