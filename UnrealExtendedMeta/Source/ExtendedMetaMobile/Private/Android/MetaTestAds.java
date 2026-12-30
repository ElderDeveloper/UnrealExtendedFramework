// Copyright Moon Punch Games. All Rights Reserved.
package com.moonpunch.extendedmeta;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import com.google.android.gms.ads.AdError;
import com.google.android.gms.ads.AdRequest;
import com.google.android.gms.ads.FullScreenContentCallback;
import com.google.android.gms.ads.LoadAdError;
import com.google.android.gms.ads.MobileAds;
import com.google.android.gms.ads.interstitial.InterstitialAd;
import com.google.android.gms.ads.interstitial.InterstitialAdLoadCallback;
import com.google.android.gms.ads.rewarded.RewardedAd;
import com.google.android.gms.ads.rewarded.RewardedAdLoadCallback;

/** Development only. Google demo ad units exercise callbacks, not live Meta inventory. */
public final class MetaTestAds {
    private MetaTestAds() {}
    private static final String VIDEO = "ca-app-pub-3940256099942544/5224354917";
    private static final String PAGE = "ca-app-pub-3940256099942544/1033173712";
    private static final Handler UI = new Handler(Looper.getMainLooper());
    private static long pending;
    private static boolean presenting, initialized;
    private static RewardedAd video;
    private static InterstitialAd page;
    private static String slot;
    private static long loadedAt;

    private static native boolean active(long ticket);
    private static native void result(long ticket, String error, boolean testReward);
    private static void clearSlot() { slot = null; page = null; video = null; loadedAt = 0; }
    private static void finish(long ticket, String error, boolean reward) {
        if (pending != ticket) return;
        pending = 0;
        presenting = false;
        result(ticket, error, reward);
    }

    public static void reset() {
        UI.post(() -> { clearSlot(); if (!presenting) pending = 0; });
    }

    public static void submit(Activity host, long id, boolean show, boolean rewarded, String placement) {
        UI.post(() -> {
            if (!active(id)) return;
            if (presenting || (pending != 0 && active(pending))) { result(id, "Busy", false); return; }
            pending = id;
            if (host == null || host.isFinishing() || host.isDestroyed() || !host.hasWindowFocus()) {
                finish(id, "NoPresenter", false);
                return;
            }
            try {
                if (show) { present(host, id, rewarded, placement); return; }
                clearSlot();
                if (initialized) load(host, id, rewarded, placement);
                else MobileAds.initialize(host.getApplicationContext(), ignored -> UI.post(() -> {
                    initialized = true;
                    if (pending == id && active(id)) load(host, id, rewarded, placement);
                }));
            } catch (RuntimeException | LinkageError error) {
                finish(id, "TestAdFailed", false);
            }
        });
    }

    private static void load(Activity host, long id, boolean rewarded, String placement) {
        try {
            AdRequest request = new AdRequest.Builder().build();
            if (rewarded) {
                RewardedAd.load(host.getApplicationContext(), VIDEO, request, new RewardedAdLoadCallback() {
                    @Override public void onAdLoaded(RewardedAd ad) {
                        if (pending != id || !active(id)) return;
                        video = ad;
                        loaded(id, placement);
                    }
                    @Override public void onAdFailedToLoad(LoadAdError error) { failed(id, error); }
                });
            } else {
                InterstitialAd.load(host.getApplicationContext(), PAGE, request, new InterstitialAdLoadCallback() {
                    @Override public void onAdLoaded(InterstitialAd ad) {
                        if (pending != id || !active(id)) return;
                        page = ad;
                        loaded(id, placement);
                    }
                    @Override public void onAdFailedToLoad(LoadAdError error) { failed(id, error); }
                });
            }
        } catch (RuntimeException | LinkageError error) { finish(id, "LoadFailed", false); }
    }

    private static void failed(long id, LoadAdError error) {
        finish(id, error.getCode() == AdRequest.ERROR_CODE_NO_FILL ? "NoFill" : "LoadFailed", false);
    }

    private static void loaded(long id, String placement) {
        slot = placement;
        loadedAt = SystemClock.elapsedRealtime();
        finish(id, "", false);
    }

    private static void present(Activity activity, long id, boolean rewarded, String placement) {
        if (!placement.equals(slot) || (rewarded ? video == null : page == null)
            || SystemClock.elapsedRealtime() - loadedAt >= 55 * 60 * 1000L) {
            finish(id, "NotLoaded", false);
            return;
        }
        presenting = true;
        final boolean[] earned = {false};
        FullScreenContentCallback callback = new FullScreenContentCallback() {
            @Override public void onAdDismissedFullScreenContent() { finish(id, "", earned[0]); }
            @Override public void onAdFailedToShowFullScreenContent(AdError error) { finish(id, "ShowFailed", false); }
        };
        RewardedAd rewardedAd = video;
        InterstitialAd interstitial = page;
        clearSlot(); // Consume the object before handing control to the SDK.
        if (rewarded) {
            rewardedAd.setFullScreenContentCallback(callback);
            rewardedAd.show(activity, ignored -> { if (id == pending && active(id)) earned[0] = true; });
        } else {
            interstitial.setFullScreenContentCallback(callback);
            interstitial.show(activity);
        }
    }
}
