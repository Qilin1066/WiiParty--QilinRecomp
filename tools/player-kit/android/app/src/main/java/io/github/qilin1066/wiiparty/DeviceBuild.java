package io.github.qilin1066.wiiparty;

import android.app.ActivityManager;
import android.content.Context;
import android.os.SystemClock;
import android.os.storage.StorageManager;
import android.util.Log;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.IOException;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.FileVisitResult;
import java.nio.file.LinkOption;
import java.nio.file.NoSuchFileException;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.UUID;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.Consumer;
import java.util.stream.Collectors;
import java.util.stream.Stream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

final class DeviceBuild {
    // The CPU the app's libraries were installed for: ARM64 on a phone, x86_64 in CI's emulator
    // (the self-test APK). Everything the build compiles and links is for that CPU.
    private static final boolean X86_64 = System.getProperty("os.arch", "").contains("x86_64");
    private static final String TRIPLE = X86_64 ? "x86_64-linux-android" : "aarch64-linux-android";
    private static final String PLATFORM = TRIPLE + "33";

    private DeviceBuild() {}

    static File tool(Context context, String name) {
        return new File(context.getApplicationInfo().nativeLibraryDir, "lib" + name + ".so");
    }

    static boolean installed(Context context) { return context.getPackageName().endsWith(".device"); }

    // The game runs in a process of its own (GameActivity's, ":game", in both kinds of APK), which ends
    // itself when the game's screen closes. Before the game starts, the last run's process, should it
    // still be ending, is waited for, and ended if it lingers: SDL never starts twice in one process (its
    // onCreate would System.exit, taking the new game screen with it). The wait outlasts the game's own
    // (GameActivity.EXIT_WAIT_MS, then SDL's 1 s), so that a game ending normally is never cut off.
    // False if it would not end.
    static boolean endGameProcess(Context context) throws InterruptedException {
        ActivityManager manager = context.getSystemService(ActivityManager.class);
        String name = context.getPackageName() + ":game";
        long deadline = SystemClock.uptimeMillis() + GameActivity.EXIT_WAIT_MS + 3000;
        boolean ended = false;
        for (;;) {
            int pid = 0;
            List<ActivityManager.RunningAppProcessInfo> processes = manager.getRunningAppProcesses();
            if (processes != null)
                for (ActivityManager.RunningAppProcessInfo process : processes)
                    if (name.equals(process.processName)) pid = process.pid;
            if (pid == 0) return true;
            if (SystemClock.uptimeMillis() >= deadline) {
                if (ended) return false;
                android.os.Process.killProcess(pid);
                ended = true;
                deadline = SystemClock.uptimeMillis() + 3000;
            }
            Thread.sleep(50);
        }
    }

    static File log(Context context) { return new File(context.getFilesDir(), "device-build.log"); }

    private static Path work(Context context) {
        return context.getDir("recompile", Context.MODE_PRIVATE).toPath();
    }

    static File library(Context context) { return work(context).resolve("libmain.so").toFile(); }

    private static String kitId(Context context) {
        File apk = new File(context.getApplicationInfo().sourceDir);
        return apk.getPath() + ":" + apk.length() + ":" + apk.lastModified();
    }

    private static String inputId(Context context) throws IOException {
        String selection = imageSelection(context);
        String apk = kitId(context);
        if (!selection.isEmpty()) apk += ":" + selection;
        File disc = DeviceRecipe.identityFile(context);
        StringBuilder identity = new StringBuilder(apk).append(':').append(disc.length())
            .append(':').append(disc.lastModified());
        File[] modules = new File(DeviceRecipe.input(context), "files/rel").listFiles();
        if (modules != null) {
            java.util.Arrays.sort(modules);
            for (File module : modules) {
                if (module.isFile()) identity.append('\n').append(module.getName()).append(':')
                    .append(module.length()).append(':').append(module.lastModified());
            }
        }
        return identity.toString();
    }

    private static String readText(Path file) throws IOException {
        return new String(Files.readAllBytes(file), StandardCharsets.UTF_8);
    }

    private static void writeText(Path file, String contents) throws IOException {
        Files.write(file, contents.getBytes(StandardCharsets.UTF_8));
    }

    static boolean ready(Context context) {
        if (!installed(context)) return true;
        try {
            return DeviceRecipe.identityFile(context).exists() &&
                   Durable.whole(library(context).toPath(), work(context).resolve("complete"), inputId(context));
        } catch (IOException e) {
            return false;
        }
    }

    private static boolean kitComplete(Path kit) {
        return presentFile(kit.resolve("runtime.a")) && presentFile(kit.resolve("builtins.a")) &&
               presentFile(kit.resolve("sysroot/usr/lib").resolve(TRIPLE).resolve("33/crtbegin_so.o")) &&
               Files.isDirectory(kit.resolve("sysroot/usr/include/c++/v1")) &&
               Files.isDirectory(kit.resolve("clang/include")) && Files.isDirectory(kit.resolve("include"));
    }

    private static boolean presentFile(Path path) {
        File file = path.toFile();
        return file.isFile() && file.length() > 0;
    }

    private static void unpack(Context context, Path kit) throws IOException {
        Path marker = kit.resolve("apk-version");
        String version = kitId(context);
        if (presentFile(marker) && readText(marker).equals(version) && kitComplete(kit)) return;
        // An interrupted extraction or an APK update can leave files the new kit no longer supplies.
        clearTree(kit);
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(
                context.getAssets().open("device-kit.zip")))) {
            for (ZipEntry entry = zip.getNextEntry(); entry != null; entry = zip.getNextEntry()) {
                Path output = kit.resolve(entry.getName()).normalize();
                if (!output.startsWith(kit) || output.equals(marker) || output.equals(kit))
                    throw new IOException("Invalid path in the compiler kit");
                if (entry.isDirectory()) Files.createDirectories(output);
                else {
                    Files.createDirectories(output.getParent());
                    Files.copy(zip, output, StandardCopyOption.REPLACE_EXISTING);
                }
            }
        }
        if (!kitComplete(kit)) throw new IOException("The compiler kit is incomplete. Reinstall the app.");
        writeText(kit.resolve("compiler-id"), compilerId(context, kit));
        writeText(marker, version);
    }

    // What the compiled files depend on besides themselves: the compiler, and every header it may read,
    // by their contents (an app update that brings the same ones keeps the files).
    private static String compilerId(Context context, Path kit) throws IOException {
        List<String> parts = new ArrayList<>(List.of(ObjectCache.digest(tool(context, "qilin_clang").toPath())));
        for (String folder : List.of("include", "clang/include", "sysroot/usr/include")) {
            List<Path> headers;
            try (Stream<Path> found = Files.walk(kit.resolve(folder))) {
                headers = found.filter(Files::isRegularFile).sorted().collect(Collectors.toList());
            }
            for (Path header : headers) {
                parts.add(kit.relativize(header).toString());
                parts.add(ObjectCache.digest(header));
            }
        }
        return ObjectCache.key(parts);
    }

    static synchronized void appendLog(Context context, String text) throws IOException {
        Files.write(log(context).toPath(), text.getBytes(StandardCharsets.UTF_8),
            StandardOpenOption.CREATE, StandardOpenOption.APPEND);
    }

    // One step of a build, its output in the build log; a failure quotes what the tool said (the disc
    // check's own answer: another game, another release), not only its exit code.
    static void run(Context context, Path directory, String stage, List<String> args)
            throws IOException, InterruptedException {
        appendLog(context, "\n" + stage + "\n");
        final long outputStart = log(context).length();
        int code = start(context, directory, stage, args, log(context));
        if (code == 0) return;
        String text = Messages.stageFailure(stage, code, stageOutput(context, outputStart));
        throw code == Durable.KILLED ? new Durable.Killed(text) : new IOException(text);
    }

    // As run, for the long steps beside the compilers: one that Android ends for want of memory is started again (Durable).
    // `into`: the folder it writes its files to, or null.
    static void runAgain(Context context, Path directory, String stage, List<String> args, Path into)
            throws IOException, InterruptedException {
        Durable.again(stage, into, line -> appendLog(context, line), () -> run(context, directory, stage, args));
    }

    // A program's exit code, its output appended to `programLog`: the build log, or one of its own for
    // compilers running at once (copied into the build log whole when they end, so that their lines
    // don't interleave there).
    static int start(Context context, Path directory, String stage, List<String> args, File programLog)
            throws IOException, InterruptedException {
        // The self-test APK runs each program under its tracer (selftest-trace.c): a call the system
        // call filter refuses is named in the log.
        File tracer = tool(context, "qilin_trace");
        if (BuildConfig.DEBUG && tracer.exists()) {
            List<String> traced = new ArrayList<>(args);
            traced.add(0, tracer.getPath());
            args = traced;
        }
        ProcessBuilder process = new ProcessBuilder(args);
        process.directory(directory.toFile());
        process.environment().put("TMPDIR", directory.toString());
        // An app has no home folder; zig's compiler wants one, and its caches, somewhere it can write.
        String home = context.getFilesDir().getPath();
        process.environment().put("HOME", home);
        process.environment().put("ZIG_GLOBAL_CACHE_DIR", home + "/zig-cache");
        process.environment().put("ZIG_LOCAL_CACHE_DIR", home + "/zig-cache");
        process.redirectErrorStream(true);
        process.redirectOutput(ProcessBuilder.Redirect.appendTo(programLog));
        Process child;
        try {
            child = process.start();
        } catch (IOException e) {
            throw new IOException(stage + " could not start: " + e.getMessage(), e);
        }
        try {
            return child.waitFor();
        } catch (InterruptedException e) {
            child.destroyForcibly();
            // Keep the job directory and lock until the native process has actually stopped.
            for (;;) {
                try {
                    child.waitFor();
                    break;
                } catch (InterruptedException repeated) {
                    e.addSuppressed(repeated);
                }
            }
            Thread.currentThread().interrupt();
            throw e;
        }
    }

    // What a failed step wrote to the log from `start` (its last 64 KB at most); "" if unreadable.
    private static String stageOutput(Context context, long start) {
        try (FileChannel channel = FileChannel.open(log(context).toPath(), StandardOpenOption.READ)) {
            long end = channel.size(), from = Math.max(Math.max(0, start), end - 64 * 1024);
            if (from >= end) return "";
            java.nio.ByteBuffer bytes = java.nio.ByteBuffer.allocate((int) (end - from));
            while (bytes.hasRemaining() && channel.read(bytes, from + bytes.position()) > 0) {}
            return new String(bytes.array(), 0, bytes.position(), StandardCharsets.UTF_8);
        } catch (IOException | RuntimeException e) {
            return "";
        }
    }

    private static long folderSize(Path folder) {
        if (!Files.isDirectory(folder)) return 0;
        try (Stream<Path> files = Files.walk(folder)) {
            return files.mapToLong(file -> file.toFile().isFile() ? file.toFile().length() : 0).sum();
        } catch (IOException | RuntimeException e) {
            return 0;
        }
    }

    interface Shortfall {
        String message(long size, long free);  // null when it fits
    }

    // Room for `size` bytes in `folder`, before they are written. Android counts the space its cached
    // data holds (other apps', freed when asked) as taken: the free space alone refused a copy that fits
    // once that cache is cleared. What can be allocated is checked, then the system asked to free it.
    static void makeRoom(Context context, File folder, long size, Shortfall shortfall) throws IOException {
        if (size < 0) return;
        long usable = folder.getUsableSpace(), free = usable;
        StorageManager storage = context.getSystemService(StorageManager.class);
        UUID volume = null;
        if (storage != null) {
            try {
                volume = storage.getUuidForPath(folder);
                free = Math.max(free, storage.getAllocatableBytes(volume));
            } catch (IOException | RuntimeException e) {
                Log.w("QilinBuild", "Cannot ask what storage can be freed", e);
                volume = null;
            }
        }
        String message = shortfall.message(size, free);
        if (message != null) throw new IOException(message);
        long needed = size + Messages.SPARE;
        if (volume == null || usable >= needed) return;
        try {
            storage.allocateBytes(volume, needed);
        } catch (IOException | RuntimeException e) {  // (the copy or build says so itself if it runs out)
            Log.w("QilinBuild", "Cannot free the storage", e);
        }
    }

    // As makeRoom, for a copy of the game. The compiled files kept for the next update make way for it where the
    // phone is short: they only save time.
    static void makeRoomForCopy(Context context, File folder, long size, Shortfall shortfall) throws IOException {
        Path objects = work(context).resolve("objects");
        if (size > 0 && folder.getUsableSpace() < size + Messages.SPARE && Files.exists(objects)) {
            try {
                clearTree(objects);
            } catch (IOException e) {
                Log.w("QilinImport", "Cannot remove the compiled objects", e);
            }
        }
        makeRoom(context, folder, size, shortfall);
    }

    static void checkDisc(Context context, File disc) throws IOException, InterruptedException {
        DeviceRecipe.checkDisc(context, work(context), disc);
    }

    interface LockedOperation {
        void run() throws IOException, InterruptedException;
    }

    private static void withBuildLock(Path root, LockedOperation operation) throws IOException, InterruptedException {
        try (FileChannel channel = FileChannel.open(root.resolve("build.lock"),
                StandardOpenOption.CREATE, StandardOpenOption.WRITE);
             FileLock lock = channel.tryLock()) {
            if (lock == null) throw new IOException("A build or game import is already running.");
            operation.run();
        } catch (OverlappingFileLockException e) {
            throw new IOException("A build or game import is already running.", e);
        }
    }

    private static String imageSelection(Context context) throws IOException {
        try {
            String selection = readText(work(context).resolve("image-selection"));
            if (!selection.matches("[01]:[0-9a-f-]{36}")) throw new IOException("Invalid imported game selection.");
            return selection;
        } catch (NoSuchFileException e) {
            return "";  // An image installed before imports used two destinations.
        }
    }

    private static Path imagePath(File original, String selection) {
        Path primary = original.toPath();
        return selection.startsWith("1:") ? primary.resolveSibling(".qilin-alternate").resolve(primary.getFileName()) : primary;
    }

    static File importedImage(Context context, File original) {
        try {
            return imagePath(original, imageSelection(context)).toFile();
        } catch (IOException e) {
            Log.w("QilinImport", "Cannot read the imported game selection", e);
            return work(context).resolve("unavailable-image").toFile();
        }
    }

    interface ImportCopy {
        void copy(File temporary) throws IOException, InterruptedException;
    }

    static void importImage(Context context, File original, String stagingName, ImportCopy copy)
            throws IOException, InterruptedException {
        Path root = work(context);
        withBuildLock(root, () -> {
            String selection = imageSelection(context);
            Path active = imagePath(original, selection);
            String nextSelection = (selection.startsWith("1:") ? "0:" : "1:") + UUID.randomUUID();
            Path next = imagePath(original, nextSelection);
            Path staged = next.resolveSibling(stagingName);
            Path receipt = root.resolve("image-selection.pending");
            Files.createDirectories(next.getParent());
            clearTree(staged);
            clearTree(next);

            boolean copied = false;
            try {
                copy.copy(staged.toFile());
                if (!Files.isDirectory(staged) && !presentFile(staged))
                    throw new IOException("The game copy is empty or missing.");
                Durable.force(staged);  // (the copy it replaces goes right after)
                Files.move(staged, next, StandardCopyOption.ATOMIC_MOVE);
                copied = true;
                writeText(receipt, nextSelection);
                Durable.force(receipt);
                Files.move(receipt, root.resolve("image-selection"), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } catch (IOException | InterruptedException | RuntimeException error) {
                discardFailedImport(staged, error);
                discardFailedImport(receipt, error);
                if (copied) discardFailedImport(next, error);
                throw error;
            }
            try {
                clearTree(active);
            } catch (IOException e) {
                Log.w("QilinImport", "Cannot remove the previous game copy", e);
            }
        });
    }

    // A copy the app was closed in the middle of (swiped away, the phone restarted): its staging
    // folder, gigabytes, stayed until the next import. Cleared at the app's start, when no import
    // or build holds the lock (one that does is left alone).
    static void clearInterruptedImports(Context context, File original, String stagingName) {
        try {
            withBuildLock(work(context), () -> {
                clearTree(imagePath(original, "0:").resolveSibling(stagingName));
                clearTree(imagePath(original, "1:").resolveSibling(stagingName));
            });
        } catch (IOException | InterruptedException | RuntimeException e) {
            Log.w("QilinImport", "An interrupted import's copy wasn't cleared now", e);
        }
    }

    private static void discardFailedImport(Path file, Exception failure) {
        try {
            clearTree(file);
        } catch (IOException error) {
            failure.addSuppressed(error);
        }
    }

    static void build(Context context, Consumer<String> progress) throws IOException, InterruptedException {
        Path root = work(context);
        withBuildLock(root, () -> {
            if (!ready(context)) buildLocked(context, root, progress);
        });
    }

    private static void clearTree(Path root) throws IOException {
        if (Files.notExists(root, LinkOption.NOFOLLOW_LINKS)) return;
        Files.walkFileTree(root, new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFile(Path file, BasicFileAttributes attributes) throws IOException {
                Files.delete(file);
                return FileVisitResult.CONTINUE;
            }

            @Override public FileVisitResult postVisitDirectory(Path directory, IOException error) throws IOException {
                if (error != null) throw error;
                Files.delete(directory);
                return FileVisitResult.CONTINUE;
            }
        });
    }

    private static final class BuildJob implements AutoCloseable {
        private final Path stage;

        BuildJob(Path stage) throws IOException {
            clearTree(stage);
            this.stage = Files.createDirectory(stage);
        }

        @Override public void close() throws IOException {
            clearTree(stage);
        }
    }

    // At most this many compilers at once: a phone's small cores and its heat gain little past that.
    private static final int MAX_JOBS = 6;
    private static final long MIN_FREE_SPACE = 3L << 30;
    // The compiled files (hundreds of MB) stay for the next update only on a phone with this much free after the build.
    private static final long KEEP_FREE_SPACE = 2L << 30;

    // The memory the compilers may take: what Android says is free, past its low-memory line, where it starts
    // ending apps. Memory short already (the system says so), one at a time.
    private static CompileRoom compileRoom(Context context) {
        ActivityManager manager = context.getSystemService(ActivityManager.class);
        if (manager == null) return new CompileRoom(0);
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        manager.getMemoryInfo(memory);
        return new CompileRoom(memory.lowMemory ? 0 : memory.availMem - memory.threshold);
    }

    // A program that ended by a signal (128 + its number, as Process reports it): the low-memory killer
    // ending a compiler, most likely, with too many running at once.
    private static boolean killed(int code) { return code > 128 && code < 160; }

    private static final class CompileFailure {
        final Path source;
        final int code;
        final String messages;  // what the compiler said
        CompileFailure(Path source, int code, String messages) { this.source = source; this.code = code; this.messages = messages; }
    }

    // One file compiled into the stage folder. Null when done, else what failed.
    private static CompileFailure compileOne(Context context, Path stage, Path generated, List<String> base, Path source, Path object)
            throws IOException, InterruptedException {
        Path programLog = object.resolveSibling(object.getFileName() + ".log");
        List<String> compile = new ArrayList<>(base);
        compile.addAll(List.of("-c", source.toString(), "-o", object.toString()));
        Files.deleteIfExists(object);
        Files.deleteIfExists(programLog);
        int code = start(context, stage, "Native compilation", compile, programLog.toFile());
        String messages = Files.exists(programLog) ? readText(programLog) : "";
        appendLog(context, "\nNative compilation of " + generated.relativize(source) + (code == 0 ? "" : " failed (" + code + ")") +
                           "\n" + messages);
        Files.deleteIfExists(programLog);
        if (code == 0 && presentFile(object)) return null;
        Files.deleteIfExists(object);
        return new CompileFailure(source, code != 0 ? code : -1, messages);
    }

    // Every source compiled, several at once (CompileRoom), the largest first, so that none is left running alone
    // at the end; the objects in the sources' order. Those an earlier build kept are taken as they are: each is
    // known by its source, the generated headers, the flags and the compiler, so a build that was stopped goes on
    // where it was, and an app update compiles only what it changed. A compiler killed for memory with others
    // running has its file compiled again after them, alone; any other failure names its file. (The self-test
    // keeps nothing: cache is null.)
    private static List<String> compileAll(Context context, Path stage, Path kit, Path generated, List<Path> sources,
                                           List<String> base, List<String> flags, ObjectCache cache, Consumer<String> progress)
            throws IOException, InterruptedException {
        String[] objects = new String[sources.size()], keys = new String[sources.size()];
        List<Integer> order = new ArrayList<>();
        List<String> common = new ArrayList<>(flags);
        if (cache != null) {
            common.add(readText(kit.resolve("compiler-id")));
            List<Path> headers;
            try (Stream<Path> entries = Files.walk(generated)) {
                headers = entries.filter(file -> Files.isRegularFile(file) && !file.toString().endsWith(".cpp")).sorted()
                    .collect(Collectors.toList());
            }
            for (Path header : headers) {
                common.add(generated.relativize(header).toString());
                common.add(ObjectCache.digest(header));
            }
        }
        for (int i = 0; i < sources.size(); ++i) {
            if (Thread.interrupted()) throw new InterruptedException();
            objects[i] = stage.resolve("chunk-" + i + ".o").toString();
            if (cache != null) {
                List<String> parts = new ArrayList<>(common);
                parts.add(generated.relativize(sources.get(i)).toString());
                parts.add(ObjectCache.digest(sources.get(i)));
                keys[i] = ObjectCache.key(parts);
                Path kept = cache.find(keys[i]);
                if (kept != null) {
                    objects[i] = kept.toString();
                    continue;
                }
            }
            order.add(i);
        }
        if (cache != null) cache.trim();
        final int kept = sources.size() - order.size();
        order.sort(Comparator.comparingLong((Integer i) -> -sources.get(i).toFile().length()));
        final CompileRoom room = compileRoom(context);
        final int jobs = order.isEmpty() ? 1 : room.atOnce(sources.get(order.get(order.size() / 2)).toFile().length(),
            Math.min(MAX_JOBS, Math.min(Runtime.getRuntime().availableProcessors(), order.size())));
        appendLog(context, "\nCompiling " + order.size() + " files, " + jobs + " at a time (" + kept + " kept from an earlier build)\n");
        AtomicInteger finished = new AtomicInteger(kept);
        String atOnce = jobs > 1 ? " (" + jobs + " at a time)" : "";
        progress.accept("Compiling " + kept + " of " + sources.size() + " files" + atOnce + "…");
        List<CompileFailure> failures = Collections.synchronizedList(new ArrayList<>());
        List<Integer> retry = Collections.synchronizedList(new ArrayList<>());
        ExecutorService pool = Executors.newFixedThreadPool(jobs);
        try {
            List<Future<?>> tasks = new ArrayList<>();
            for (int index : order) {
                tasks.add(pool.submit(() -> {
                    if (!failures.isEmpty()) return null;  // another file failed for good: stop early
                    Path source = sources.get(index), object = Path.of(objects[index]);
                    int taken = room.enter(source.toFile().length());
                    boolean killed = false;
                    try {
                        CompileFailure failure = compileOne(context, stage, generated, base, source, object);
                        killed = failure != null && killed(failure.code) && jobs > 1;
                        if (killed) retry.add(index);
                        else if (failure != null) failures.add(failure);
                        else {
                            if (cache != null) objects[index] = cache.keep(keys[index], object).toString();
                            progress.accept("Compiling " + finished.incrementAndGet() + " of " + sources.size() + " files" + atOnce + "…");
                        }
                    } finally {
                        room.leave(taken, killed);
                    }
                    return null;
                }));
            }
            for (Future<?> task : tasks) {
                try {
                    task.get();
                } catch (ExecutionException e) {
                    Throwable cause = e.getCause();
                    if (cause instanceof IOException) throw (IOException) cause;
                    if (cause instanceof InterruptedException) throw (InterruptedException) cause;
                    throw new IOException("Native compilation failed: " + cause, cause);
                }
            }
        } finally {
            // Cancelled or failed: the other compilers are stopped (start() ends each one it waits on).
            pool.shutdownNow();
            while (!pool.awaitTermination(1, java.util.concurrent.TimeUnit.SECONDS)) pool.shutdownNow();
        }
        if (failures.isEmpty() && !retry.isEmpty()) {
            Collections.sort(retry);
            appendLog(context, "\n" + retry.size() + " compilers were stopped for memory: compiling them one at a time\n");
            for (int index : retry) {
                progress.accept("Compiling " + (finished.get() + 1) + " of " + sources.size() + " files (low on memory, one at a time)…");
                Path object = Path.of(objects[index]);
                CompileFailure failure = compileOne(context, stage, generated, base, sources.get(index), object);
                if (failure != null) {
                    failures.add(failure);
                    break;
                }
                if (cache != null) objects[index] = cache.keep(keys[index], object).toString();
                finished.incrementAndGet();
            }
        }
        if (!failures.isEmpty()) {
            CompileFailure failure = failures.get(0);
            throw new IOException(Messages.stageFailure("Native compilation of " + generated.relativize(failure.source),
                failure.code, failure.messages));
        }
        return List.of(objects);
    }

    // The generated code compiled (each object kept in the cache as it is made) and linked with the
    // runtime into libmain.so in the stage folder: the same steps for the game and for the self-test.
    private static Path compileAndLink(Context context, Path kit, Path stage, Path generated, ObjectCache cache,
                                       Consumer<String> progress)
            throws IOException, InterruptedException {
        List<Path> sources;
        try (Stream<Path> entries = Files.walk(generated)) {
            sources = entries.filter(file -> file.toString().endsWith(".cpp")).sorted()
                .collect(Collectors.toList());
        }
        if (sources.size() < 2) throw new IOException("The recompiler did not generate game code.");
        String clang = tool(context, "qilin_clang").getPath();
        Path include = kit.resolve("sysroot/usr/include");
        List<String> flags = new ArrayList<>(List.of("--target=" + PLATFORM,
            "-std=c++23", "-O2", "-DNDEBUG", "-fPIC", "-ffp-contract=off", "-w", "-nostdinc"));
        flags.addAll(DeviceRecipe.compilerFlags());
        List<String> base = new ArrayList<>(List.of(clang, "clang"));
        base.addAll(flags);
        base.addAll(List.of(
            "-isystem", include.resolve("c++/v1").toString(),
            "-isystem", kit.resolve("clang/include").toString(),
            "-isystem", include.resolve(TRIPLE).toString(), "-isystem", include.toString(),
            "-I", kit.resolve("include").toString(), "-I", generated.toString()));
        List<String> objectFiles = compileAll(context, stage, kit, generated, sources, base, flags, cache, progress);
        progress.accept("Linking the game runtime…");
        Path abiLib = kit.resolve("sysroot/usr/lib").resolve(TRIPLE);
        Path apiLib = abiLib.resolve("33");
        Path output = stage.resolve("libmain.so");
        List<String> link = new ArrayList<>(List.of(clang, "ld.lld", "-m", X86_64 ? "elf_x86_64" : "aarch64linux",
            "-shared", "--no-undefined", "--eh-frame-hdr"));
        if (!X86_64) link.add("--fix-cortex-a53-843419");
        link.addAll(List.of("-z", "now", "-z", "relro", "-z", "max-page-size=16384", "-soname", "libmain.so",
            "-o", output.toString(), apiLib.resolve("crtbegin_so.o").toString()));
        link.addAll(objectFiles);
        link.addAll(List.of("--whole-archive", kit.resolve("game.a").toString(), kit.resolve("runtime.a").toString(),
            "--no-whole-archive", "-L" + apiLib, "-L" + abiLib,
            "-landroid", "-llog", "-lOpenSLES", "--start-group", "-l:libc++_static.a",
            "-l:libc++abi.a", "-l:libunwind.a", kit.resolve("builtins.a").toString(),
            "--end-group", "-ldl", "-lm", "-lc", apiLib.resolve("crtend_so.o").toString()));
        runAgain(context, stage, "Native linker", link, null);
        return output;
    }

    // The toolchain on this device, end to end, on a few instructions of a program that isn't the
    // game: the recompiler, the compiler and the linker, as a build runs them. CI runs it in an
    // emulator (a debug APK, LauncherActivity's qilin.selftest extra); no game data is needed.
    static void selfTest(Context context, Consumer<String> progress) throws IOException, InterruptedException {
        Path root = work(context);
        withBuildLock(root, () -> {
            writeText(log(context).toPath(), "Self-test\n");
            unpack(context, root.resolve("kit"));
            try (BuildJob job = new BuildJob(root.resolve("selftest"))) {
                // The compiler on its own first, from this app's process (Android's system call
                // filter applies to it, not to a debugging shell's).
                run(context, job.stage, "Self-test compiler version", List.of(tool(context, "qilin_clang").getPath(), "version"));
                Path generated = Files.createDirectory(job.stage.resolve("generated"));
                DeviceRecipe.selfTest(context, job.stage, generated);
                Path output = compileAndLink(context, root.resolve("kit"), job.stage, generated, null, progress);
                if (Files.size(output) == 0) throw new IOException("The self-test linked an empty library.");
            }
        });
    }

    private static void buildLocked(Context context, Path root, Consumer<String> progress)
            throws IOException, InterruptedException {
        Path kit = root.resolve("kit");
        Path done = root.resolve("complete");
        String input = inputId(context);
        writeText(log(context).toPath(), "Preparing the game on this device\n");
        File disc = DeviceRecipe.input(context);
        progress.accept("Checking your game image…");
        checkDisc(context, disc);
        // The lift's sources, their objects and the library take a few GB at the build's peak: a phone
        // short of that is told so now, not by a compiler's "no space left" half an hour in. (An earlier
        // build's objects, kept to carry on from, are part of it already.)
        Path objects = root.resolve("objects");
        makeRoom(context, root.toFile(), Math.max(0, MIN_FREE_SPACE - folderSize(objects)), Messages::buildShortfall);
        progress.accept("Preparing compiler files…");
        unpack(context, kit);
        try (BuildJob job = new BuildJob(root.resolve("job"))) {
            Path stage = job.stage;
            Path generated = Files.createDirectory(stage.resolve("generated"));
            progress.accept("Recompiling your game image…");
            DeviceRecipe.generate(context, disc, kit, stage, generated);
            // The objects outlive the job folder: a build the app was closed in the middle of
            // compiles only what it hadn't finished, and one after an app update only what changed.
            Path output = compileAndLink(context, kit, stage, generated, new ObjectCache(objects), progress);
            if (!input.equals(inputId(context))) throw new IOException("The game image changed during compilation.");
            if (Files.size(output) == 0 || !output.toFile().setReadOnly())
                throw new IOException("Could not make the game runtime read-only.");
            Path receipt = stage.resolve("complete");
            // On the storage before the receipt that vouches for it: a phone that went off just after the
            // build could keep the receipt and a cut library, "Ready" and never starting.
            Durable.force(output);
            writeText(receipt, Durable.receipt(input, output));
            Files.deleteIfExists(done);
            Files.move(output, library(context).toPath(), StandardCopyOption.REPLACE_EXISTING,
                StandardCopyOption.ATOMIC_MOVE);
            Files.move(receipt, done, StandardCopyOption.ATOMIC_MOVE);
            if (root.toFile().getUsableSpace() < KEEP_FREE_SPACE) {
                try {
                    clearTree(objects);  // hundreds of MB, which only the next update's build has a use for
                } catch (IOException e) {
                    Log.w("QilinBuild", "Cannot remove the compiled objects", e);
                }
            }
        }
    }
}
