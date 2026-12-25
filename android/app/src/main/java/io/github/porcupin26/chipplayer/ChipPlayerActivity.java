package io.github.porcupin26.chipplayer;

import android.Manifest;
import android.app.SearchManager;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.MediaStore;
import android.provider.OpenableColumns;

import org.libsdl.app.SDLActivity;

/** The window. What it shows and plays belongs to the player behind Bridge, which goes on without it. */
public class ChipPlayerActivity extends SDLActivity {
    private static java.lang.ref.WeakReference<ChipPlayerActivity> shown = new java.lang.ref.WeakReference<>(null);

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    @Override
    protected void onCreate(Bundle state) {
        Bridge.open(this);
        super.onCreate(state);
        if (Build.VERSION.SDK_INT >= 26 && mSurface != null) mSurface.setDefaultFocusHighlightEnabled(false);
        shown = new java.lang.ref.WeakReference<>(this);
        if (state == null) heed(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        heed(intent);
    }

    /** "Play Commando on ChipPlayer" */
    private static void heed(Intent intent) {
        if (intent == null || !MediaStore.INTENT_ACTION_MEDIA_PLAY_FROM_SEARCH.equals(intent.getAction())) return;
        String words = intent.getStringExtra(SearchManager.QUERY);
        PlaybackService.words(words != null ? words : "");
    }

    /** Asks once, when a tune plays for the first time. */
    static void askForNotifications() {
        ChipPlayerActivity a = shown.get();
        if (a != null && Build.VERSION.SDK_INT >= 33 && !a.isFinishing() && a.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            a.requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, 1);
    }

    /** A thumb on the stick at the edge is no swipe for going back. Called from src/main.cpp. */
    public void keepEdges(boolean on) {
        if (Build.VERSION.SDK_INT < 29) return;
        runOnUiThread(() -> {
            android.view.View v = getWindow().getDecorView();
            v.setSystemGestureExclusionRects(on ? java.util.Collections.singletonList(new android.graphics.Rect(0, 0, 10000, 10000)) : java.util.Collections.emptyList());
        });
    }

    /** The name of a file that was picked, which also says what kind of tune it is. Called from src/main.cpp. */
    public String fileName(String uri) {
        Uri u = Uri.parse(uri);
        try (Cursor c = getContentResolver().query(u, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0);
        } catch (RuntimeException ignored) {
        }
        String last = u.getLastPathSegment();
        return last != null ? last : "tune";
    }
}
