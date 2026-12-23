package io.github.porcupin26.chipplayer.screen;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.Messenger;
import android.os.RemoteException;
import android.text.InputType;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import android.widget.TextView;

/** Has a surface and fingers. ChipPlayer paints on the one and is told of the other; see ScreenService there. */
public class ScreenActivity extends Activity implements SurfaceHolder.Callback {
    private static final String PLAYER = "io.github.porcupin26.chipplayer";
    private static final int SURFACE = 1, TOUCH = 2, TEXT = 3, KEY = 4, GONE = 5, TYPING = 11, LEAVE = 12; // as in ScreenService

    private Picture picture;
    private TextView note;
    private Messenger player;
    private boolean bound, ready;
    private int width, height;

    private final Messenger here = new Messenger(new Handler(Looper.getMainLooper()) {
        @Override
        public void handleMessage(Message m) {
            if (m.what == TYPING) picture.typing(m.arg1 != 0);
            else if (m.what == LEAVE) finish();
        }
    });
    private final ServiceConnection line = new ServiceConnection() {
        @Override
        public void onServiceConnected(ComponentName name, IBinder binder) {
            player = new Messenger(binder);
            lend();
        }

        @Override
        public void onServiceDisconnected(ComponentName name) { // Android starts it again, and we hear of it
            player = null;
            say("ChipPlayer has stopped");
        }
    };

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        picture = new Picture(this);
        picture.getHolder().addCallback(this);
        note = new TextView(this);
        note.setTextSize(20);
        note.setTextColor(0xffeee4cc);
        note.setGravity(Gravity.CENTER);
        FrameLayout all = new FrameLayout(this);
        all.setBackgroundColor(Color.BLACK);
        all.addView(picture);
        all.addView(note);
        all.setOnApplyWindowInsetsListener((v, i) -> {
            android.graphics.Insets edge = i.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(edge.left, edge.top, edge.right, edge.bottom);
            return WindowInsets.CONSUMED;
        });
        setContentView(all);
        WindowInsetsController bars = getWindow().getInsetsController();
        if (bars != null) {
            bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            bars.hide(WindowInsets.Type.systemBars());
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        say("");
        try {
            bound = bindService(new Intent().setClassName(PLAYER, PLAYER + ".ScreenService"), line, Context.BIND_AUTO_CREATE | Context.BIND_IMPORTANT);
        } catch (SecurityException e) {
            bound = false;
        }
        if (!bound) say("Install ChipPlayer 0.12 or newer as well");
    }

    @Override
    protected void onStop() { // the car drives: the music goes on, the picture does not
        send(GONE, 0, 0, null);
        if (bound) unbindService(line);
        bound = false;
        player = null;
        super.onStop();
    }

    private void say(String text) {
        note.setText(text);
        note.setVisibility(text.isEmpty() ? android.view.View.GONE : android.view.View.VISIBLE);
    }

    private void send(int what, int a, int b, Bundle more) {
        if (player == null) return;
        Message m = Message.obtain(null, what, a, b);
        m.replyTo = here;
        if (more != null) m.setData(more);
        try {
            player.send(m);
        } catch (RemoteException e) {
            player = null;
        }
    }

    private void lend() {
        if (!ready || player == null) return;
        say("");
        Bundle b = new Bundle();
        b.putParcelable("surface", picture.getHolder().getSurface());
        b.putFloat("density", getResources().getDisplayMetrics().density);
        send(SURFACE, width, height, b);
    }

    @Override public void surfaceCreated(SurfaceHolder holder) {}
    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int w, int h) {
        ready = true;
        width = w;
        height = h;
        lend();
    }
    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        ready = false;
        send(GONE, 0, 0, null);
    }

    @Override
    @SuppressWarnings({"deprecation", "GestureBackNavigation"})
    public void onBackPressed() {
        if (player == null) super.onBackPressed();
        else send(KEY, KeyEvent.KEYCODE_BACK, 0, null);
    }

    private final class Picture extends SurfaceView {
        private boolean writing;

        Picture(Context c) {
            super(c);
            setFocusable(true);
            setFocusableInTouchMode(true);
            setDefaultFocusHighlightEnabled(false);
        }

        @Override
        @SuppressWarnings("ClickableViewAccessibility")
        public boolean onTouchEvent(MotionEvent e) {
            int what = e.getActionMasked();
            if (what != MotionEvent.ACTION_DOWN && what != MotionEvent.ACTION_UP && what != MotionEvent.ACTION_MOVE && what != MotionEvent.ACTION_CANCEL) return true;
            Bundle b = new Bundle();
            b.putFloat("x", e.getX());
            b.putFloat("y", e.getY());
            send(TOUCH, what == MotionEvent.ACTION_DOWN ? 0 : what == MotionEvent.ACTION_MOVE ? 2 : 1, 0, b);
            return true;
        }

        void typing(boolean on) {
            writing = on;
            InputMethodManager keyboard = getSystemService(InputMethodManager.class);
            if (on) {
                requestFocus();
                keyboard.restartInput(this);
                keyboard.showSoftInput(this, 0);
            } else {
                keyboard.hideSoftInputFromWindow(getWindowToken(), 0);
                keyboard.restartInput(this);
            }
        }

        private void text(CharSequence s) {
            Bundle b = new Bundle();
            b.putString("text", s.toString());
            send(TEXT, 0, 0, b);
        }

        @Override public boolean onCheckIsTextEditor() { return writing; }
        @Override
        public InputConnection onCreateInputConnection(EditorInfo info) {
            if (!writing) return null;
            info.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS; // whole letters, no guesses
            info.imeOptions = EditorInfo.IME_ACTION_SEARCH | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI;
            return new BaseInputConnection(this, false) {
                @Override public boolean commitText(CharSequence s, int at) {
                    if ("\n".contentEquals(s)) ScreenActivity.this.send(KEY, KeyEvent.KEYCODE_ENTER, 0, null);
                    else text(s);
                    return true;
                }
                @Override public boolean deleteSurroundingText(int before, int after) {
                    for (int i = 0; i < before; i++) ScreenActivity.this.send(KEY, KeyEvent.KEYCODE_DEL, 0, null);
                    return true;
                }
                @Override public boolean performEditorAction(int action) {
                    ScreenActivity.this.send(KEY, KeyEvent.KEYCODE_ENTER, 0, null);
                    return true;
                }
            };
        }

        @Override
        public boolean onKeyDown(int code, KeyEvent e) {
            if (code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_DEL) send(KEY, code, 0, null);
            else if (e.getUnicodeChar() >= 32) text(new String(Character.toChars(e.getUnicodeChar())));
            else return super.onKeyDown(code, e);
            return true;
        }
    }
}
