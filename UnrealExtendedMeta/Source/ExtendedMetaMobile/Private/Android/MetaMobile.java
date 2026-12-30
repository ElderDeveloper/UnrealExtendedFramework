// Copyright Moon Punch Games. All Rights Reserved.
package com.moonpunch.extendedmeta;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import com.facebook.CallbackManager;
import com.facebook.FacebookSdk;
import com.facebook.appevents.AppEventsLogger;
import java.math.BigDecimal;
import java.util.LinkedHashMap;
import java.util.Currency;
import java.util.Iterator;
import org.json.JSONObject;

/** One SDK instance for the application. All mutable Java state belongs to the Android UI thread. */
public final class MetaMobile {
    private MetaMobile() {}
    private static final Handler UI = new Handler(Looper.getMainLooper());
    private static final StartupQueue startup = new StartupQueue();

    /** UI-thread only. Superseded callbacks can never drain a later initialization attempt. */
    static final class StartupQueue {
        private final LinkedHashMap<Long, Runnable> waiting = new LinkedHashMap<>();
        private long generation;
        private boolean starting, ready;

        boolean ready() { return ready; }
        void cancel(long id) { waiting.remove(id); }
        long enqueue(long id, Runnable task) {
            if (ready) { task.run(); return 0; }
            if (waiting.size() >= 128 || waiting.containsKey(id)) return -1;
            waiting.put(id, task);
            if (starting) return 0;
            starting = true;
            return ++generation;
        }
        void resolve(long attempt, boolean success) {
            if (!starting || generation != attempt) return;
            starting = false;
            ready = success;
            Runnable[] current = waiting.values().toArray(new Runnable[0]);
            waiting.clear();
            for (Runnable task : current) task.run();
        }
    }
    private static final long INIT_TIMEOUT_MS = 30000;
    private static CallbackManager callbacks;
    private static long showing;

    static native boolean active(long id);
    private static native void result(long id, String error, String token);
    interface Action { void start(Activity activity, long id, String op, JSONObject args, CallbackManager manager) throws Exception; }

    static void finish(long id, String error, String token) {
        if (showing == id) {
            callbacks = null;
            showing = 0;
        }
        result(id, error, token);
    }

    public static void activityResult(int request, int status, Intent data) {
        if (callbacks != null) {
            try { callbacks.onActivityResult(request, status, data); }
            catch (RuntimeException failed) { finish(showing, "CallbackFailed", ""); }
        }
    }

    @SuppressWarnings("deprecation") // 19.1.0 does not expose an alternate manual bootstrap after removing its provider.
    private static void begin(Activity host, String appId, String clientToken, long attempt) {
        if (FacebookSdk.isInitialized()) throw new IllegalStateException("Another SDK owner");
        FacebookSdk.setApplicationId(appId);
        FacebookSdk.setClientToken(clientToken);
        FacebookSdk.setAutoInitEnabled(false);
        FacebookSdk.setAutoLogAppEventsEnabled(false);
        FacebookSdk.setAdvertiserIDCollectionEnabled(false);
        FacebookSdk.setAutoLogMetaDataEnabled(false);
        FacebookSdk.setAutoLogProductImprovementEnabled(false);
        FacebookSdk.sdkInitialize(host.getApplicationContext(), () -> UI.post(() -> {
            try {
                startup.resolve(attempt, !FacebookSdk.getAutoLogAppEventsEnabled() &&
                    !FacebookSdk.getAdvertiserIDCollectionEnabled() &&
                    !FacebookSdk.getAutoLogMetaDataEnabled() &&
                    !FacebookSdk.getAutoLogProductImprovementEnabled());
            } catch (RuntimeException | LinkageError failure) { startup.resolve(attempt, false); }
        }));
        FacebookSdk.fullyInitialize();
        UI.postDelayed(() -> startup.resolve(attempt, false), INIT_TIMEOUT_MS);
    }

    public static void cancel(long id) {
        // Keep a displayed dialog's callback manager until its result arrives. LoginManager
        // reuses request codes, so reassigning it early can send an old result to a new login.
        UI.post(() -> startup.cancel(id));
    }

    public static void submit(Activity host, long id, String op, String json, String appId, String clientToken) {
        UI.post(() -> {
            if (!active(id)) return;
            Runnable work = () -> {
                if (!active(id)) return;
                if (!startup.ready() || host == null || host.isFinishing() || host.isDestroyed()) {
                    finish(id, "NotAvailable", "");
                    return;
                }
                try { execute(host, id, op, new JSONObject(json)); }
                catch (Exception | LinkageError error) { finish(id, "NativeFailed", ""); }
            };
            long attempt = startup.enqueue(id, work);
            if (attempt < 0) { finish(id, "Busy", ""); return; }
            if (attempt > 0) {
                try { begin(host, appId, clientToken, attempt); }
                catch (RuntimeException | LinkageError failure) { startup.resolve(attempt, false); }
            }
        });
    }

    private static void execute(Activity host, long id, String op, JSONObject args) throws Exception {
        if (op.equals("Mobile.Start")) { finish(id, "", ""); return; }
        if (op.equals("Mobile.Flush") || op.equals("Mobile.Event") || op.equals("Mobile.Purchase")) {
            AppEventsLogger logger = AppEventsLogger.newLogger(host.getApplicationContext());
            if (op.equals("Mobile.Flush")) {
                if (!active(id)) return;
                logger.flush();
            } else {
                Bundle params = new Bundle();
                JSONObject fields = args.getJSONObject("Params");
                Iterator<String> keys = fields.keys();
                while (keys.hasNext()) {
                    String key = keys.next();
                    params.putString(key, fields.getString(key));
                }
                if (!active(id)) return;
                if (op.equals("Mobile.Purchase")) {
                    logger.logPurchase(new BigDecimal(args.getString("Amount")), Currency.getInstance(args.getString("Currency")), params);
                } else {
                    logger.logEvent(args.getString("Name"), params);
                }
            }
            finish(id, "", "");
            return;
        }

        // Each optional feature is staged only when its UPL file is present.
        if (showing != 0) { finish(id, "Busy", ""); return; }
        showing = id;
        callbacks = CallbackManager.Factory.create();
        String name = (op.equals("Mobile.Share") || op.equals("Mobile.SharePhoto")) ? "MetaShare" : "MetaLogin";
        Action action = (Action)Class.forName("com.moonpunch.extendedmeta." + name).getDeclaredConstructor().newInstance();
        action.start(host, id, op, args, callbacks);
    }
}
