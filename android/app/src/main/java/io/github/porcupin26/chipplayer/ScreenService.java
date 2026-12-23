package io.github.porcupin26.chipplayer;

import android.app.Service;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.Messenger;
import android.os.Process;
import android.os.RemoteException;
import android.view.Surface;

/** Lends the player's picture to ChipPlayer Screen (android/screen), which has a place for it on a parked car's display. Its messages are
 *  the same there. Only an app with our own signature is heard. */
public class ScreenService extends Service {
    static final int SURFACE = 1, TOUCH = 2, TEXT = 3, KEY = 4, GONE = 5; // from there
    static final int TYPING = 11, LEAVE = 12;                             // from here
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static Messenger other;

    @Override
    public IBinder onBind(Intent intent) {
        Bridge.open(this);
        return new Messenger(new Handler(Looper.getMainLooper()) {
            @Override
            public void handleMessage(Message m) {
                if (getPackageManager().checkSignatures(m.sendingUid, Process.myUid()) != PackageManager.SIGNATURE_MATCH) return;
                heed(m);
            }
        }).getBinder();
    }

    private static void heed(Message m) {
        Bundle b = m.getData();
        switch (m.what) {
            case SURFACE:
                other = m.replyTo;
                b.setClassLoader(Surface.class.getClassLoader());
                Surface surface = b.getParcelable("surface");
                if (surface == null) break;
                Bridge.screen(surface, m.arg1, m.arg2, b.getFloat("density", 1));
                surface.release(); // the player has taken hold of it
                break;
            case TOUCH: Bridge.touch(m.arg1, b.getFloat("x"), b.getFloat("y")); break;
            case TEXT: Bridge.typed(b.getString("text", "")); break;
            case KEY: if (!Bridge.key(m.arg1)) tell(LEAVE, 0, 0); break;
            case GONE: Bridge.screen(null, 0, 0, 1); break;
            default: break;
        }
    }

    @Override
    public boolean onUnbind(Intent intent) {
        Bridge.screen(null, 0, 0, 1);
        other = null;
        return false;
    }

    private static void tell(int what, int a, int b) {
        try {
            if (other != null) other.send(Message.obtain(null, what, a, b));
        } catch (RemoteException e) {
            other = null;
        }
    }

    /** The player wants a keyboard, or no more. On a thread of its own. */
    static void typing(boolean on) { main.post(() -> tell(TYPING, on ? 1 : 0, 0)); }
}
