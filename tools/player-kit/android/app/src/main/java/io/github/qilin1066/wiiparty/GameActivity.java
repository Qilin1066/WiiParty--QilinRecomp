package io.github.qilin1066.wiiparty;

import org.libsdl.app.SDLActivity;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.graphics.Insets;
import android.graphics.Color;
import android.graphics.Rect;
import android.content.res.ColorStateList;
import android.hardware.display.DisplayManager;
import android.view.InputDevice;
import android.view.Display;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.RelativeLayout;

// SDL's activity, with the touch controls over it and a Settings button for
// the game's settings menu (rp/src/android_touch.cpp has the natives).
public final class GameActivity extends SDLActivity {
    // The game process's own settings (the overlay's Tap): written by it alone.
    private static final String GAME_CONTROLS = "game-controls";
    // Whether the touch controls are shown, from LauncherActivity's "Use touch controls" (its own setting,
    // which this process never reads: each process holds its own copy of a preferences file).
    static final String TOUCH = "io.github.qilin1066.wiiparty.touch";
    static final String TOUCH_SIZE = TOUCH + "Size", TOUCH_OPACITY = TOUCH + "Opacity";  // (percent, the launcher's too)
    // How long the game's own ending (party/src/main.cpp's before_exit: the pipeline cache saved for the
    // next start, the saves' last write) is waited for when the screen closes, before the process ends.
    // SDL's onDestroy waits 1 s only. LauncherActivity waits longer for the process (DeviceBuild.endGameProcess).
    static final long EXIT_WAIT_MS = 5000;
    static native void nativeTouch(int buttons, int x, int y);
    static native void nativeConfigure(boolean touch, boolean tapA);
    static native void nativeResumed(boolean resumed);
    static native int nativeUiState();
    static native void nativeSettings();
    static native void nativeSurface();
    static native void nativeSaving(boolean saving);
    private TouchControls controls;
    private Button settings;
    private boolean resumed;
    private boolean touch;
    private final Handler handler = new Handler(Looper.getMainLooper());
    // The game's word (main.cpp): the pictures a second it shows, 0 for as many as the screen does. The screen's own rate
    // then follows where it can do so unseen: 60 pictures a second on a screen at 90 come unevenly, and one at 120 only
    // empties the battery.
    private static final int PICTURE_RATE=0x8001;
    private int pictureRate;
    private void askPictureRate() {
        Surface surface=mSurface.getHolder().getSurface();
        if (surface.isValid()) surface.setFrameRate(pictureRate,Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
    }
    @Override protected boolean onUnhandledMessage(int command,Object value) {
        if (command!=PICTURE_RATE || !(value instanceof Integer)) return false;
        pictureRate=(Integer)value;
        if (mSurface!=null) askPictureRate();
        return true;
    }
    // SDL reads the screen's rate only when the surface changes, and the game times its frames by it.
    private float screenRate;
    private final DisplayManager.DisplayListener screens=new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int display) {}
        @Override public void onDisplayRemoved(int display) {}
        @Override public void onDisplayChanged(int display) {
            Display screen=getDisplay();
            if (screen==null || screen.getDisplayId()!=display || mSurface==null) return;
            float rate=screen.getRefreshRate();
            Rect picture=mSurface.getHolder().getSurfaceFrame(), whole=getWindowManager().getMaximumWindowMetrics().getBounds();
            if (Math.abs(rate-screenRate)<0.5f || picture.isEmpty() || !mSurface.getHolder().getSurface().isValid()) return;
            screenRate=rate;
            nativeSetScreenResolution(picture.width(),picture.height(),whole.width(),whole.height(),
                getResources().getConfiguration().densityDpi/160f,rate);
            onNativeResize();
        }
    };
    private final Runnable refresh = new Runnable() {
        private int passes;
        @Override public void run() {
            if (controls == null || isFinishing()) return;
            int state=nativeUiState();
            boolean open = (state & 1) != 0;
            controls.setState(open,(state & 2) != 0);
            String caption=Say.it(GameActivity.this,open ? "Close" : "Settings");
            if (!caption.contentEquals(settings.getText())) settings.setText(caption);
            handler.postDelayed(this,33);
            // The phone's battery saver, looked at each second: the game leaves out pictures it can do without.
            if (passes++ % 30 == 0) {
                android.os.PowerManager power=getSystemService(android.os.PowerManager.class);
                nativeSaving(power != null && power.isPowerSaveMode());
            }
        }
    };
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (stale) {
            if (isTaskRoot()) startActivity(new android.content.Intent(this, LauncherActivity.class));
            finish();
            return;
        }
        if (mBrokenLibraries || mLayout == null) return;
        touch = getIntent().getBooleanExtra(TOUCH, true);
        // Tap is kept in a file of its own, which only the game writes: in "controls" too, the launcher
        // (another process, holding its own copy of that file) wrote its stale Tap back over the game's
        // when "Use touch controls" was changed. An earlier version's setting is read from there (never
        // written) until Tap is next changed.
        android.content.SharedPreferences own = getSharedPreferences(GAME_CONTROLS, MODE_PRIVATE);
        boolean tapA = own.contains("tapA") ? own.getBoolean("tapA", true)
            : getSharedPreferences("controls", MODE_PRIVATE).getBoolean("tapA", true);
        nativeConfigure(touch, tapA);
        controls = new TouchControls(this, touch, tapA,
            getIntent().getIntExtra(TOUCH_SIZE, 100), getIntent().getIntExtra(TOUCH_OPACITY, 100));
        controls.setPlaces(getIntent().getStringExtra(ArrangeActivity.PLACES));
        if (mSurface!=null) mSurface.getHolder().addCallback(new SurfaceHolder.Callback() {
            // A new one after each time away, and SDL's window is on it already (its callback was there first). SDL's own events
            // don't say it for sure: a pause and its end between two of the game's looks cancel each other out.
            @Override public void surfaceCreated(SurfaceHolder holder) {
                askPictureRate();
                try { nativeSurface(); }
                catch (UnsatisfiedLinkError e) { android.util.Log.w("qilin","The game isn't told of a new surface: it was built by an older app"); }
            }
            @Override public void surfaceChanged(SurfaceHolder holder,int format,int width,int height) {}
            @Override public void surfaceDestroyed(SurfaceHolder holder) {}
        });
        mLayout.addView(controls, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        float density=getResources().getDisplayMetrics().density;
        settings=new Button(this); settings.setText(Say.it(this, "Settings")); settings.setAllCaps(false); settings.setTextSize(12);
        settings.setFocusable(false); settings.setTextColor(Color.WHITE);
        settings.setBackgroundTintList(ColorStateList.valueOf(Color.argb(185,24,28,35)));
        RelativeLayout.LayoutParams position=new RelativeLayout.LayoutParams(Math.round(96*density),Math.round(48*density));
        position.addRule(RelativeLayout.ALIGN_PARENT_TOP); position.addRule(RelativeLayout.ALIGN_PARENT_RIGHT);
        position.topMargin=Math.round(8*density); position.rightMargin=Math.round(12*density);
        mLayout.addView(settings,position);
        settings.setOnClickListener(view -> openSettings());
        settings.setOnApplyWindowInsetsListener((view,insets) -> {
            Insets safe=insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            RelativeLayout.LayoutParams p=(RelativeLayout.LayoutParams)view.getLayoutParams();
            p.topMargin=safe.top+Math.round(8*density); p.rightMargin=safe.right+Math.round(12*density);
            view.setLayoutParams(p); return insets;
        });
    }
    // The overlay's Tap: whether a touch on the picture presses A, kept for the next start.
    void tapChanged(boolean tapA) {
        getSharedPreferences(GAME_CONTROLS, MODE_PRIVATE).edit().putBoolean("tapA", tapA).apply();
        nativeConfigure(touch, tapA);
    }
    @Override protected void onResume() {
        super.onResume();
        if (controls != null) {
            resumed = true;
            nativeResumed(true);
            handler.post(refresh);
            getSystemService(DisplayManager.class).registerDisplayListener(screens, handler);
        }
    }
    @Override protected void onPause() {
        resumed = false;
        handler.removeCallbacks(refresh);
        getSystemService(DisplayManager.class).unregisterDisplayListener(screens);
        if (controls != null) { controls.release(); nativeResumed(false); }
        super.onPause();
    }
    // The game's screen closing ends its process (the manifest's ":game", for both kinds of APK): the
    // next Play starts the game afresh in a new one, as SDL can't start twice in one process (its onCreate
    // would System.exit instead). The game is told to end and given EXIT_WAIT_MS to do so (its main
    // returned, its last saves written) before SDL's onDestroy, which waits 1 s only and then frees what
    // a still-running SDL thread would use; then the process ends.
    @Override protected void onDestroy() {
        boolean ending = isFinishing();
        Thread main = mSDLThread;
        if (ending && !mBrokenLibraries && main != null && main.isAlive()) {
            nativeSendQuit();
            try {
                main.join(EXIT_WAIT_MS);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
            if (!main.isAlive()) mSDLThread = null;  // (SDL's onDestroy then doesn't tell it again)
        }
        super.onDestroy();
        if (ending) android.os.Process.killProcess(android.os.Process.myPid());
    }
    // Back (the edge swipe, easy to make by accident with a thumb on the controls) opens or closes the
    // settings menu, which pauses the game and has Quit the game, instead of closing the game at once,
    // unsaved progress and all. SDL's surface holds the focus and takes Back as a key of its own (so
    // onBackPressed never came): it is taken here first. A controller's Back stays the game's button,
    // and a mouse's (a right click on some devices) SDL's. With the game not started (SDL failed), Back
    // closes as before.
    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getAction() == KeyEvent.ACTION_DOWN) playedHere();
        if (controls != null && event.getAction() == KeyEvent.ACTION_DOWN && fromController(event.getSource())) controls.controllerUsed();
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && controls != null && !isFinishing() && navigationBack(event)) {
            if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) openSettings();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }
    // A controller's left stick or cross pad pushed well over (a resting stick's drift, a few hundredths,
    // isn't play): the touch controls step aside until the next touch (TouchControls.controllerUsed).
    // (Not its triggers or right stick: on some controllers those rest at an end, not in the middle.)
    private static final int[] CONTROLLER_AXES = { MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y };
    @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (controls != null && event.getActionMasked() == MotionEvent.ACTION_MOVE && fromController(event.getSource()))
            for (int axis : CONTROLLER_AXES)
                if (Math.abs(event.getAxisValue(axis)) > 0.5f) { playedHere(); controls.controllerUsed(); break; }
        return super.dispatchGenericMotionEvent(event);
    }
    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) playedHere();
        return super.dispatchTouchEvent(event);
    }
    private final PhoneRules.Focus focus = new PhoneRules.Focus();
    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        focus.system(hasFocus);
    }
    // (The game's log says that it goes on.)
    private void playedHere() {
        if (controls != null && resumed && focus.input()) nativeFocusChanged(true);
    }
    // A gamepad or a joystick (not a keyboard: a phone's own volume keys are one).
    private static boolean fromController(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
            || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }
    private static boolean navigationBack(KeyEvent event) {
        int source = event.getSource();
        return !org.libsdl.app.SDLControllerManager.isDeviceSDLJoystick(event.getDeviceId())
            && (source & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD
            && (source & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK
            && (source & InputDevice.SOURCE_MOUSE) != InputDevice.SOURCE_MOUSE;
    }
    @Override public void onBackPressed() {
        if (controls == null || isFinishing()) { super.onBackPressed(); return; }
        openSettings();
    }
    private void openSettings() {
        controls.release();
        nativeSettings();
    }
    @Override protected String[] getLibraries() { return new String[] { "main" }; }
    // Opened again from the recent apps after the game was removed, or after an update that needs a new build: there is
    // nothing to start, and the app's own screen says what to do.
    private boolean stale;

    @Override public void loadLibraries() {
        stale = !DeviceBuild.ready(this);
        if (stale) throw new UnsatisfiedLinkError("The game has to be built first.");  // (SDL starts nothing then)
        if (DeviceBuild.installed(this)) System.load(getMainSharedObject());
        else super.loadLibraries();
    }
    @Override protected String getMainSharedObject() {
        return DeviceBuild.installed(this) ? DeviceBuild.library(this).getAbsolutePath() : super.getMainSharedObject();
    }
    @Override protected String[] getArguments() {
        return new String[] { LauncherActivity.gameFolder(this).getAbsolutePath() };
    }
}
