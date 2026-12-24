package io.github.porcupin26.chipplayer;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.graphics.Bitmap;
import android.media.AudioAttributes;
import android.media.AudioManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.PowerManager;
import android.os.Process;
import android.os.SystemClock;
import android.support.v4.media.MediaBrowserCompat.MediaItem;
import android.support.v4.media.MediaDescriptionCompat;
import android.support.v4.media.MediaMetadataCompat;
import android.support.v4.media.session.MediaSessionCompat;
import android.support.v4.media.session.PlaybackStateCompat;

import androidx.core.app.NotificationCompat;
import androidx.core.content.ContextCompat;
import androidx.media.AudioAttributesCompat;
import androidx.media.AudioFocusRequestCompat;
import androidx.media.AudioManagerCompat;
import androidx.media.MediaBrowserServiceCompat;
import androidx.media.MediaSessionManager;
import androidx.media.session.MediaButtonReceiver;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Shows cars, watches, headsets and the lock screen what plays, does what they ask, and keeps Android from ending it. */
public class PlaybackService extends MediaBrowserServiceCompat {
    private static final String CHANNEL = "playback", CAR = "com.google.android.projection.gearhead";
    private static final String REPEAT_TUNE = "repeat tune", REPEAT_SONG = "repeat song", TUNE_BEFORE = "tune-", TUNE_AFTER = "tune+";
    // Those that may see the lists, besides the system and whoever the user lets control media
    private static final Set<String> KNOWN = new HashSet<>(Arrays.asList(CAR, "com.google.android.googlequicksearchbox", "com.google.android.wearable.app",
            "com.google.android.carassistant", "com.google.android.apps.gemini", "com.android.car.media", "com.android.car.carlauncher", "com.google.android.apps.automotive.templates.host",
            "com.android.bluetooth", "com.google.android.bluetooth", "com.android.systemui"));

    private static PlaybackService self;
    private final ExecutorService slow = Executors.newSingleThreadExecutor(), orders = Executors.newSingleThreadExecutor();
    private MediaSessionCompat session;
    private PowerManager.WakeLock wake;
    private AudioFocusRequestCompat focus;
    private boolean focused, resumeLater, inFront, noisy, car, asked;
    private String pictured = "", trouble = "", listed = "";
    private Bitmap picture;
    private Uri pictureAddress;
    private boolean playing;
    private int pending; // orders on their way

    /** Something about the player has changed. On the main thread. */
    static void update(Context context) {
        if (self != null) {
            self.show();
            return;
        }
        try {
            if (new JSONObject(Bridge.now()).getBoolean("playing")) ContextCompat.startForegroundService(context, new Intent(context, PlaybackService.class));
        } catch (JSONException | RuntimeException e) {
            android.util.Log.w("ChipPlayer", "Playing without a service", e); // started from the background
        }
    }

    /** Somebody has asked for this by voice. */
    static void words(String words) {
        new Thread(() -> Bridge.ask("words", words, 0), "ChipPlayer words").start();
    }

    // --- its life ---

    @Override
    public void onCreate() {
        super.onCreate();
        Bridge.open(this);
        self = this;
        if (Build.VERSION.SDK_INT >= 26) getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel(CHANNEL, "Playing", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, ChipPlayerActivity.class), PendingIntent.FLAG_IMMUTABLE);
        session = new MediaSessionCompat(this, "ChipPlayer");
        session.setSessionActivity(open);
        session.setCallback(new Orders());
        setSessionToken(session.getSessionToken());
        focus = new AudioFocusRequestCompat.Builder(AudioManagerCompat.AUDIOFOCUS_GAIN)
                .setAudioAttributes(new AudioAttributesCompat.Builder().setUsage(AudioAttributesCompat.USAGE_MEDIA).setContentType(AudioAttributesCompat.CONTENT_TYPE_MUSIC).build())
                .setOnAudioFocusChangeListener(this::focusChanged).build(); // where somebody only speaks for a moment, Android turns us down by itself
        wake = ((PowerManager) getSystemService(POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "chipplayer:playing");
        wake.setReferenceCounted(false);
        show();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        toFront(); // it was promised to Android
        MediaButtonReceiver.handleIntent(session, intent);
        show();
        return START_NOT_STICKY;
    }

    @Override
    public void onTaskRemoved(Intent root) {
        if (car) return; // the app was swept away on the phone, but the car plays on
        Bridge.ask("pause");
        end();
    }

    @Override
    public boolean onUnbind(Intent intent) {
        car = false;
        return super.onUnbind(intent);
    }

    private void end() {
        toBack(true);
        stopSelf();
    }

    @Override
    public void onDestroy() {
        self = null;
        if (playing) Bridge.ask("pause");
        quiet();
        session.setActive(false);
        session.release();
        slow.shutdown();
        orders.shutdown();
        super.onDestroy();
    }

    // --- being heard ---

    private final BroadcastReceiver unplugged = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            pause();
        }
    };

    private void focusChanged(int change) {
        if (change == AudioManager.AUDIOFOCUS_GAIN) {
            if (resumeLater) order("play", "", 0);
            resumeLater = false;
        } else if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
            resumeLater = change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT && playing;
            if (change == AudioManager.AUDIOFOCUS_LOSS) focused = false;
            Bridge.ask("pause");
            show();
        }
    }

    private void loud() {
        if (!focused) {
            focused = AudioManagerCompat.requestAudioFocus((AudioManager) getSystemService(AUDIO_SERVICE), focus) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
            if (!focused) { // there is a call
                Bridge.ask("pause");
                return;
            }
        }
        if (!noisy) ContextCompat.registerReceiver(this, unplugged, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY), ContextCompat.RECEIVER_EXPORTED);
        noisy = true;
        wake.acquire(4 * 60 * 60 * 1000L);
    }

    private void quiet() {
        if (noisy) unregisterReceiver(unplugged);
        noisy = false;
        if (wake.isHeld()) wake.release();
        if (focused && !resumeLater) {
            AudioManagerCompat.abandonAudioFocusRequest((AudioManager) getSystemService(AUDIO_SERVICE), focus);
            focused = false;
        }
    }

    // --- what the others see ---

    private void show() {
        JSONObject s;
        try {
            s = new JSONObject(Bridge.now());
        } catch (JSONException e) {
            return;
        }
        boolean was = playing, loading = s.optBoolean("loading"), any = s.optBoolean("any");
        playing = s.optBoolean("playing");
        if (playing || loading) trouble = "";
        String title = s.optString("title"), author = s.optString("author"), wrong = trouble.isEmpty() ? s.optString("trouble") : trouble;
        int tune = s.optInt("song"), tunes = s.optInt("songs"); // a song is a file, and may hold several tunes

        long can = PlaybackStateCompat.ACTION_PLAY | PlaybackStateCompat.ACTION_PAUSE | PlaybackStateCompat.ACTION_PLAY_PAUSE | PlaybackStateCompat.ACTION_STOP
                | PlaybackStateCompat.ACTION_PLAY_FROM_MEDIA_ID | PlaybackStateCompat.ACTION_PLAY_FROM_SEARCH;
        if (any) can |= PlaybackStateCompat.ACTION_SEEK_TO;
        if (s.optBoolean("next")) can |= PlaybackStateCompat.ACTION_SKIP_TO_NEXT;
        if (s.optBoolean("previous")) can |= PlaybackStateCompat.ACTION_SKIP_TO_PREVIOUS;
        int state = loading ? PlaybackStateCompat.STATE_BUFFERING : playing ? PlaybackStateCompat.STATE_PLAYING : !wrong.isEmpty() ? PlaybackStateCompat.STATE_ERROR
                : any ? PlaybackStateCompat.STATE_PAUSED : PlaybackStateCompat.STATE_NONE;
        PlaybackStateCompat.Builder b = new PlaybackStateCompat.Builder().setActions(can)
                .setState(state, (long) (s.optDouble("position") * 1000), playing ? 1 : 0, SystemClock.elapsedRealtime());
        if (state == PlaybackStateCompat.STATE_ERROR) b.setErrorMessage(PlaybackStateCompat.ERROR_CODE_APP_ERROR, wrong);
        int repeat = s.optInt("repeat"); // 1: the tune, 2: the song
        if (tunes > 1) {
            b.addCustomAction(TUNE_BEFORE, "Previous tune of this song", R.drawable.ic_song_before);
            b.addCustomAction(TUNE_AFTER, "Next tune of this song", R.drawable.ic_song_after);
            b.addCustomAction(REPEAT_TUNE, repeat == 1 ? "Repeat tune is on" : "Repeat tune is off", repeat == 1 ? R.drawable.ic_repeat_tune_on : R.drawable.ic_repeat_tune);
        }
        boolean again = tunes > 1 ? repeat == 2 : repeat != 0;
        b.addCustomAction(REPEAT_SONG, again ? "Repeat song is on" : "Repeat song is off", again ? R.drawable.ic_repeat_on : R.drawable.ic_repeat);
        session.setPlaybackState(b.build());

        if (any || loading) {
            String kind = s.optString("format") + (any ? "+" : "-");
            if (picture == null || !kind.equals(pictured)) {
                pictured = kind;
                picture = Bitmap.createBitmap(Bridge.cover(512), 512, 512, Bitmap.Config.ARGB_8888);
                pictureAddress = CoverProvider.keep(this, kind, picture);
            }
            // Cars show the title and the artist, and hardly ever the album, so the number of the tune goes with the artist.
            if (tunes > 1) author = "Tune " + tune + "/" + tunes + (author.isEmpty() ? "" : " \u00b7 " + author);
            MediaMetadataCompat.Builder m = new MediaMetadataCompat.Builder().putString(MediaMetadataCompat.METADATA_KEY_TITLE, title)
                    .putString(MediaMetadataCompat.METADATA_KEY_ARTIST, author).putString(MediaMetadataCompat.METADATA_KEY_ALBUM, s.optString("released"))
                    .putBitmap(MediaMetadataCompat.METADATA_KEY_ALBUM_ART, picture);
            if (pictureAddress != null) m.putString(MediaMetadataCompat.METADATA_KEY_ALBUM_ART_URI, pictureAddress.toString()).putString(MediaMetadataCompat.METADATA_KEY_DISPLAY_ICON_URI, pictureAddress.toString());
            if (any && !loading) m.putLong(MediaMetadataCompat.METADATA_KEY_DURATION, (long) (s.optDouble("length") * 1000));
            session.setMetadata(m.build());
        }
        if (playing || loading) session.setActive(true);
        if (playing && !title.equals(listed)) { // it is among the recent ones in a moment
            listed = title;
            new Handler(getMainLooper()).postDelayed(() -> { if (self == this) notifyChildrenChanged("recent"); }, 4000);
        }

        if (playing) {
            if (inFront || !startFront()) loud(); // since Android 15 only those in front get to be heard, so that comes first
            if (!asked) ChipPlayerActivity.askForNotifications();
            asked = true;
        } else if (was) quiet();
        // While a call lasts it stays in front: Android would not let it come back by itself.
        if (inFront && !playing && !loading && !resumeLater && pending == 0) toBack(false);
        else if (session.isActive()) note();
    }

    private Notification notification() {
        MediaMetadataCompat m = session.getController().getMetadata();
        NotificationCompat.Builder b = new NotificationCompat.Builder(this, CHANNEL).setSmallIcon(R.drawable.ic_note).setContentIntent(session.getController().getSessionActivity())
                .setVisibility(NotificationCompat.VISIBILITY_PUBLIC).setOngoing(playing).setShowWhen(false)
                .setDeleteIntent(MediaButtonReceiver.buildMediaButtonPendingIntent(this, PlaybackStateCompat.ACTION_STOP))
                .setContentTitle(m != null ? m.getString(MediaMetadataCompat.METADATA_KEY_TITLE) : "ChipPlayer")
                .setContentText(m != null ? m.getString(MediaMetadataCompat.METADATA_KEY_ARTIST) : "").setLargeIcon(picture)
                .addAction(R.drawable.ic_previous, "Previous", MediaButtonReceiver.buildMediaButtonPendingIntent(this, PlaybackStateCompat.ACTION_SKIP_TO_PREVIOUS))
                .addAction(playing ? R.drawable.ic_pause : R.drawable.ic_play, playing ? "Pause" : "Play",
                        MediaButtonReceiver.buildMediaButtonPendingIntent(this, playing ? PlaybackStateCompat.ACTION_PAUSE : PlaybackStateCompat.ACTION_PLAY))
                .addAction(R.drawable.ic_next, "Next", MediaButtonReceiver.buildMediaButtonPendingIntent(this, PlaybackStateCompat.ACTION_SKIP_TO_NEXT))
                .setStyle(new androidx.media.app.NotificationCompat.MediaStyle().setMediaSession(session.getSessionToken()).setShowActionsInCompactView(0, 1, 2));
        return b.build();
    }

    private void note() {
        try {
            getSystemService(NotificationManager.class).notify(1, notification());
        } catch (RuntimeException e) {
            android.util.Log.w("ChipPlayer", "No notification", e);
        }
    }

    /** A service that only a car is bound to has to be started as well, or it would end with the connection. */
    private boolean startFront() {
        try {
            ContextCompat.startForegroundService(this, new Intent(this, PlaybackService.class));
            return true;
        } catch (RuntimeException e) {
            android.util.Log.w("ChipPlayer", "Playing in the background", e);
            return false;
        }
    }

    private void toFront() {
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(1, notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            else startForeground(1, notification());
            inFront = true;
        } catch (RuntimeException e) {
            android.util.Log.w("ChipPlayer", "Not in front", e);
        }
    }

    private void toBack(boolean gone) {
        stopForeground(gone ? STOP_FOREGROUND_REMOVE : STOP_FOREGROUND_DETACH);
        inFront = false;
        if (gone) getSystemService(NotificationManager.class).cancel(1);
        else note();
    }

    // --- what the others ask for ---

    private void order(String what, String text, double number) {
        pending++;
        orders.execute(() -> {
            String wrong = Bridge.ask(what, text, number);
            ContextCompat.getMainExecutor(this).execute(() -> {
                pending--;
                if (self != this) return;
                if (!wrong.isEmpty()) {
                    trouble = wrong;
                    session.setActive(true);
                }
                show();
            });
        });
    }

    private void pause() {
        resumeLater = false;
        Bridge.ask("pause");
        show();
    }

    private final class Orders extends MediaSessionCompat.Callback {
        @Override public void onPlay() { resumeLater = false; order("play", "", 0); }
        @Override public void onPause() { pause(); }
        @Override public void onStop() { pause(); end(); }
        @Override public void onSkipToNext() { Bridge.ask("skip", "", 1); }
        @Override public void onSkipToPrevious() { Bridge.ask("skip", "", -1); }
        @Override public void onSeekTo(long at) { Bridge.ask("seek", "", at / 1000.); }
        @Override public void onPlayFromMediaId(String id, Bundle extras) { order("id", id, 0); }
        @Override public void onPlayFromSearch(String words, Bundle extras) { order("words", words != null ? words : "", 0); }
        @Override public void onCustomAction(String action, Bundle extras) {
            if (REPEAT_TUNE.equals(action) || REPEAT_SONG.equals(action)) {
                try {
                    JSONObject s = new JSONObject(Bridge.now());
                    int is = s.optInt("repeat"), wanted = REPEAT_TUNE.equals(action) ? 1 : 2;
                    Bridge.ask("repeat", "", is == wanted || (is != 0 && s.optInt("songs") < 2) ? 0 : wanted);
                } catch (JSONException ignored) {
                }
            } else if (TUNE_BEFORE.equals(action)) Bridge.ask("song", "", -1);
            else if (TUNE_AFTER.equals(action)) Bridge.ask("song", "", 1);
        }
    }

    // --- the lists ---

    private boolean mayBrowse(String name, int uid) {
        if (uid == Process.myUid() || uid == Process.SYSTEM_UID || KNOWN.contains(name)) return true;
        if (getPackageManager().checkSignatures(uid, Process.myUid()) == PackageManager.SIGNATURE_MATCH) return true;
        try {
            return MediaSessionManager.getSessionManager(this).isTrustedForMediaControl(getCurrentBrowserInfo());
        } catch (RuntimeException e) {
            return false;
        }
    }

    @Override
    public BrowserRoot onGetRoot(String name, int uid, Bundle hints) {
        if (!mayBrowse(name, uid)) return null;
        if (CAR.equals(name) || name.startsWith("com.android.car.")) car = true;
        Bundle extras = new Bundle();
        extras.putBoolean("android.media.browse.SEARCH_SUPPORTED", true);
        extras.putBoolean("android.media.browse.CONTENT_STYLE_SUPPORTED", true);
        extras.putInt("android.media.browse.CONTENT_STYLE_BROWSABLE_HINT", 1); // lists, not tiles
        extras.putInt("android.media.browse.CONTENT_STYLE_PLAYABLE_HINT", 1);
        if (hints != null && hints.getBoolean(BrowserRoot.EXTRA_RECENT)) {
            extras.putBoolean(BrowserRoot.EXTRA_RECENT, true);
            return new BrowserRoot("last", extras);
        }
        return new BrowserRoot("/", extras);
    }

    @Override
    public void onLoadChildren(String id, Result<List<MediaItem>> result) {
        result.detach();
        slow.execute(() -> result.sendResult(items(id)));
    }

    @Override
    public void onSearch(String words, Bundle extras, Result<List<MediaItem>> result) {
        result.detach();
        slow.execute(() -> {
            List<MediaItem> tunes = new ArrayList<>();
            for (MediaItem i : items("find:" + words)) if (i.isPlayable()) tunes.add(i);
            result.sendResult(tunes);
        });
    }

    private List<MediaItem> items(String id) {
        List<MediaItem> all = new ArrayList<>();
        try {
            JSONArray list = new JSONArray(Bridge.list(id));
            for (int i = 0; i < list.length(); i++) {
                JSONObject n = list.getJSONObject(i);
                String name = n.getString("id");
                MediaDescriptionCompat.Builder d = new MediaDescriptionCompat.Builder().setMediaId(name).setTitle(n.getString("title"));
                if (!n.getString("detail").isEmpty()) d.setSubtitle(n.getString("detail"));
                int icon = name.equals("recent") ? R.drawable.ic_recent : name.equals("bundled") ? R.drawable.ic_note : name.equals("mine") ? R.drawable.ic_mine : name.equals("server") ? R.drawable.ic_server : 0;
                if (icon != 0) d.setIconUri(Uri.parse("android.resource://" + getPackageName() + "/drawable/" + getResources().getResourceEntryName(icon)));
                all.add(new MediaItem(d.build(), n.getBoolean("folder") ? MediaItem.FLAG_BROWSABLE : MediaItem.FLAG_PLAYABLE));
            }
        } catch (JSONException e) {
            android.util.Log.w("ChipPlayer", "A list cannot be read", e);
        }
        return all;
    }
}
