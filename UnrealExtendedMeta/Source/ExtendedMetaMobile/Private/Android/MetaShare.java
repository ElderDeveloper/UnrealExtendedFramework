// Copyright Moon Punch Games. All Rights Reserved.
package com.moonpunch.extendedmeta;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.util.Base64;
import com.facebook.CallbackManager;
import com.facebook.FacebookCallback;
import com.facebook.FacebookException;
import com.facebook.share.Sharer;
import com.facebook.share.model.ShareLinkContent;
import com.facebook.share.model.SharePhoto;
import com.facebook.share.model.SharePhotoContent;
import com.facebook.share.widget.ShareDialog;
import org.json.JSONObject;

public final class MetaShare implements MetaMobile.Action {
    private static Bitmap photo(String encoded) {
        if (encoded.length() > 1398104) return null;
        byte[] data;
        try { data = Base64.decode(encoded, Base64.NO_WRAP); }
        catch (IllegalArgumentException invalid) { return null; }
        if (data.length == 0 || data.length > 1024 * 1024) return null;
        BitmapFactory.Options info = new BitmapFactory.Options();
        info.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(data, 0, data.length, info);
        if (!("image/png".equals(info.outMimeType) || "image/jpeg".equals(info.outMimeType)) ||
            info.outWidth < 1 || info.outHeight < 1 || info.outWidth > 2048 || info.outHeight > 2048 ||
            (long)info.outWidth * info.outHeight > 2097152L) return null;
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inScaled = false;
        options.inPreferredConfig = Bitmap.Config.ARGB_8888;
        Bitmap image = BitmapFactory.decodeByteArray(data, 0, data.length, options);
        if (image == null || image.getWidth() != info.outWidth || image.getHeight() != info.outHeight) return null;
        return image;
    }

    @Override public void start(Activity host, long id, String op, JSONObject args, CallbackManager callbacks) throws Exception {
        ShareDialog dialog = new ShareDialog(host);
        dialog.registerCallback(callbacks, new FacebookCallback<Sharer.Result>() {
            @Override public void onSuccess(Sharer.Result ignored) { MetaMobile.finish(id, "", ""); }
            @Override public void onCancel() { MetaMobile.finish(id, "Cancelled", ""); }
            @Override public void onError(FacebookException ignored) { MetaMobile.finish(id, "ShareFailed", ""); }
        });
        if (op.equals("Mobile.SharePhoto")) {
            Bitmap image = photo(args.getString("ImageBase64"));
            if (image == null) { MetaMobile.finish(id, "InvalidArgument", ""); return; }
            SharePhoto item = new SharePhoto.Builder().setBitmap(image).setUserGenerated(true).build();
            SharePhotoContent content = new SharePhotoContent.Builder().addPhoto(item).build();
            if (!dialog.canShow(content, ShareDialog.Mode.NATIVE)) { MetaMobile.finish(id, "NotAvailable", ""); return; }
            if (!MetaMobile.active(id)) { MetaMobile.finish(id, "Cancelled", ""); return; }
            dialog.show(content, ShareDialog.Mode.NATIVE);
            return;
        }
        Uri url = Uri.parse(args.getString("Url"));
        if (!"https".equals(url.getScheme()) || url.getHost() == null || url.getUserInfo() != null) {
            MetaMobile.finish(id, "InvalidArgument", "");
            return;
        }
        ShareLinkContent link = new ShareLinkContent.Builder().setContentUrl(url).build();
        if (!dialog.canShow(link)) { MetaMobile.finish(id, "NotAvailable", ""); return; }
        dialog.show(link);
    }
}
