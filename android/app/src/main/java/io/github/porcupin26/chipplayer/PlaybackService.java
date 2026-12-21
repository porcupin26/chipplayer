package io.github.porcupin26.chipplayer;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.media.AudioManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;

/** Runs while a tune plays, so that Android lets it play on with the screen off. The sound itself is made by the native code. */
public class PlaybackService extends Service {
    private static final String CHANNEL = "playback", PAUSE = "pause";
    private PowerManager.WakeLock wake;
    private boolean running;

    private final AudioManager.OnAudioFocusChangeListener focus = change -> {
        if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) ChipPlayerActivity.askPause();
    };
    private final BroadcastReceiver unplugged = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            ChipPlayerActivity.askPause();
        }
    };

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    @SuppressWarnings("deprecation")
    public int onStartCommand(Intent intent, int flags, int id) {
        if (intent != null && PAUSE.equals(intent.getAction())) {
            ChipPlayerActivity.askPause();
            return START_NOT_STICKY;
        }
        if (running) return START_NOT_STICKY;
        running = true;
        NotificationManager manager = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        if (Build.VERSION.SDK_INT >= 26) manager.createNotificationChannel(new NotificationChannel(CHANNEL, "Playing", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, ChipPlayerActivity.class), PendingIntent.FLAG_IMMUTABLE);
        PendingIntent pause = PendingIntent.getService(this, 1, new Intent(this, PlaybackService.class).setAction(PAUSE), PendingIntent.FLAG_IMMUTABLE);
        Notification.Builder builder = Build.VERSION.SDK_INT >= 26 ? new Notification.Builder(this, CHANNEL) : new Notification.Builder(this);
        Notification note = builder.setSmallIcon(R.drawable.ic_note).setContentTitle("ChipPlayer").setContentText("Playing").setContentIntent(open).setOngoing(true)
                .addAction(new Notification.Action.Builder(null, "Pause", pause).build()).build();
        if (Build.VERSION.SDK_INT >= 29) startForeground(1, note, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        else startForeground(1, note);

        ((AudioManager) getSystemService(AUDIO_SERVICE)).requestAudioFocus(focus, AudioManager.STREAM_MUSIC, AudioManager.AUDIOFOCUS_GAIN);
        registerReceiver(unplugged, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
        wake = ((PowerManager) getSystemService(POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "chipplayer:playing");
        wake.acquire(4 * 60 * 60 * 1000L);
        return START_NOT_STICKY;
    }

    @Override
    public void onTaskRemoved(Intent root) {
        stopSelf();
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onDestroy() {
        if (running) {
            ((AudioManager) getSystemService(AUDIO_SERVICE)).abandonAudioFocus(focus);
            unregisterReceiver(unplugged);
            if (wake.isHeld()) wake.release();
        }
        super.onDestroy();
    }
}
