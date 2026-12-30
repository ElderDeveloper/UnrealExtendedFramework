// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Reference 2nd-generation Firebase Cloud Functions for UnrealExtendedFirebase (D10, D11, §8.6, §8.8, §8.9, §10.1, §14).

import * as crypto from "node:crypto";
import { initializeApp } from "firebase-admin/app";
import { getAppCheck } from "firebase-admin/app-check";
import { getAuth } from "firebase-admin/auth";
import { getDatabase } from "firebase-admin/database";
import { FieldValue, getFirestore } from "firebase-admin/firestore";
import { getStorage } from "firebase-admin/storage";
import { defineSecret } from "firebase-functions/params";
import { HttpsError, onCall, onRequest, type CallableRequest } from "firebase-functions/v2/https";

initializeApp();

const isEmulator = (): boolean => process.env.FUNCTIONS_EMULATOR === "true";

// Secrets stored in Google Cloud Secret Manager (`firebase functions:secrets:set ...`), never in repo.
const steamWebApiKey = defineSecret("STEAM_WEB_API_KEY");
const steamAppId = defineSecret("STEAM_APP_ID");
const eosClientId = defineSecret("EOS_CLIENT_ID");
const ga4ApiSecret = defineSecret("GA4_API_SECRET");
const ga4MeasurementId = defineSecret("GA4_MEASUREMENT_ID");
const appCheckWebAppId = defineSecret("FIREBASE_WEB_APP_ID");

interface BoardRule {
  sortOrder: "descending" | "ascending";
  updateRule: "keepBest" | "latest";
  minScore?: number;
  maxScore?: number;
}

const DEFAULT_BOARD_RULE: BoardRule = {
  sortOrder: "descending",
  updateRule: "keepBest",
};

// Customize per-board server validation rules here.
const BOARD_RULES: Record<string, BoardRule> = {
  high_scores: { sortOrder: "descending", updateRule: "keepBest", minScore: 0, maxScore: 100_000_000 },
  best_time_ms: { sortOrder: "ascending", updateRule: "keepBest", minScore: 1, maxScore: 86_400_000 },
};

function assertNotReplayedAppCheck(request: CallableRequest): void {
  // §8.6 & §14 item 4: always reject consumed single-use App Check tokens.
  if (request.app?.alreadyConsumed) {
    throw new HttpsError("failed-precondition", "App Check token has already been consumed.");
  }
}

function assertSafeIdentifier(value: unknown, fieldName: string, maxLen = 64): string {
  if (typeof value !== "string" || value.length === 0 || value.length > maxLen) {
    throw new HttpsError("invalid-argument", `${fieldName} must be a non-empty string up to ${maxLen} chars.`);
  }
  if (!/^[A-Za-z0-9_.-]+$/.test(value) || value === "." || value === "..") {
    throw new HttpsError("invalid-argument", `${fieldName} contains disallowed characters.`);
  }
  return value;
}

function assertSafeUid(value: unknown, fieldName = "uid"): string {
  if (typeof value !== "string" || value.length === 0 || value.length > 128) {
    throw new HttpsError("invalid-argument", `${fieldName} must be a non-empty string up to 128 chars.`);
  }
  if (!/^[A-Za-z0-9_.:-]+$/.test(value) || value === "." || value === ".." || value.includes("..")) {
    throw new HttpsError("invalid-argument", `${fieldName} contains disallowed characters.`);
  }
  return value;
}

// ─── 1. Steam Session Ticket -> Firebase Custom Token (§8.2, D10) ─────────────

export const exchangeSteamTicket = onCall(
  { secrets: [steamWebApiKey, steamAppId], enforceAppCheck: false },
  async (request) => {
    const ticket = request.data?.ticket;
    if (typeof ticket !== "string" || ticket.length < 16 || ticket.length > 4096 || !/^[0-9a-fA-F]+$/.test(ticket)) {
      throw new HttpsError("invalid-argument", "Invalid hex-encoded Steam auth ticket.");
    }

    const key = steamWebApiKey.value();
    const appId = steamAppId.value();
    const url = new URL("https://partner.steam-api.com/ISteamUserAuth/AuthenticateUserTicket/v1/");
    url.searchParams.set("key", key);
    url.searchParams.set("appid", appId);
    url.searchParams.set("ticket", ticket);

    const resp = await fetch(url.toString(), { method: "GET" });
    if (!resp.ok) {
      throw new HttpsError("unavailable", "Steam authentication service unavailable.");
    }

    const json = (await resp.json()) as {
      response?: {
        params?: { result?: string; steamid?: string; ownersteamid?: string; vacbanned?: boolean; publisherbanned?: boolean };
        error?: { errorcode?: number; errordesc?: string };
      };
    };

    const params = json.response?.params;
    if (!params || params.result !== "OK" || !params.steamid) {
      throw new HttpsError("unauthenticated", "Steam ticket verification failed.");
    }
    if (params.vacbanned || params.publisherbanned) {
      throw new HttpsError("permission-denied", "Account is banned.");
    }

    const uid = `steam:${params.steamid}`;
    const customToken = await getAuth().createCustomToken(uid, {
      platform: "steam",
      steamId: params.steamid,
    });
    return { customToken, uid };
  }
);

// ─── 2. EOS ID Token -> Firebase Custom Token (§8.2, D10) ─────────────────────

interface JwkKey {
  kid: string;
  kty: string;
  n?: string;
  e?: string;
}

const EOS_JWKS_URL = "https://api.epicgames.dev/epic/oauth/v2/.well-known/jwks.json";
const EOS_JWKS_TTL_MS = 60 * 60 * 1000;
let cachedEosJwks: { keys: JwkKey[]; expiresAtMs: number } | null = null;

async function fetchEosJwks(forceRefresh: boolean): Promise<JwkKey[]> {
  const nowMs = Date.now();
  if (!forceRefresh && cachedEosJwks && cachedEosJwks.expiresAtMs > nowMs) {
    return cachedEosJwks.keys;
  }
  const jwksResp = await fetch(EOS_JWKS_URL);
  if (!jwksResp.ok) {
    throw new HttpsError("unavailable", "Unable to fetch EOS JWKS.");
  }
  const jwks = (await jwksResp.json()) as { keys?: JwkKey[] };
  const keys = Array.isArray(jwks.keys) ? jwks.keys : [];
  cachedEosJwks = { keys, expiresAtMs: nowMs + EOS_JWKS_TTL_MS };
  return keys;
}

async function verifyEosJwt(idToken: string, expectedAudience: string): Promise<{ sub: string }> {
  const parts = idToken.split(".");
  if (parts.length !== 3) {
    throw new HttpsError("unauthenticated", "Malformed EOS ID token.");
  }

  let header: { alg?: string; kid?: string };
  let payload: { sub?: string; aud?: string; iss?: string; exp?: number; nbf?: number; iat?: number };
  try {
    header = JSON.parse(Buffer.from(parts[0], "base64url").toString("utf8")) as { alg?: string; kid?: string };
    payload = JSON.parse(Buffer.from(parts[1], "base64url").toString("utf8")) as {
      sub?: string;
      aud?: string;
      iss?: string;
      exp?: number;
      nbf?: number;
      iat?: number;
    };
  } catch {
    throw new HttpsError("unauthenticated", "Malformed EOS ID token encoding.");
  }

  if (header.alg !== "RS256" || typeof header.kid !== "string" || header.kid.length === 0) {
    throw new HttpsError("unauthenticated", "Unsupported EOS JWT algorithm or missing kid.");
  }
  const nowSec = Math.floor(Date.now() / 1000);
  const clockSkewSec = 60;
  if (typeof payload.iss !== "string" || !payload.iss.startsWith("https://api.epicgames.dev/")) {
    throw new HttpsError("unauthenticated", "EOS ID token issuer mismatch.");
  }
  if (typeof payload.exp !== "number" || payload.exp <= nowSec) {
    throw new HttpsError("unauthenticated", "EOS ID token expired.");
  }
  if (payload.nbf !== undefined && (typeof payload.nbf !== "number" || payload.nbf > nowSec + clockSkewSec)) {
    throw new HttpsError("unauthenticated", "EOS ID token not yet valid.");
  }
  if (payload.iat !== undefined && (typeof payload.iat !== "number" || payload.iat > nowSec + clockSkewSec)) {
    throw new HttpsError("unauthenticated", "EOS ID token issued in the future.");
  }
  if (payload.aud !== expectedAudience || typeof payload.sub !== "string" || payload.sub.length === 0) {
    throw new HttpsError("unauthenticated", "EOS ID token audience or subject mismatch.");
  }

  let keys = await fetchEosJwks(false);
  let match = keys.find((k) => k.kid === header.kid);
  if (!match) {
    keys = await fetchEosJwks(true);
    match = keys.find((k) => k.kid === header.kid);
  }
  if (!match || match.kty !== "RSA" || typeof match.n !== "string" || typeof match.e !== "string") {
    throw new HttpsError("unauthenticated", "Unknown or invalid EOS RSA signing key.");
  }

  const publicKey = crypto.createPublicKey({
    key: { kty: "RSA", n: match.n, e: match.e } as crypto.JsonWebKeyInput["key"],
    format: "jwk",
  });
  const ok = crypto.verify(
    "RSA-SHA256",
    Buffer.from(`${parts[0]}.${parts[1]}`),
    publicKey,
    Buffer.from(parts[2], "base64url")
  );
  if (!ok) {
    throw new HttpsError("unauthenticated", "Invalid EOS ID token signature.");
  }

  return { sub: payload.sub };
}

export const exchangeEosToken = onCall(
  { secrets: [eosClientId], enforceAppCheck: false },
  async (request) => {
    const idToken = request.data?.idToken;
    if (typeof idToken !== "string" || idToken.length < 32) {
      throw new HttpsError("invalid-argument", "Missing EOS ID token.");
    }

    const verified = await verifyEosJwt(idToken, eosClientId.value());
    const uid = `eos:${verified.sub}`;
    const customToken = await getAuth().createCustomToken(uid, {
      platform: "eos",
      eosId: verified.sub,
    });
    return { customToken, uid };
  }
);

// ─── 3. Custom App Check Token Minting for Desktop Clients (§8.8, D10) ────────

export const mintAppCheckToken = onCall(
  { secrets: [appCheckWebAppId], enforceAppCheck: false },
  async (request) => {
    if (!request.auth) {
      throw new HttpsError("unauthenticated", "Must be authenticated to request an App Check token.");
    }

    const signInProvider = request.auth.token?.firebase?.sign_in_provider;
    if (!signInProvider || signInProvider === "anonymous") {
      throw new HttpsError(
        "permission-denied",
        "Anonymous accounts cannot mint custom App Check tokens; sign in with a verified identity provider."
      );
    }

    const allowedAppId = appCheckWebAppId.value();
    const requestedAppId = request.data?.appId;
    if (requestedAppId !== undefined && requestedAppId !== "" && requestedAppId !== allowedAppId) {
      throw new HttpsError("permission-denied", "Requested App Check appId is not allowlisted.");
    }

    const ttlMillis = 60 * 60 * 1000; // 1 hour (must be between 30m and 7d)
    const result = await getAppCheck().createToken(allowedAppId, { ttlMillis });
    return {
      token: result.token,
      ttlMillis: result.ttlMillis,
    };
  }
);

// ─── 4. GA4 Measurement Protocol v2 Proxy (§8.9, D10) ─────────────────────────

export const ga4Proxy = onRequest(
  { secrets: [ga4ApiSecret, ga4MeasurementId], cors: false },
  async (req, res) => {
    if (req.method !== "POST") {
      res.status(405).json({ error: "Method not allowed" });
      return;
    }

    // Require caller proof (App Check token or Firebase Auth ID token) outside local emulators.
    if (!isEmulator()) {
      const appCheckHeader = req.header("X-Firebase-AppCheck");
      const authHeader = req.header("Authorization");
      let authorized = false;

      if (appCheckHeader) {
        try {
          await getAppCheck().verifyToken(appCheckHeader);
          authorized = true;
        } catch {
          authorized = false;
        }
      }
      if (!authorized && authHeader && authHeader.startsWith("Bearer ")) {
        try {
          await getAuth().verifyIdToken(authHeader.slice(7).trim());
          authorized = true;
        } catch {
          authorized = false;
        }
      }
      if (!authorized) {
        res.status(401).json({ error: "Valid App Check or Firebase Auth token required." });
        return;
      }
    }

    const body = req.body as {
      client_id?: string;
      events?: unknown[];
      use_eu?: boolean;
      debug?: boolean;
    };

    if (!body || typeof body.client_id !== "string" || !Array.isArray(body.events)) {
      res.status(400).json({ error: "Invalid GA4 Measurement Protocol payload." });
      return;
    }
    if (body.events.length === 0 || body.events.length > 25) {
      res.status(400).json({ error: "Batch must contain 1..25 events." });
      return;
    }

    const forwardedFor = req.headers["x-forwarded-for"];
    const clientIp = typeof forwardedFor === "string"
      ? forwardedFor.split(",")[0]?.trim()
      : (Array.isArray(forwardedFor) ? forwardedFor[0]?.trim() : req.ip);

    const recordBody = req.body as Record<string, unknown>;
    const forwardPayload: Record<string, unknown> = {
      client_id: body.client_id,
      user_id: recordBody.user_id,
      timestamp_micros: recordBody.timestamp_micros,
      user_properties: recordBody.user_properties,
      consent: recordBody.consent,
      device: recordBody.device,
      events: body.events,
    };
    if (clientIp) {
      forwardPayload.ip_override = clientIp;
    }

    const rawBody = JSON.stringify(forwardPayload);
    if (Buffer.byteLength(rawBody, "utf8") > 128 * 1024) {
      res.status(413).json({ error: "Payload exceeds 128 KiB limit." });
      return;
    }

    const baseHost = body.use_eu
      ? "https://region1.google-analytics.com"
      : "https://www.google-analytics.com";
    const useDebug = isEmulator() && body.debug === true;
    const endpoint = useDebug ? "/debug/mp/collect" : "/mp/collect";
    const targetUrl = new URL(`${baseHost}${endpoint}`);
    targetUrl.searchParams.set("measurement_id", ga4MeasurementId.value());
    targetUrl.searchParams.set("api_secret", ga4ApiSecret.value());

    const upstream = await fetch(targetUrl.toString(), {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: rawBody,
    });

    const respText = await upstream.text();
    res.status(upstream.status).send(respText);
  }
);

// ─── 5. Callable Leaderboard Score Submission (§10.1, D11, §8.6) ──────────────

export const submitLeaderboardScore = onCall(
  {
    enforceAppCheck: !isEmulator(),
    consumeAppCheckToken: !isEmulator(),
  },
  async (request) => {
    assertNotReplayedAppCheck(request);
    if (!request.auth) {
      throw new HttpsError("unauthenticated", "Authentication required to submit leaderboard scores.");
    }

    const boardId = assertSafeIdentifier(request.data?.boardId, "boardId");
    const rawScore = request.data?.score;
    if (typeof rawScore !== "number" || !Number.isFinite(rawScore) || !Number.isInteger(rawScore)) {
      throw new HttpsError("invalid-argument", "score must be a finite integer.");
    }

    const rule = BOARD_RULES[boardId] ?? DEFAULT_BOARD_RULE;
    if (rule.minScore !== undefined && rawScore < rule.minScore) {
      throw new HttpsError("out-of-range", `Score below allowed minimum (${rule.minScore}).`);
    }
    if (rule.maxScore !== undefined && rawScore > rule.maxScore) {
      throw new HttpsError("out-of-range", `Score exceeds allowed maximum (${rule.maxScore}).`);
    }

    const rawName = typeof request.data?.displayName === "string" ? request.data.displayName : "";
    const displayName = rawName.slice(0, 64);
    const uid = request.auth.uid;

    const db = getFirestore();
    const docRef = db.collection("leaderboards").doc(boardId).collection("entries").doc(uid);

    const updated = await db.runTransaction(async (tx) => {
      const snap = await tx.get(docRef);
      if (snap.exists && rule.updateRule === "keepBest") {
        const existingScore = Number(snap.get("score") ?? 0);
        const isBetter = rule.sortOrder === "descending"
          ? rawScore > existingScore
          : rawScore < existingScore;
        if (!isBetter) {
          return false;
        }
      }

      tx.set(docRef, {
        score: rawScore,
        displayName,
        uid,
        updatedAt: FieldValue.serverTimestamp(),
      });
      return true;
    });

    return { accepted: true, updated };
  }
);

// ─── 6. Callable Player Stats Update (§10.1, D11) ─────────────────────────────

export const updatePlayerStats = onCall(
  {
    enforceAppCheck: !isEmulator(),
    consumeAppCheckToken: !isEmulator(),
  },
  async (request) => {
    assertNotReplayedAppCheck(request);
    if (!request.auth) {
      throw new HttpsError("unauthenticated", "Authentication required to update stats.");
    }

    const updates = request.data?.updates;
    if (!Array.isArray(updates) || updates.length === 0 || updates.length > 50) {
      throw new HttpsError("invalid-argument", "updates must be a non-empty array of up to 50 stat updates.");
    }

    // Other clients can send repeated stat IDs too. Reduce each key in request order
    // before creating the single atomic merge, keeping pure increments server-side.
    const writes = new Map<string, { mode: "increment" | "set"; value: number }>();
    for (const entry of updates) {
      const statId = assertSafeIdentifier(entry?.statId, "statId");
      const value = entry?.value;
      const mode = entry?.mode;
      if (/^__.*__$/.test(statId)) {
        throw new HttpsError("invalid-argument", "Reserved Firestore stat ID.");
      }
      if (!Number.isSafeInteger(value)) {
        throw new HttpsError("invalid-argument", `Invalid integer value for stat ${statId}.`);
      }
      if (mode === "increment") {
        const previous = writes.get(statId);
        const sum = (previous?.value ?? 0) + value;
        if (!Number.isSafeInteger(sum)) {
          throw new HttpsError("invalid-argument", `Combined update for ${statId} exceeds the safe integer range.`);
        }
        writes.set(statId, { mode: previous?.mode ?? "increment", value: sum });
      } else if (mode === "set") {
        writes.set(statId, { mode, value });
      } else {
        throw new HttpsError("invalid-argument", `Unsupported stat update mode for ${statId}.`);
      }
    }

    const payload: Record<string, unknown> = {};
    for (const [statId, write] of writes) {
      payload[statId] = write.mode === "increment" ? FieldValue.increment(write.value) : write.value;
    }
    const db = getFirestore();
    const docRef = db.collection("stats").doc(request.auth.uid);
    const operationId = request.data?.operationId;
    if (operationId === undefined) {
      // Older clients have no stable key. Never collapse two independent, identical gains.
      await docRef.set(payload, { merge: true });
      return { updated: writes.size };
    }
    if (typeof operationId !== "string" || !/^[0-9a-fA-F]{32}$/.test(operationId)) {
      throw new HttpsError("invalid-argument", "operationId must be a GUID with 32 hexadecimal digits.");
    }

    // A receipt belongs to this player and this callable. A concurrent duplicate
    // must observe the first commit or retry the transaction against its receipt.
    const receipt = docRef.collection("statOperations").doc(operationId.toLowerCase());
    const ordered = [...writes].sort(([a], [b]) => a < b ? -1 : a > b ? 1 : 0);
    const fingerprint = crypto.createHash("sha256").update(JSON.stringify(ordered)).digest("hex");
    const expiresAt = new Date(Date.now() + 24 * 60 * 60 * 1000);
    await db.runTransaction(async (tx) => {
      const previous = await tx.get(receipt);
      if (previous.exists) {
        if (previous.get("fingerprint") !== fingerprint) {
          throw new HttpsError("already-exists", "operationId was used for a different stats update.");
        }
        return;
      }
      tx.set(docRef, payload, { merge: true });
      tx.create(receipt, { fingerprint, expiresAt });
    });
    return { updated: writes.size };
  }
);

// ─── 7. Account & Platform-Data Erasure (§14 item 11, D10) ────────────────────

export const deleteUserAndData = onCall(
  {
    enforceAppCheck: !isEmulator(),
  },
  async (request) => {
    if (!request.auth) {
      throw new HttpsError("unauthenticated", "Authentication required.");
    }

    const requestedUid = assertSafeUid(
      typeof request.data?.uid === "string" && request.data.uid.length > 0
        ? request.data.uid
        : request.auth.uid,
      "uid"
    );

    const isAdmin = request.auth.token?.admin === true;
    if (requestedUid !== request.auth.uid && !isAdmin) {
      throw new HttpsError("permission-denied", "Only admins may erase another user's data.");
    }

    let boardIds: string[];
    if (request.data?.leaderboardIds !== undefined) {
      if (!Array.isArray(request.data.leaderboardIds) || request.data.leaderboardIds.length > 50) {
        throw new HttpsError("invalid-argument", "leaderboardIds must be an array of at most 50 board identifiers.");
      }
      boardIds = request.data.leaderboardIds.map((id: unknown) => assertSafeIdentifier(id, "leaderboardId"));
    } else {
      boardIds = Object.keys(BOARD_RULES);
    }

    const results: Array<{ step: string; ok: boolean; error?: string }> = [];
    const recordStep = async (step: string, fn: () => Promise<void>): Promise<void> => {
      try {
        await fn();
        results.push({ step, ok: true });
      } catch (err) {
        results.push({ step, ok: false, error: err instanceof Error ? err.message : String(err) });
      }
    };

    const db = getFirestore();

    await recordStep("cloudFiles", async () => {
      const bucket = getStorage().bucket();
      await bucket.deleteFiles({ prefix: `cloudFiles/${requestedUid}/` });
    });

    const stats = db.collection("stats").doc(requestedUid);
    await recordStep("statOperations", async () => {
      await db.recursiveDelete(stats.collection("statOperations"));
    });

    await recordStep("stats", async () => {
      await stats.delete();
    });

    await recordStep("players", async () => {
      await db.collection("players").doc(requestedUid).delete();
    });

    await recordStep("achievements", async () => {
      const snap = await db.collection("achievements").doc(requestedUid).collection("items").get();
      const chunkSize = 450;
      for (let i = 0; i < snap.docs.length; i += chunkSize) {
        const batch = db.batch();
        for (const docSnap of snap.docs.slice(i, i + chunkSize)) {
          batch.delete(docSnap.ref);
        }
        await batch.commit();
      }
    });

    for (const boardId of boardIds) {
      await recordStep(`leaderboard:${boardId}`, async () => {
        await db.collection("leaderboards").doc(boardId).collection("entries").doc(requestedUid).delete();
      });
    }

    await recordStep("presence", async () => {
      await getDatabase().ref(`presence/${requestedUid}`).remove();
    });

    await recordStep("userData", async () => {
      await getDatabase().ref(`userData/${requestedUid}`).remove();
    });

    await recordStep("auth", async () => {
      await getAuth().deleteUser(requestedUid);
    });

    return { uid: requestedUid, items: results };
  }
);

// ─── 8. Emulator Smoke Helper (never active in production) ────────────────────

export const echoCallable = onCall({ enforceAppCheck: false }, async (request) => {
  if (!isEmulator()) {
    throw new HttpsError("unimplemented", "echoCallable is available only on local emulators.");
  }
  if (request.data?.fail === true) {
    throw new HttpsError("invalid-argument", "Requested test failure.");
  }
  return {
    ok: true,
    uid: request.auth?.uid ?? null,
    echo: request.data?.message ?? "",
  };
});
