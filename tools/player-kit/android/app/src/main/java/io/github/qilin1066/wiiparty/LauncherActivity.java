package io.github.qilin1066.wiiparty;

import android.app.Activity;
import android.app.AlertDialog;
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
    private static final int IMPORT = 1, EXPORT_LOG = 2;
    private static final String NOT_A_DISC = "This folder isn't a whole extracted disc: it needs sys/main.dol, sys/boot.bin, "
        + "sys/fst.bin and files (or the DATA folder holding them). Extract the entire disc with Dolphin.";
    private Button play, choose, log;
    private TextView status;
    // A copy, build or self-test runs on its own thread and can outlast this screen (Android
    // re-creates it, or the player leaves and comes back): its state is the process's, and its
    // progress and result go to whichever screen is shown then (main thread only).
    private static boolean busy;
    private static String busyStatus = "";
    private static String[] pendingMessage;  // {title, text}: a result that came while no screen was shown
    private static LauncherActivity current;
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static void progress(String text) {
        main.post(() -> {
            busyStatus = text;
            if (current != null && busy) current.status.setText(text);
        });
    }
    // The work is over: the screen shown now says what's there, and the result's message if any.
    private static void finished(String title, String text) {
        main.post(() -> {
            busy = false;
            busyStatus = "";
            if (current == null) {
                if (title != null) pendingMessage = new String[] {title, text};
                return;
            }
            current.update();
            if (title != null) current.message(title, text);
        });
    }
    private void start(String text) {
        busy = true;
        busyStatus = text;
        update();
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
        name.setText(title()); name.setTextSize(28);
        name.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(name);
        TextView notice = new TextView(this);
        notice.setText("Experimental Android build\nAndroid 13+ · ARM64 · Vulkan 1.3");
        notice.setTextSize(14); notice.setPadding(0, 8, 0, pad); view.addView(notice);
        status = new TextView(this); status.setTextSize(18);
        status.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(status);
        TextView instruction = new TextView(this);
        instruction.setText((DeviceBuild.installed(this)
            ? "Choose your own extracted disc folder. The app will copy it and build the game on this device."
            : "Choose the folder of your extracted disc: the same one you built this app from on your PC, "
              + "the folder holding sys and files. It is copied onto this phone, so allow space for a full copy.")
            // Android's folder picker refuses Download itself (and the storage's top): only a folder in it.
            + " Keep it in a folder of its own: Android doesn't let an app choose Download itself.");
        instruction.setPadding(0, 8, 0, 12); view.addView(instruction);
        choose = new Button(this); choose.setAllCaps(false); view.addView(choose);
        choose.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), IMPORT));
        play = new Button(this); play.setText("Play"); play.setAllCaps(false); view.addView(play);
        play.setOnClickListener(v -> {
            if (busy) return;
            if (DeviceBuild.ready(this)) startGame();
            else buildGame();
        });
        android.content.SharedPreferences preferences = getSharedPreferences("controls", MODE_PRIVATE);
        CheckBox touch = new CheckBox(this); touch.setText("Use touch controls");
        touch.setChecked(preferences.getBoolean("touch", true)); view.addView(touch);
        touch.setOnCheckedChangeListener((button, checked) -> preferences.edit().putBoolean("touch", checked).apply());
        Button help = new Button(this); help.setText("Controls & setup help"); help.setAllCaps(false); view.addView(help);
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
            + "close the game and bring you back here: tap Play to start it again. Device testing is still needed."));
        log = new Button(this); log.setText("Save troubleshooting log"); log.setAllCaps(false); view.addView(log);
        log.setOnClickListener(v -> {
            if (!logFile(this).isFile()) { message("No log yet", "Build or start the game first."); return; }
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("text/plain")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE, logFile(this).getName()), EXPORT_LOG);
        });
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(view); setContentView(scroll);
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
                if (current != null) { current.update(); current.status.setText(shown); }
            });
        }, "self-test").start();
    }
    private static File logFile(Context c) {
        String game = c.getString(R.string.qilin_game);
        File gameLog = new File(c.getFilesDir(), "qilin/" + game + "/" + game + ".log");
        return !DeviceBuild.installed(c) || gameLog.isFile() && DeviceBuild.ready(c)
            ? gameLog : DeviceBuild.log(c);
    }
    private void update() {
        // The screen stays on while a copy or build runs (minutes): the screen going off sends the
        // app to the background, where Android may stop it part way.
        if (busy) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        choose.setEnabled(!busy); log.setEnabled(!busy);
        if (busy) { play.setEnabled(false); status.setText(busyStatus); return; }
        boolean supported = hasVulkan13(), imported = complete(gameFolder(this));
        boolean ready = imported && DeviceBuild.ready(this);
        status.setText(!supported ? "This device needs a Vulkan 1.3 driver to play."
            : ready ? "Ready to play" : imported ? "Ready to build your game" : "Choose your game's folder to get started");
        choose.setText(imported ? "Change game folder" : "Choose game folder");
        play.setText(DeviceBuild.installed(this) && !ready ? "Build game" : "Play");
        play.setEnabled(supported && imported);
    }
    private void buildGame() {
        if (busy) return;
        start("Starting the build…");
        Context app = getApplicationContext();
        new Thread(() -> {
            try {
                DeviceBuild.build(app, LauncherActivity::progress);
                finished(null, null);
            } catch (Exception e) {
                finished("Could not build the game", Messages.errorText(e));
            }
        }, "device-build").start();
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
                    current.getSharedPreferences("controls", MODE_PRIVATE).getBoolean("touch", true)));
            });
        }, "game-start").start();
    }
    // Back from the game (or from elsewhere): Play again, what's there now, and a result that
    // came while no screen was shown.
    @Override protected void onResume() {
        super.onResume();
        current = this;
        update();
        if (pendingMessage != null) {
            String[] shown = pendingMessage;
            pendingMessage = null;
            message(shown[0], shown[1]);
        }
    }
    @Override protected void onDestroy() {
        if (current == this) current = null;
        super.onDestroy();
    }
    private void message(String title, String text) {
        // A dialog on a screen Android has closed would crash the app: kept for the next one.
        if (isFinishing() || isDestroyed()) { pendingMessage = new String[] {title, text}; return; }
        new AlertDialog.Builder(this).setTitle(title).setMessage(text).setPositiveButton("OK", null).show();
    }
    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        if (busy || (request != IMPORT && request != EXPORT_LOG)) return;
        Uri uri = data.getData();
        start(request == IMPORT ? "Copying the game…" : "Saving the log…");
        Context app = getApplicationContext();
        new Thread(() -> {
            try {
                if (request == IMPORT) {
                    importFolder(app, uri);
                } else {
                    try (InputStream in = new FileInputStream(logFile(app));
                         OutputStream out = app.getContentResolver().openOutputStream(uri)) {
                        if (out == null) throw new IOException("Cannot write the log.");
                        byte[] buffer = new byte[65536]; int n;
                        while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                    }
                }
                finished(null, null);
            } catch (Exception e) {
                finished(request == IMPORT ? "Could not use this folder" : "Could not save the log", Messages.errorText(e));
            }
        }, "disc-copy").start();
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
            String shortfall = Messages.spaceShortfall(size, temporary.getUsableSpace());
            if (shortfall != null) throw new IOException(shortfall);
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
