package io.github.porcupin26.chipplayer;

import android.Manifest;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.OpenableColumns;

import org.libsdl.app.SDLActivity;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/** What the player needs from Android, called from src/main.cpp and src/net/http_android.cpp. */
public class ChipPlayerActivity extends SDLActivity {
    static native void askPause();

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (Build.VERSION.SDK_INT >= 26 && mSurface != null) mSurface.setDefaultFocusHighlightEnabled(false);
    }

    /** Keeps the player alive in the background while it plays. */
    public void setPlaying(final boolean on) {
        runOnUiThread(() -> {
            Intent service = new Intent(this, PlaybackService.class);
            if (!on) {
                stopService(service);
                return;
            }
            if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
                requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, 1);
            try {
                if (Build.VERSION.SDK_INT >= 26) startForegroundService(service);
                else startService(service);
            } catch (RuntimeException e) {
                android.util.Log.w("ChipPlayer", "Playing without a service", e); // started from the background
            }
        });
    }

    /** The name of a file that was picked, which also says what kind of tune it is. */
    public String fileName(String uri) {
        Uri u = Uri.parse(uri);
        try (Cursor c = getContentResolver().query(u, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0);
        } catch (RuntimeException ignored) {
        }
        String last = u.getLastPathSegment();
        return last != null ? last : "tune";
    }

    /** Status, address of a redirect, error, body. The headers are names and values in turn. */
    public static Object[] httpGet(String address, String[] headers, int limit) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(address).openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(15000);
            c.setReadTimeout(30000);
            c.setUseCaches(false);
            for (int i = 0; i + 1 < headers.length; i += 2) c.setRequestProperty(headers[i], headers[i + 1]);
            int status = c.getResponseCode();
            ByteArrayOutputStream body = new ByteArrayOutputStream();
            try (InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream()) {
                byte[] part = new byte[65536];
                for (int n; in != null && (n = in.read(part)) > 0; ) {
                    if (body.size() + n > limit) return new Object[] {"0", "", "The answer is too long", null};
                    body.write(part, 0, n);
                }
            }
            String to = c.getHeaderField("Location");
            return new Object[] {Integer.toString(status), to != null ? to : "", "", body.toByteArray()};
        } catch (Exception e) {
            String why = e instanceof java.net.UnknownHostException ? "The server's name is not known" : e.getMessage();
            return new Object[] {"0", "", why != null ? why : e.toString(), null};
        } finally {
            if (c != null) c.disconnect();
        }
    }
}
