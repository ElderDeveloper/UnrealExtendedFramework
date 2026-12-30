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
