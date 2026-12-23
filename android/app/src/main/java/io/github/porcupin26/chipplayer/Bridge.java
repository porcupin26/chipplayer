package io.github.porcupin26.chipplayer;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.os.Handler;
import android.os.Looper;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;

/** The way to the player in src/engine_android.cpp, which the window, the car and the notification share. */
final class Bridge {
    static {
        System.loadLibrary("SDL3");
        System.loadLibrary("main");
    }

    private static final Handler main = new Handler(Looper.getMainLooper());
    private static Context context;

    private Bridge() {}

    private static native void start(byte[] home);
    private static native void render(float[] to, int frames);
    private static native byte[] state();
    private static native byte[] children(byte[] id);
    private static native byte[] command(byte[] what, byte[] text, double number);
    static native int[] cover(int size);
    /** Another place for the picture, or null to have it back in the window. */
    static native void screen(android.view.Surface to, int width, int height, float density);
    static native void touch(int what, float x, float y); // 0 down, 1 up, 2 moved
    static native void typed(byte[] text);
    static native boolean key(int code);                  // false when there is nowhere to go back to

    static void open(Context any) {
        if (context != null) return;
        context = any.getApplicationContext();
        start(bytes(context.getFilesDir().getAbsolutePath()));
    }

    private static byte[] bytes(String s) { return s.getBytes(StandardCharsets.UTF_8); }
    private static String text(byte[] b) { return new String(b, StandardCharsets.UTF_8); }

    static void typed(String text) { typed(bytes(text)); }
    static String now() { return text(state()); }
    /** Not on the main thread: it may ask a server. */
    static String list(String id) { return text(children(bytes(id))); }
    /** The same goes for id, words and play. Gives an error, or an empty text. */
    static String ask(String what, String text, double number) { return text(command(bytes(what), bytes(text), number)); }
    static void ask(String what) { ask(what, "", 0); }

    // --- called by the player, on threads of its own ---

    static void changed(boolean unused) {
        main.post(() -> PlaybackService.update(context));
    }

    static void sound(boolean on) { Sound.set(on); }
    static void typing(boolean on) { ScreenService.typing(on); }

    /** Takes what the player makes to the loudspeaker. */
    private static final class Sound extends Thread {
        private static final Object lock = new Object();
        private static Sound running;
        private static boolean wanted;

        static void set(boolean on) {
            synchronized (lock) {
                wanted = on;
                if (on && running == null) (running = new Sound()).start();
            }
        }

        private Sound() { super("ChipPlayer sound"); }

        @Override
        public void run() {
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_AUDIO);
            final int rate = 48000, frames = 512;
            AudioTrack track = null;
            try {
                int least = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_FLOAT);
                track = new AudioTrack(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build(),
                        new AudioFormat.Builder().setSampleRate(rate).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setEncoding(AudioFormat.ENCODING_PCM_FLOAT).build(),
                        Math.max(least * 2, frames * 8 * 4), AudioTrack.MODE_STREAM, android.media.AudioManager.AUDIO_SESSION_ID_GENERATE);
                track.play();
                float[] buffer = new float[frames * 2];
                for (int after = 0; ; ) {
                    synchronized (lock) {
                        after = wanted ? 0 : after + 1;
                        if (after > 40) { // it has faded out, and what is left has been heard
                            running = null;
                            break;
                        }
                    }
                    render(buffer, frames);
                    if (track.write(buffer, 0, buffer.length, AudioTrack.WRITE_BLOCKING) < 0) throw new IllegalStateException("the sound output is gone");
                }
            } catch (RuntimeException e) {
                android.util.Log.w("ChipPlayer", "No sound", e);
                boolean retry;
                synchronized (lock) {
                    running = null;
                    retry = wanted;
                }
                if (retry) main.postDelayed(() -> { synchronized (lock) { if (wanted) set(true); } }, 1000);
            } finally {
                if (track != null) track.release();
            }
        }
    }

    /** Status, address of a redirect, error, body. The headers are names and values in turn. */
    static Object[] httpGet(String address, String[] headers, int limit) {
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
