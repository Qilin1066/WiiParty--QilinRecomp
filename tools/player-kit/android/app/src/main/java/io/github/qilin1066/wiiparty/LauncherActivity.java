package io.github.qilin1066.wiiparty;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Set;

// The app's first screen: the game's extracted disc copied in from the
// phone's storage (the folder the player extracted with Dolphin on their PC),
// Play, the touch controls' switch, help, and the last run's log.
public final class LauncherActivity extends Activity {
    private static final int IMPORT = 1, EXPORT_LOG = 2, IMPORT_IMAGE = 3, EXPORT_SAVES = 4, IMPORT_SAVES = 5, NOTIFY = 6;
    private static final long DISC_BYTES = 4699979776L;  // a single-layer Wii disc
    private static final String NOT_A_DISC = "This folder isn't a whole extracted disc: it needs sys/main.dol, sys/boot.bin, "
        + "sys/fst.bin and files (or the DATA folder holding them). Extract the entire disc with Dolphin.";
    private Button play, choose, log, image, saves, restore, remove, stop;
    private boolean resumed;
    private TextView status;
    // A copy, build or self-test runs on its own thread and can outlast this screen (Android
    // re-creates it, or the player leaves and comes back): its state is the process's, and its
    // progress and result go to whichever screen is shown then (main thread only).
    private static boolean busy;
    private static String busyStatus = "";
    private static String[] pendingMessage;  // {title, text}: a result that came while no screen was shown
    private static LauncherActivity current;
    // The copy or build going on, for Stop; whether it was asked to; and whether the player sees this
    // screen (else a notification says how the work ended).
    private static Thread work;
    private static boolean building, stopping, shown;
    private static Context context;  // the application's (never this screen's), once work has begun
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static void progress(String text) {
        main.post(() -> {
            busyStatus = text;
            WorkService.progress(text);
            if (current != null && busy) current.status.setText(Say.it(current, text));
        });
    }
    // The work is over: the screen shown now says what's there, and the result's message if any.
    private static void finished(String title, String text) {
        main.post(() -> {
            boolean worked = work != null, stopped = worked && stopping && title != null;
            String done = building ? "Ready to play" : "Finished";
            busy = false;
            busyStatus = "";
            work = null;
            WorkService.stop();
            if (worked && context != null) WorkNote.end(context.getFilesDir());
            if (stopped)  // (by the player: what it failed with says nothing)
                show(building ? "Build stopped" : "Copy stopped", building ? "What is already compiled is kept: tap Build game to go on from there."
                    : "Nothing has changed. Choose the game again when you like.");
            else {
                // Done, or stopped by an error, while the player was in another app: said there too.
                if (worked && !shown && context != null)
                    WorkService.done(context, title != null ? title : context.getString(R.string.app_name), title != null ? text : done);
                show(title, text);
            }
        });
    }
    private static void show(String title, String text) {
        if (current == null) {
            if (title != null) pendingMessage = new String[] {title, text};
            return;
        }
        current.update();
        if (title != null) current.message(title, text);
    }
    private void start(String text) {
        busy = true;
        busyStatus = text;
        update();
    }
    // A copy or build (minutes): with a foreground service (WorkService, its notification), which keeps
    // the app's process going when the player switches app or the screen goes off. finished() ends it.
    private void startWork(String text, boolean builds, Runnable job, String thread) {
        context = getApplicationContext();
        building = builds;
        stopping = false;
        work = new Thread(job, thread);
        start(text);
        if (checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, NOTIFY);
        WorkService.start(this, text);
        WorkNote.begin(getFilesDir(), builds ? WorkNote.BUILD : WorkNote.COPY);
        work.start();
    }
    // Android's own screens for choosing a file: a few devices have none, and the app was ended for asking.
    private void pick(Intent intent, int request) {
        try {
            startActivityForResult(intent, request);
        } catch (ActivityNotFoundException e) {
            message("No file picker", "This device has no app to choose files with. Install a file manager that can, then try again.");
        }
    }
    // The copied disc: <the app's external files>/disc, holding sys and files
    // (or the DATA folder Dolphin's "Extract Entire Disc" makes, inside it).
    static File discRoot(Context c) {
        return DeviceBuild.importedImage(c, importDestination(c));
    }
    private static File importDestination(Context c) {
        File dir = c.getExternalFilesDir(null);
        return new File(dir != null ? dir : c.getFilesDir(), "disc");
    }
    static File gameFolder(Context c) {
        File data = new File(discRoot(c), "DATA");
        return complete(data) ? data : discRoot(c);
    }
    private static boolean complete(File folder) {
        return new File(folder, "sys/main.dol").isFile() && new File(folder, "sys/boot.bin").isFile()
            && new File(folder, "sys/fst.bin").isFile() && new File(folder, "files").isDirectory();
    }
    private boolean hasVulkan13() {
        for (FeatureInfo f : getPackageManager().getSystemAvailableFeatures())
            if (PackageManager.FEATURE_VULKAN_HARDWARE_VERSION.equals(f.name) && f.version >= 0x00403000) return true;
        return false;
    }
    private String title() { return getString(R.string.app_name); }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        current = this;
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        int pad = Math.round(20 * getResources().getDisplayMetrics().density);
        view.setPadding(pad, pad, pad, pad);
        TextView name = new TextView(this);
        name.setText(Say.it(this, title())); name.setTextSize(28);
        name.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(name);
        TextView notice = new TextView(this);
        notice.setText(Say.it(this, "Experimental Android build\nAndroid 13+ · ARM64 · Vulkan 1.3"));
        notice.setTextSize(14); notice.setPadding(0, 8, 0, pad); view.addView(notice);
        status = new TextView(this); status.setTextSize(18);
        status.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(status);
        TextView instruction = new TextView(this);
        instruction.setText(Say.it(this, (DeviceBuild.installed(this)
            ? "Choose your own extracted disc folder. The app will copy it and build the game on this device."
            : "Choose the folder of your extracted disc: the same one you built this app from on your PC, "
              + "the folder holding sys and files. It is copied onto this phone, so allow space for a full copy.")
            // Android's folder picker refuses Download itself (and the storage's top): only a folder in it.
            + " Keep it in a folder of its own: Android doesn't let an app choose Download itself."));
        instruction.setPadding(0, 8, 0, 12); view.addView(instruction);
        choose = new Button(this); choose.setAllCaps(false); view.addView(choose);
        choose.setOnClickListener(v -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), IMPORT));
        // A disc image read on the phone itself (an .rvz or .wia, which keep the game's partition as it is: the
        // recompiler unpacks it), with no PC. Only where the app builds the game itself.
        if (DeviceBuild.installed(this)) {
            image = new Button(this); image.setAllCaps(false); image.setText(Say.it(this, "Choose a disc image (.rvz or .wia)"));
            view.addView(image);
            image.setOnClickListener(v -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*")
                .addCategory(Intent.CATEGORY_OPENABLE), IMPORT_IMAGE));
        }
        // A copy or a build takes minutes: it can be stopped.
        stop = new Button(this); stop.setText(Say.it(this, "Stop")); stop.setAllCaps(false); view.addView(stop);
        stop.setOnClickListener(v -> {
            if (work == null || stopping) return;
            stopping = true;
            work.interrupt();  // (its compilers are ended; what is compiled is kept)
            stop.setEnabled(false);
            progress("Stopping…");
        });
        play = new Button(this); play.setText(Say.it(this, "Play")); play.setAllCaps(false); view.addView(play);
        play.setOnClickListener(v -> {
            if (busy) return;
            if (DeviceBuild.ready(this)) startGame();
            else buildGame();
        });
        android.content.SharedPreferences preferences = getSharedPreferences("controls", MODE_PRIVATE);
        CheckBox touch = new CheckBox(this); touch.setText(Say.it(this, "Use touch controls"));
        touch.setChecked(preferences.getBoolean("touch", true)); view.addView(touch);
        touch.setOnCheckedChangeListener((button, checked) -> preferences.edit().putBoolean("touch", checked).apply());
        percent(view, preferences, "touchSize", "Size of the touch controls", 50, 150);
        percent(view, preferences, "touchOpacity", "Strength of the touch controls", 20, 100);
        Button arrange = new Button(this);
        arrange.setText(R.string.arrange_touch_controls);
        arrange.setAllCaps(false);
        arrange.setOnClickListener(v -> startActivity(new Intent(this, ArrangeActivity.class)));
        view.addView(arrange);
        Button help = new Button(this); help.setText(Say.it(this, "Controls & setup help")); help.setAllCaps(false); view.addView(help);
        help.setOnClickListener(v -> message("Playing " + title(),
            "Game folder: extract your own disc (USA, SUPE01) with Dolphin on your PC (right-click the game, Properties, "
            + "Filesystem, right-click the disc, Extract Entire Disc), copy that folder to this phone and choose it here.\n\n"
            + "Touch controls: a touch on the picture points the Wii Remote there and presses A (Tap: aim points only, for "
            + "aiming while you press B or another button). A, B, 1, 2, −, Home and + are the remote's buttons. The stick is "
            + "the Nunchuk's when the game has one plugged in (with C, Z and its thrust), and the remote's cross pad otherwise.\n\n"
            + "Motion: drag on Swing the way to swing and let go to strike, as the desktop's swing keys do. Hold Tilt to "
            + "twist (left, right) or tilt (up, down). Thrust, Flick, Shake, Sideways (held like a NES pad) and "
            + "Recentre are the desktop's motion keys.\n\n"
            + "Tap Settings in-game for the touch-operated settings menu. Switch off touch controls to play with a controller; "
            + "Settings stays available either way.\n\n"
            + "Back opens and closes the settings menu (Quit the game is there). The game's reset, and restoring a save, "
            + "close the game and bring you back here: tap Play to start it again."));
        log = new Button(this); log.setText(Say.it(this, "Save troubleshooting log")); log.setAllCaps(false); view.addView(log);
        log.setOnClickListener(v -> {
            if (!logFile(this).isFile()) { message("No log yet", "Build or start the game first."); return; }
            pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("text/plain")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE, logFile(this).getName()), EXPORT_LOG);
        });
        // The game's saves, Miis and settings as one zip kept where the player chooses: uninstalling the app or
        // changing phones deleted them all.
        saves = new Button(this); saves.setText(Say.it(this, "Export saves")); saves.setAllCaps(false); view.addView(saves);
        saves.setOnClickListener(v -> {
            if (!dataFolder(this).isDirectory()) { message("No saves yet", "Play the game first."); return; }
            pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("application/zip")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE, getString(R.string.qilin_game) + "-saves.zip"), EXPORT_SAVES);
        });
        restore = new Button(this); restore.setText(Say.it(this, "Import saves")); restore.setAllCaps(false); view.addView(restore);
        restore.setOnClickListener(v -> {
            AlertDialog.Builder ask = new AlertDialog.Builder(this).setTitle(Say.it(this, "Import saves"))
                .setMessage(Say.it(this, "Replace this phone's saves with those in a saves zip exported by this app? Saves the zip doesn't hold are kept. "
                    + "What is replaced is kept until the next import, and can be put back here. A game still open is closed."))
                .setPositiveButton(Say.it(this, "Choose the zip"), (d, w) -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                    .setType("application/zip").addCategory(Intent.CATEGORY_OPENABLE), IMPORT_SAVES))
                .setNegativeButton(Say.it(this, "Cancel"), null);
            if (SaveArchive.canUndo(getFilesDir().toPath())) ask.setNeutralButton(Say.it(this, "Undo the last import"), (d, w) -> undoImport());
            ask.show();
        });
        remove = new Button(this); remove.setText(Say.it(this, "Remove the game from this device…")); remove.setAllCaps(false); view.addView(remove);
        remove.setOnClickListener(v -> new AlertDialog.Builder(this).setTitle(Say.it(this, "Remove the game?"))
            .setMessage(Say.it(this, "The disc's copy and the build are taken off this device. A game still open is closed. The saves are kept: "
                + "choose the disc again to play on where you were."))
            .setPositiveButton(Say.it(this, "Remove"), (d, w) -> removeGame())
            .setNegativeButton(Say.it(this, "Cancel"), null).show());
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(view); setContentView(scroll);
        // Android 15 draws apps under the status bar, the navigation bar and a camera's cut-out.
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            android.graphics.Insets bars = insets.getInsets(
                android.view.WindowInsets.Type.systemBars() | android.view.WindowInsets.Type.displayCutout());
            v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return android.view.WindowInsets.CONSUMED;
        });
        if (android.os.Build.VERSION.SDK_INT >= 35) {  // the bars' own icons, white on this light screen
            int dark = android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                | android.view.WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
            getWindow().getInsetsController().setSystemBarsAppearance(dark, dark);
        }
        // A copy or a build that the app was ended in the middle of.
        if (!busy && pendingMessage == null) pendingMessage = WorkNote.left(getFilesDir());
        update();
        // CI's check of the toolchain in an emulator (a debug APK only): see DeviceBuild.selfTest.
        // Once per launch: not again when the activity is recreated (a rotation, say).
        boolean selfTest = BuildConfig.DEBUG && state == null && getIntent().getBooleanExtra("qilin.selftest", false);
        if (state == null && !busy) {
            // A copy the app was closed during left gigabytes behind: cleared once per launch, off the
            // UI thread (Android ends an app whose screen doesn't answer for five seconds), first.
            start("Getting ready…");
            Context app = getApplicationContext();
            new Thread(() -> {
                DeviceBuild.clearInterruptedImports(app, importDestination(app), "disc.importing");
                if (imageCopy(app).delete()) android.util.Log.i("QilinImport", "Removed an interrupted image copy");
                main.post(() -> {
                    busy = false;
                    busyStatus = "";
                    if (current == null) return;
                    current.update();
                    if (selfTest) current.selfTest();
                });
            }, "clear-imports").start();
        } else if (selfTest) selfTest();
    }
    private void selfTest() {
        if (busy) return;
        start("Self-test…");
        Context app = getApplicationContext();
        new Thread(() -> {
            String result;
            try {
                DeviceBuild.selfTest(app, LauncherActivity::progress);
                result = "SELFTEST OK\n";
            } catch (Exception e) {
                result = "SELFTEST FAILED: " + e + "\n";
            }
            try {
                java.nio.file.Files.write(DeviceBuild.log(app).toPath(), result.getBytes(java.nio.charset.StandardCharsets.UTF_8),
                    java.nio.file.StandardOpenOption.CREATE, java.nio.file.StandardOpenOption.APPEND);
            } catch (IOException ignored) {}
            String shown = result.trim();
            main.post(() -> {
                busy = false;
                busyStatus = "";
                if (current != null) { current.update(); current.status.setText(Say.it(this, shown)); }
            });
        }, "self-test").start();
    }
    // A percent of the player's own, kept as it is moved.
    private void percent(LinearLayout view, android.content.SharedPreferences preferences, String key, String name, int least, int most) {
        TextView words = new TextView(this); view.addView(words);
        android.widget.SeekBar bar = new android.widget.SeekBar(this); bar.setContentDescription(Say.it(this, name)); view.addView(bar);
        int now = Math.max(least, Math.min(most, preferences.getInt(key, 100)));
        words.setText(Say.it(this, name + ": " + now + "%"));
        bar.setMax((most - least) / 5); bar.setProgress((now - least) / 5);
        bar.setOnSeekBarChangeListener(new android.widget.SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(android.widget.SeekBar b, int step, boolean byPlayer) {
                words.setText(Say.it(LauncherActivity.this, name + ": " + (least + step * 5) + "%"));
                if (byPlayer) preferences.edit().putInt(key, least + step * 5).apply();
            }
            @Override public void onStartTrackingTouch(android.widget.SeekBar b) {}
            @Override public void onStopTrackingTouch(android.widget.SeekBar b) {}
        });
    }
    // The game's data (its flash, the Miis, the save history and the settings), as touch and the desktop keep it.
    private static File dataFolder(Context c) { return new File(c.getFilesDir(), "qilin"); }
    // A chosen disc image's copy while it is unpacked.
    private static File imageCopy(Context c) { return new File(importDestination(c).getParentFile(), "disc-image.rvz"); }
    private static File logFile(Context c) {
        String game = c.getString(R.string.qilin_game);
        File gameLog = new File(c.getFilesDir(), "qilin/" + game + "/" + game + ".log");
        return !DeviceBuild.installed(c) || gameLog.isFile() && DeviceBuild.ready(c)
            ? gameLog : DeviceBuild.log(c);
    }
    // The game was built here and its disc's copy is on the shared storage, which Android doesn't give now. The app
    // asked for the disc again, as if it had never been there.
    private boolean storageAway() {
        return getExternalFilesDir(null) == null && DeviceBuild.library(this).isFile();
    }
    static final String STORAGE_AWAY = "The device's storage isn't available right now, and the game is on it. If this stays so, restart the device.";
    private void update() {
        // The screen stays on while a copy or build runs (minutes): the screen going off sends the
        // app to the background, where Android may stop it part way.
        if (busy) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        choose.setEnabled(!busy); log.setEnabled(!busy); saves.setEnabled(!busy); restore.setEnabled(!busy); remove.setEnabled(!busy);
        if (image != null) image.setEnabled(!busy);
        stop.setVisibility(busy && work != null ? android.view.View.VISIBLE : android.view.View.GONE);
        stop.setText(Say.it(this, building ? "Stop build" : "Cancel copy"));
        stop.setEnabled(!stopping);
        if (busy) { play.setEnabled(false); status.setText(Say.it(this, busyStatus)); return; }
        boolean supported = hasVulkan13(), imported = complete(gameFolder(this));
        remove.setVisibility(imported ? android.view.View.VISIBLE : android.view.View.GONE);
        boolean ready = imported && DeviceBuild.ready(this), away = !imported && storageAway();
        if (away) { choose.setEnabled(false); if (image != null) image.setEnabled(false); }
        status.setText(Say.it(this, !supported ? "This device needs a Vulkan 1.3 driver to play."
            : ready ? "Ready to play" : imported ? "Ready to build your game" : away ? STORAGE_AWAY : "Choose your game's folder to get started"));
        choose.setText(Say.it(this, imported ? "Change game folder" : "Choose game folder"));
        play.setText(Say.it(this, DeviceBuild.installed(this) && !ready ? "Build game" : "Play"));
        play.setEnabled(supported && imported);
    }
    private void removeGame() {
        if (busy) return;
        start("Removing the game…");
        Context app = getApplicationContext();
        new Thread(() -> {
            try {
                if (!DeviceBuild.endGameProcess(app)) throw new IOException("The game is still closing. Try again in a moment.");
                DeviceBuild.removeGame(app, importDestination(app));
                finished(null, null);
            } catch (Exception e) {
                finished("Could not remove the game", Messages.errorText(e));
            }
        }, "game-remove").start();
    }
    private void buildGame() {
        if (busy) return;
        Context app = getApplicationContext();
        startWork("Starting the build…", true, () -> {
            try {
                DeviceBuild.build(app, LauncherActivity::progress);
                finished(null, null);
            } catch (Exception e) {
                finished("Could not build the game", Messages.errorText(e));
            }
        }, "device-build");
    }
    // The game in a new :game process: the last run's, should it still be ending, ends first
    // (DeviceBuild.endGameProcess), as SDL can't start twice in one process.
    private void startGame() {
        if (busy) return;
        start("Starting the game…");
        Context app = getApplicationContext();
        new Thread(() -> {
            boolean ended;
            try {
                ended = DeviceBuild.endGameProcess(app);
            } catch (InterruptedException e) {
                ended = false;
            }
            boolean go = ended;
            main.post(() -> {
                busy = false;
                busyStatus = "";
                if (current == null) {
                    if (!go) pendingMessage = new String[] {"Could not start the game", "The last game is still closing. Try again in a moment."};
                    return;
                }
                current.update();
                if (!go) { current.message("Could not start the game", "The last game is still closing. Try again in a moment."); return; }
                // Once: a second tap before the game's screen came up started a second game screen,
                // which SDL refuses by ending its process, the first game with it. (onResume enables it again.)
                current.play.setEnabled(false);
                // The touch switch goes with the game: the game's process never reads this one's settings.
                current.startActivity(new Intent(current, GameActivity.class).putExtra(GameActivity.TOUCH,
                    current.getSharedPreferences("controls", MODE_PRIVATE).getBoolean("touch", true))
                    .putExtra(ArrangeActivity.PLACES, current.getSharedPreferences("controls", MODE_PRIVATE).getString("touch-places", null))
                    .putExtra(GameActivity.TOUCH_SIZE, current.getSharedPreferences("controls", MODE_PRIVATE).getInt("touchSize", 100))
                    .putExtra(GameActivity.TOUCH_OPACITY, current.getSharedPreferences("controls", MODE_PRIVATE).getInt("touchOpacity", 100)));
            });
        }, "game-start").start();
    }
    // Back from the game (or from elsewhere): Play again, what's there now, and a result that
    // came while no screen was shown.
    @Override protected void onResume() {
        super.onResume();
        current = this;
        resumed = true;
        main.postDelayed(this::tellGameExit, 1000);  // (Android notes a process's end a moment after it)
        update();
        if (pendingMessage != null) {
            String[] shown = pendingMessage;
            pendingMessage = null;
            message(shown[0], shown[1]);
        }
    }
    @Override protected void onPause() {
        resumed = false;
        super.onPause();
    }
    @Override protected void onStart() {
        super.onStart();
        shown = true;
        WorkService.seen(this);
    }
    @Override protected void onStop() {
        if (current == this) shown = false;
        super.onStop();
    }
    // A game that has just stopped by itself, said once.
    private void tellGameExit() {
        if (!resumed) return;
        java.util.List<ApplicationExitInfo> runs = GameExit.last(this);
        if (runs.isEmpty()) return;
        ApplicationExitInfo run = runs.get(0);
        android.content.SharedPreferences told = getSharedPreferences("launcher", MODE_PRIVATE);
        if (run.getTimestamp() <= told.getLong("exit", 0)) return;
        told.edit().putLong("exit", run.getTimestamp()).apply();
        String text = GameExit.text(run.getReason(), run.getStatus(), run.getImportance());
        if (!text.isEmpty() && System.currentTimeMillis() - run.getTimestamp() < 10 * 60 * 1000) message("The game stopped", text);
    }
    @Override protected void onDestroy() {
        if (current == this) current = null;
        super.onDestroy();
    }
    private void message(String title, String text) {
        // A dialog on a screen Android has closed would crash the app: kept for the next one.
        if (isFinishing() || isDestroyed()) { pendingMessage = new String[] {title, text}; return; }
        new AlertDialog.Builder(this).setTitle(Say.it(this, title)).setMessage(Say.it(this, text)).setPositiveButton("OK", null).show();
    }
    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        if (busy || request < IMPORT || request > IMPORT_SAVES) return;
        Uri uri = data.getData();
        Context app = getApplicationContext();
        Runnable job = () -> {
            try {
                if (request == IMPORT) {
                    importFolder(app, uri);
                } else if (request == IMPORT_IMAGE) {
                    importImage(app, uri);
                } else if (request == EXPORT_SAVES) {
                    // (A game still open is left be: each file is written whole beside the old one and put in its place.)
                    try (OutputStream out = app.getContentResolver().openOutputStream(uri, "wt")) {
                        if (out == null) throw new IOException("Cannot write the saves.");
                        SaveArchive.write(dataFolder(app), out);
                    }
                } else if (request == IMPORT_SAVES) {
                    // (A game still running keeps its save in memory and would write it over the one put back.)
                    if (!DeviceBuild.endGameProcess(app)) throw new IOException("The game is still closing. Try again in a moment.");
                    int restored;
                    try (InputStream in = app.getContentResolver().openInputStream(uri)) {
                        if (in == null) throw new IOException("Cannot read the saves.");
                        restored = SaveArchive.restore(in, dataFolder(app).toPath().getParent());
                    }
                    finished("Saves imported", restored + (restored == 1 ? " file was" : " files were") + " put back. The game uses them when it next starts.");
                    return;
                } else {
                    try (InputStream in = new FileInputStream(logFile(app));
                         OutputStream out = app.getContentResolver().openOutputStream(uri, "wt")) {  // (truncated: "w" left a longer old file's tail on some providers)
                        if (out == null) throw new IOException("Cannot write the log.");
                        byte[] buffer = new byte[65536]; int n;
                        while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                    }
                }
                finished(null, null);
            } catch (Exception e) {
                finished(request == IMPORT ? "Could not use this folder" : request == IMPORT_IMAGE ? "Could not use this disc image"
                    : request == EXPORT_SAVES ? "Could not export the saves" : request == IMPORT_SAVES ? "Could not import the saves"
                    : "Could not save the log", Messages.errorText(e));
            }
        };
        if (request == IMPORT || request == IMPORT_IMAGE) {
            startWork("Copying the game…", false, job, "disc-copy");
        } else {
            start(request == EXPORT_SAVES ? "Exporting saves…" : request == IMPORT_SAVES ? "Importing saves…" : "Saving the log…");
            new Thread(job, "files").start();
        }
    }
    private void undoImport() {
        if (busy) return;
        start("Putting the saves back…");
        Context app = getApplicationContext();
        new Thread(() -> {
            try {
                if (!DeviceBuild.endGameProcess(app)) throw new IOException("The game is still closing. Try again in a moment.");
                SaveArchive.undo(dataFolder(app).toPath().getParent());
                finished("Saves put back", "The saves and settings the last import replaced are back.");
            } catch (Exception e) {
                finished("Could not put the saves back", Messages.errorText(e));
            }
        }, "files").start();
    }
    // The chosen image copied onto the phone (the recompiler runs as its own process, which can't read
    // the picker's document), checked to be this game in seconds, and unpacked by the recompiler (qilin
    // extract); the copy is removed after. An encrypted image is said so (Messages.unpackFailure).
    private static void importImage(Context app, Uri uri) throws IOException, InterruptedException {
        ContentResolver resolver = app.getContentResolver();
        long told = -1;
        try (android.database.Cursor c = resolver.query(uri, new String[] {android.provider.OpenableColumns.SIZE}, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) told = c.getLong(0);
        }
        long size = told;
        File copy = imageCopy(app), folder = copy.getParentFile();
        DeviceBuild.importImage(app, importDestination(app), "disc.importing", temporary -> {
            try {
                // (The unpacked disc is never larger than a single-layer disc, which this game's is.)
                if (size > 0) DeviceBuild.makeRoomForCopy(app, folder, size + DISC_BYTES, Messages::imageShortfall);
                long copied = 0;
                try (InputStream in = DiscStart.checked(resolver.openInputStream(uri), "Wii Party", "SUP");
                     OutputStream out = new java.io.FileOutputStream(copy)) {
                    if (in == null) throw new IOException("Cannot open the disc image.");
                    byte[] buffer = new byte[1 << 20];
                    for (int n; (n = in.read(buffer)) != -1;) {
                        if (Thread.currentThread().isInterrupted()) throw new java.io.InterruptedIOException("Stopped.");
                        out.write(buffer, 0, n);
                        long before = copied >> 26;
                        copied += n;
                        if (copied >> 26 != before) progress(Messages.copyProgress(copied, size));
                    }
                }
                if (size > 0 && copied != size) throw new IOException("The disc image was cut short while copying: choose it again.");
                progress("Checking which game it is…");
                DeviceBuild.checkDisc(app, copy);
                progress("Unpacking the disc image…");
                // The unpacker's own words kept apart from the log, so that the player is told why it stopped.
                File said = new File(folder, "disc-unpack.txt");
                int code;
                String output = "";
                try {
                    code = DeviceBuild.start(app, folder.toPath(), "Disc unpack", java.util.List.of(
                        DeviceBuild.tool(app, "qilin_lift").getPath(), "extract", copy.getPath(), "--out", temporary.getPath()), said);
                    if (said.isFile()) output = new String(java.nio.file.Files.readAllBytes(said.toPath()), java.nio.charset.StandardCharsets.UTF_8);
                    DeviceBuild.appendLog(app, "\nDisc unpack\n" + output + "\n");
                } finally {
                    if (said.exists() && !said.delete()) android.util.Log.w("QilinImport", "Cannot remove the unpacker's message");
                }
                if (code != 0) throw new IOException(Messages.unpackFailure(code, output));
                File inside = new File(temporary, "DATA");
                if (!complete(temporary) && !complete(inside)) throw new IOException("The disc image holds no whole disc. Choose another copy of it.");
                progress("Checking your game…");
                DeviceBuild.checkDisc(app, complete(inside) ? inside : temporary);
            } finally {
                if (copy.exists() && !copy.delete()) android.util.Log.w("QilinImport", "Cannot remove the copied disc image");
            }
        });
    }
    // The chosen folder copied in: the disc's sys folder first, and which game it is (seconds), then,
    // with room for them checked, its files (the gigabytes). A wrong disc or a full phone is said before
    // the long copy, not after it, nor as "no space" part way.
    private static void importFolder(Context app, Uri uri) throws IOException, InterruptedException {
        ContentResolver resolver = app.getContentResolver();
        String top = DocumentsContract.getTreeDocumentId(uri);
        // The disc's folder, as gameFolder takes it: the DATA folder Dolphin makes when it holds the
        // disc, else the chosen folder itself.
        DocumentTree.Entry data = DocumentTree.folder(resolver, uri, top, "DATA");
        String disc = data != null && DocumentTree.folder(resolver, uri, data.id, "sys") != null
            && DocumentTree.folder(resolver, uri, data.id, "files") != null ? data.id : top;
        DocumentTree.Entry files = DocumentTree.folder(resolver, uri, disc, "files");
        if (files == null || DocumentTree.folder(resolver, uri, disc, "sys") == null) throw new IOException(NOT_A_DISC);
        boolean inData = !disc.equals(top);
        DeviceBuild.importImage(app, importDestination(app), "disc.importing", temporary -> {
            long copied = DocumentTree.copy(resolver, uri, top, temporary, 0, true, 64L << 20,
                total -> progress("Copying the game… " + (total >> 20) + " MB"), Set.of(files.id));
            File discFolder = inData ? new File(temporary, "DATA") : temporary;
            File filesFolder = new File(discFolder, "files");
            // qilin identify needs the files folder there, not its contents.
            if (!filesFolder.mkdir()) throw new IOException("Cannot prepare the game's copy.");
            if (DeviceBuild.installed(app)) {
                progress("Checking which game it is…");
                DeviceBuild.checkDisc(app, discFolder);
            }
            long size = DocumentTree.size(resolver, uri, files.id);
            DeviceBuild.makeRoomForCopy(app, temporary, size, Messages::spaceShortfall);
            if (!filesFolder.delete()) throw new IOException("Cannot prepare the game's copy.");
            long start = copied;
            DocumentTree.copy(resolver, uri, files.id, filesFolder, copied, true, 64L << 20,
                total -> progress(Messages.copyProgress(total - start, size)), Set.of());
            File inside = new File(temporary, "DATA");
            if (!complete(temporary) && !complete(inside)) throw new IOException(NOT_A_DISC);
            if (DeviceBuild.installed(app)) {
                progress("Checking your game…");
                DeviceBuild.checkDisc(app, complete(inside) ? inside : temporary);
            }
        });
    }
}
