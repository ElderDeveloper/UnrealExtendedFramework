// Copyright Moon Punch Games. All Rights Reserved.
package com.moonpunch.extendedmeta;

import android.app.Activity;
import com.facebook.AccessToken;
import com.facebook.CallbackManager;
import com.facebook.FacebookCallback;
import com.facebook.FacebookException;
import com.facebook.login.LoginManager;
import com.facebook.login.LoginResult;
import java.util.Collections;
import org.json.JSONObject;

public final class MetaLogin implements MetaMobile.Action {
    private static void complete(long id, AccessToken token) {
        if (token == null || token.isExpired() || token.isDataAccessExpired()) {
            MetaMobile.finish(id, "NotSignedIn", "");
        } else {
            MetaMobile.finish(id, "", token.getToken());
        }
    }

    @Override public void start(Activity host, long id, String op, JSONObject args, CallbackManager callbacks) {
        LoginManager manager = LoginManager.getInstance();
        if (op.equals("Mobile.Logout")) {
            manager.logOut();
            MetaMobile.finish(id, "", "");
        } else if (op.equals("Mobile.Restore")) {
            complete(id, AccessToken.getCurrentAccessToken());
        } else if (op.equals("Mobile.Login")) {
            manager.registerCallback(callbacks, new FacebookCallback<LoginResult>() {
                @Override public void onSuccess(LoginResult reply) { complete(id, reply.getAccessToken()); }
                @Override public void onCancel() { MetaMobile.finish(id, "Cancelled", ""); }
                @Override public void onError(FacebookException ignored) { MetaMobile.finish(id, "LoginFailed", ""); }
            });
            manager.logIn(host, Collections.singletonList("public_profile"));
        } else {
            MetaMobile.finish(id, "NotAvailable", "");
        }
    }
}
