// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Deliberately use the shipped demo project's loopback ports. No credentials,
// SDK configuration or production URL can be supplied to this test.
import assert from "node:assert/strict";
import { test } from "node:test";

const project = "demo-efb-tests";
const operationId = "0123456789abcdef0123456789abcdef";

async function request(port, path, token, body) {
  const headers = { "Content-Type": "application/json" };
  if (token) headers.Authorization = `Bearer ${token}`;
  const response = await fetch(`http://127.0.0.1:${port}/${path}`, {
    method: body ? "POST" : "GET", headers, redirect: "error",
    body: JSON.stringify(body), signal: AbortSignal.timeout(30000),
  });
  return { status: response.status, value: await response.json() };
}

async function signIn() {
  const result = await request(9099, "identitytoolkit.googleapis.com/v1/accounts:signUp?key=demo",
    undefined, { returnSecureToken: true });
  assert.equal(result.status, 200);
  assert.ok(result.value.idToken && result.value.localId);
  return result.value;
}

function submit(user, id, amount) {
  const updates = [
    { statId: "wins", mode: "increment", value: amount },
    { statId: "wins", mode: "increment", value: 1 },
  ];
  return request(5001, `${project}/us-central1/updatePlayerStats`, user?.idToken,
    { data: { operationId: id, updates } });
}

async function checkWins(user, expected) {
  const path = `v1/projects/${project}/databases/(default)/documents/stats/${user.localId}`;
  const result = await request(8080, path, user.idToken);
  assert.equal(result.status, 200);
  assert.equal(result.value.fields.wins.integerValue, String(expected));
}

test("concurrent stat calls commit once per player and operation", async () => {
  const alice = await signIn();
  const bob = await signIn();
  assert.equal((await submit(undefined, operationId, 2)).status, 401);
  const replies = await Promise.all([
    submit(alice, operationId, 2), submit(alice, operationId.toUpperCase(), 2),
  ]);
  for (const reply of replies) {
    assert.equal(reply.status, 200);
    assert.equal(reply.value.result.updated, 1);
  }
  await checkWins(alice, 3);
  const conflict = await submit(alice, operationId, 4);
  assert.equal(conflict.status, 409);
  assert.equal(conflict.value.error.status, "ALREADY_EXISTS");
  await checkWins(alice, 3);
  assert.equal((await submit(bob, operationId, 4)).status, 200);
  await checkWins(bob, 5);
  assert.equal((await submit(alice, "f".repeat(32), 2)).status, 200);
  await checkWins(alice, 6);
});
