// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Security Rules verification suite for UnrealExtendedFirebase (§14 item 2, §16.2).

import { after, before, beforeEach, describe, it } from "node:test";
import { readFileSync } from "node:fs";
import { resolve, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import {
  assertFails,
  assertSucceeds,
  initializeTestEnvironment,
} from "@firebase/rules-unit-testing";
import { deleteDoc, doc, getDoc, serverTimestamp, setDoc, updateDoc } from "firebase/firestore";
import { get, ref, set, serverTimestamp as rtdbServerTimestamp } from "firebase/database";
import { ref as storageRef, uploadBytes, getBytes, listAll, deleteObject } from "firebase/storage";

const __dirname = dirname(fileURLToPath(import.meta.url));
const projectRoot = resolve(__dirname, "..");
const PROJECT_ID = "demo-efb-tests";

let testEnv;

before(async () => {
  testEnv = await initializeTestEnvironment({
    projectId: PROJECT_ID,
    firestore: {
      host: "127.0.0.1",
      port: 8080,
      rules: readFileSync(resolve(projectRoot, "firestore.rules"), "utf8"),
    },
    database: {
      host: "127.0.0.1",
      port: 9000,
      rules: readFileSync(resolve(projectRoot, "database.rules.json"), "utf8"),
    },
    storage: {
      host: "127.0.0.1",
      port: 9199,
      rules: readFileSync(resolve(projectRoot, "storage.rules"), "utf8"),
    },
  });
});

beforeEach(async () => {
  await testEnv.clearFirestore();
  await testEnv.clearDatabase();
  await testEnv.clearStorage();
});

after(async () => {
  if (testEnv) {
    await testEnv.cleanup();
  }
});

describe("Firestore Security Rules", () => {
  it("allows owner stats read/write and denies other users", async () => {
    const aliceDb = testEnv.authenticatedContext("alice").firestore();
    const bobDb = testEnv.authenticatedContext("bob").firestore();
    const anonDb = testEnv.unauthenticatedContext().firestore();

    await assertSucceeds(setDoc(doc(aliceDb, "stats/alice"), { kills: 10 }));
    await assertSucceeds(getDoc(doc(aliceDb, "stats/alice")));
    await assertFails(getDoc(doc(bobDb, "stats/alice")));
    await assertFails(setDoc(doc(bobDb, "stats/alice"), { kills: 999 }));
    await assertFails(getDoc(doc(anonDb, "stats/alice")));
  });

  it("keeps callable stat receipts private even from the stats owner", async () => {
    const path = "stats/alice/statOperations/0123456789abcdef0123456789abcdef";
    const owner = testEnv.authenticatedContext("alice").firestore();
    const receipt = doc(owner, path);
    await assertFails(setDoc(receipt, { fingerprint: "forged" }));
    await testEnv.withSecurityRulesDisabled(async (admin) => {
      await setDoc(doc(admin.firestore(), path), { fingerprint: "fixture" });
    });
    await assertFails(getDoc(receipt));
    await assertFails(updateDoc(receipt, { fingerprint: "changed" }));
    await assertFails(deleteDoc(receipt));
    await assertFails(getDoc(doc(testEnv.authenticatedContext("bob").firestore(), path)));
  });

  it("requires a strict improvement on ascending and descending leaderboards", async () => {
    const db = testEnv.authenticatedContext("alice").firestore();
    for (const [board, better, worse] of [["best_time_ms", 90, 110], ["high_scores", 110, 90]]) {
      const entry = doc(db, `leaderboards/${board}/entries/alice`);
      const submit = (score) => setDoc(entry, {
        uid: "alice", displayName: "Alice", score, updatedAt: serverTimestamp(),
      });
      await assertSucceeds(submit(100));
      await assertFails(submit(100));
      await assertFails(submit(worse));
      await assertSucceeds(submit(better));
    }
  });

  it("enforces monotonic achievements, server-stamped unlockedAt, and permanent unlocks", async () => {
    const aliceDb = testEnv.authenticatedContext("alice").firestore();
    const achRef = doc(aliceDb, "achievements/alice/items/first_win");

    // Forged unlockedAt while still locked is denied
    await assertFails(setDoc(achRef, { progress: 0.5, unlocked: false, unlockedAt: new Date(0) }));
    await assertSucceeds(setDoc(achRef, { progress: 0.5, unlocked: false }));
    // Progress cannot go backwards
    await assertFails(updateDoc(achRef, { progress: 0.25, unlocked: false }));
    // Unlocking without serverTimestamp unlockedAt is denied
    await assertFails(updateDoc(achRef, { progress: 1.0, unlocked: true }));
    await assertFails(updateDoc(achRef, { progress: 1.0, unlocked: true, unlockedAt: new Date(0) }));
    // Progress reaching 1.0 with serverTimestamp unlocks
    await assertSucceeds(updateDoc(achRef, { progress: 1.0, unlocked: true, unlockedAt: serverTimestamp() }));
    // Unlocked cannot be reverted to false
    await assertFails(updateDoc(achRef, { progress: 1.0, unlocked: false }));
    // Extra arbitrary fields are denied
    await assertFails(updateDoc(achRef, { progress: 1.0, unlocked: true, cheated: true }));
  });

  it("enforces direct leaderboard validation, allowlist default-deny, and denies client deletes", async () => {
    const aliceDb = testEnv.authenticatedContext("alice").firestore();
    const bobDb = testEnv.authenticatedContext("bob").firestore();

    // Direct board: valid improving score with serverTimestamp succeeds
    const entryRef = doc(aliceDb, "leaderboards/high_scores/entries/alice");
    await assertSucceeds(
      setDoc(entryRef, {
        uid: "alice",
        displayName: "Alice",
        score: 100,
        updatedAt: serverTimestamp(),
      })
    );
    // Extra fields rejected on leaderboard entry
    await assertFails(
      updateDoc(entryRef, {
        uid: "alice",
        displayName: "Alice",
        score: 150,
        updatedAt: serverTimestamp(),
        extraField: "hack",
      })
    );
    // Lower score rejected on descending KeepBest board
    await assertFails(
      updateDoc(entryRef, {
        uid: "alice",
        displayName: "Alice",
        score: 50,
        updatedAt: serverTimestamp(),
      })
    );
    // Higher score accepted
    await assertSucceeds(
      updateDoc(entryRef, {
        uid: "alice",
        displayName: "Alice",
        score: 250,
        updatedAt: serverTimestamp(),
      })
    );
    // Client delete denied to prevent KeepBest delete-and-recreate bypass
    await assertFails(deleteDoc(entryRef));
    // Forged displayName > 64 chars rejected
    await assertFails(
      updateDoc(entryRef, {
        uid: "alice",
        displayName: "A".repeat(65),
        score: 300,
        updatedAt: serverTimestamp(),
      })
    );
    // Other user cannot overwrite Alice's entry
    await assertFails(
      setDoc(doc(bobDb, "leaderboards/high_scores/entries/alice"), {
        uid: "alice",
        displayName: "Hacker",
        score: 9999,
        updatedAt: serverTimestamp(),
      })
    );
    // Callable-only board ('ranked') and unknown non-allowlisted boards reject direct client writes (D11)
    await assertFails(
      setDoc(doc(aliceDb, "leaderboards/ranked/entries/alice"), {
        uid: "alice",
        displayName: "Alice",
        score: 500,
        updatedAt: serverTimestamp(),
      })
    );
    await assertFails(
      setDoc(doc(aliceDb, "leaderboards/unlisted_season_2/entries/alice"), {
        uid: "alice",
        displayName: "Alice",
        score: 500,
        updatedAt: serverTimestamp(),
      })
    );
  });

  it("denies arbitrary unapproved collections by default", async () => {
    const aliceDb = testEnv.authenticatedContext("alice").firestore();
    await assertFails(setDoc(doc(aliceDb, "secrets/admin_key"), { secret: "nope" }));
  });
});

describe("Realtime Database Security Rules", () => {
  it("allows owner presence writes with server timestamp and blocks tampering", async () => {
    const aliceRtdb = testEnv.authenticatedContext("alice").database();
    const bobRtdb = testEnv.authenticatedContext("bob").database();

    await assertSucceeds(
      set(ref(aliceRtdb, "presence/alice"), {
        status: "InLobby",
        online: true,
        updatedAt: rtdbServerTimestamp(),
      })
    );
    // Signed-in friends can read presence
    await assertSucceeds(get(ref(bobRtdb, "presence/alice")));
    // Forged past timestamp rejected (must use serverTimestamp === now)
    await assertFails(
      set(ref(aliceRtdb, "presence/alice"), {
        status: "Forged",
        online: true,
        updatedAt: 1000,
      })
    );
    // Bob cannot write Alice's presence
    await assertFails(
      set(ref(bobRtdb, "presence/alice"), {
        status: "Hijacked",
        online: false,
        updatedAt: rtdbServerTimestamp(),
      })
    );
    // Unauthenticated users cannot read or write
    const anonRtdb = testEnv.unauthenticatedContext().database();
    await assertFails(get(ref(anonRtdb, "presence/alice")));
  });
});

describe("Cloud Storage Security Rules", () => {
  it("enforces per-uid cloudFiles access, listing, and disallowed content types", async () => {
    const aliceStorage = testEnv.authenticatedContext("alice").storage();
    const bobStorage = testEnv.authenticatedContext("bob").storage();

    const fileRef = storageRef(aliceStorage, "cloudFiles/alice/slot1.sav");
    await assertSucceeds(
      uploadBytes(fileRef, new Uint8Array([1, 2, 3, 4]), { contentType: "application/octet-stream" })
    );
    await assertSucceeds(getBytes(fileRef));
    await assertSucceeds(listAll(storageRef(aliceStorage, "cloudFiles/alice")));

    // Nested cloudFiles subpath allowed for owner, denied for other users
    const nestedRef = storageRef(aliceStorage, "cloudFiles/alice/nested/slot2.sav");
    await assertSucceeds(
      uploadBytes(nestedRef, new Uint8Array([5, 6]), { contentType: "application/octet-stream" })
    );
    await assertFails(getBytes(storageRef(bobStorage, "cloudFiles/alice/nested/slot2.sav")));
    await assertSucceeds(deleteObject(nestedRef));

    // Bob cannot read, list, or delete Alice's cloud files
    await assertFails(getBytes(storageRef(bobStorage, "cloudFiles/alice/slot1.sav")));
    await assertFails(listAll(storageRef(bobStorage, "cloudFiles/alice")));
    await assertFails(deleteObject(storageRef(bobStorage, "cloudFiles/alice/slot1.sav")));

    // Content type with charset parameter allowed
    const jsonRef = storageRef(aliceStorage, "cloudFiles/alice/meta.json");
    await assertSucceeds(
      uploadBytes(jsonRef, new Uint8Array([0x7b, 0x7d]), { contentType: "application/json; charset=utf-8" })
    );

    // Disallowed content type rejected
    await assertFails(
      uploadBytes(storageRef(aliceStorage, "cloudFiles/alice/bad.exe"), new Uint8Array([0x4d, 0x5a]), {
        contentType: "application/x-msdownload",
      })
    );

    // Owner delete succeeds
    await assertSucceeds(deleteObject(fileRef));
    await assertSucceeds(deleteObject(jsonRef));
  });
});
