package io.github.qilin1066.wiiparty;

// The launcher's words for what went wrong, without Android dependencies: the same
// code is exercised by the desktop JVM tests (tools/tests/android/MessagesTest.java).
final class Messages {
    private Messages() {}

    // Room kept free beside a disc's copy: the copy fails with "no space" just short of the end otherwise.
    static final long SPARE = 256L << 20;

    // An error's own words: never an empty dialog (some exceptions have no message), nor a
    // class name in front ("java.io.IOException: ..."); a full phone said as such, not as ENOSPC.
    static String errorText(Throwable error) {
        if (LostSource.is(error)) return LostSource.TEXT;
        String text = error.getMessage();
        if (text == null || text.trim().isEmpty()) return error.getClass().getSimpleName();
        if (text.contains("ENOSPC") || text.contains("No space left"))
            return "This phone is out of storage space. Free some space, then try again.";
        return text.trim();
    }

    // What `qilin identify --json` said of a disc (its last answer in a step's output): the
    // words the desktop launcher shows ("This is Wii Party for Europe..."), or null if none.
    static String identifyMessage(String output) {
        String[] lines = output.split("\\r?\\n");
        for (int i = lines.length - 1; i >= 0; --i) {
            String line = lines[i].trim();
            if (!line.startsWith("{\"ok\":")) continue;
            int at = line.indexOf("\"message\": \"");
            if (at < 0) return null;
            StringBuilder text = new StringBuilder();
            for (int k = at + 12; k < line.length(); ++k) {
                char c = line.charAt(k);
                if (c == '"') return text.length() > 0 ? clip(text.toString().trim()) : null;
                if (c != '\\' || k + 1 >= line.length()) { text.append(c); continue; }
                char e = line.charAt(++k);
                if (e == 'u' && k + 4 < line.length()) {
                    try {
                        text.append((char) Integer.parseInt(line.substring(k + 1, k + 5), 16));
                    } catch (NumberFormatException bad) {
                        return null;
                    }
                    k += 4;
                } else text.append(e == 'n' || e == 't' || e == 'r' ? ' ' : e);
            }
            return null;  // cut short
        }
        return null;
    }

    // A step's last non-empty line, clipped; "" if it said nothing.
    static String lastLine(String output) {
        String[] lines = output.split("\\r?\\n");
        for (int i = lines.length - 1; i >= 0; --i)
            if (!lines[i].trim().isEmpty()) return clip(lines[i].trim());
        return "";
    }

    private static String clip(String text) {
        return text.length() <= 400 ? text : text.substring(0, 397) + "...";
    }

    // A build step that ended with `code` (Process.waitFor), said with what it wrote: the disc
    // check's own answer, or the step's last line. A step ended by a signal is 128 + its number:
    // Android's low-memory killer sends SIGKILL (9), named as such rather than as a bare 137.
    static String stageFailure(String stage, int code, String output) {
        String text;
        if (code == 137 || code == 9 || code == -9) {
            text = stage + " was stopped by Android, most likely for lack of memory. Close other apps, then try again.";
        } else {
            String said = identifyMessage(output);
            if (said != null) return said;
            text = code > 128 && code < 160 ? stage + " stopped on signal " + (code - 128) + "."
                : stage + " failed (exit code " + code + ").";
            String last = lastLine(output);
            if (!last.isEmpty()) text += "\n\n" + last;
        }
        return text + "\n\nSave troubleshooting log has the whole log.";
    }

    static long megabytesUp(long bytes) { return (bytes + (1L << 20) - 1) >> 20; }

    // Whether `size` bytes fit in `free` with SPARE to spare, or the message that says what is
    // needed; null when they fit or either is unknown (negative).
    static String spaceShortfall(long size, long free) {
        if (size < 0 || free < 0 || size + SPARE <= free) return null;
        return "Copying this disc needs about " + megabytesUp(size + SPARE) + " MB of free storage; this phone has "
            + (free >> 20) + " MB free. Free some space, then choose the folder again.";
    }

    // The same for a build on the phone, which needs `size` bytes at its peak.
    static String buildShortfall(long size, long free) {
        if (size < 0 || free < 0 || size + SPARE <= free) return null;
        return "Building the game needs about " + megabytesUp(size + SPARE) + " MB of free storage; this phone has "
            + (free >> 20) + " MB free. Free some space, then build again.";
    }

    // The same for a disc image's copy and the disc unpacked from it, `size` bytes together.
    static String imageShortfall(long size, long free) {
        if (size < 0 || free < 0 || size + SPARE <= free) return null;
        return "The disc image's copy and its unpacked disc need about " + megabytesUp(size + SPARE) + " MB of free storage; this phone has "
            + (free >> 20) + " MB free. Free some space, then choose the image again.";
    }

    // Why `qilin extract` stopped, for the player: its last line said why; exit 4 is an image it
    // can't unpack here (an encrypted one most often, which this project never decrypts).
    static String unpackFailure(int code, String output) {
        String reason = lastLine(output);
        if (code == 4 && reason.contains("encrypted"))
            return "This disc image keeps the game encrypted (an .iso, .wbfs or .ciso of a retail disc), which this phone "
                + "can't read. Convert it to .rvz in Dolphin on a PC (right-click the game, Convert File, RVZ) and choose that.";
        if (code == 4)
            return (reason.isEmpty() ? "This disc image can't be unpacked on the phone." : reason)
                + " On a PC, extract the disc with Dolphin (or convert it to .rvz) and choose that instead.";
        if (code == 137 || code == 9) return stageFailure("Unpacking the disc image", code, output);
        return reason.isEmpty() ? "The disc image couldn't be unpacked (" + code + "). See the troubleshooting log." : reason;
    }

    // The copy's progress line: with the whole size when it is known.
    static String copyProgress(long copied, long size) {
        long mb = copied >> 20;
        if (size <= 0) return "Copying your game… " + mb + " MB";
        return "Copying your game… " + mb + " of " + megabytesUp(size) + " MB (" + Math.min(100, copied * 100 / size) + "%)";
    }
}
