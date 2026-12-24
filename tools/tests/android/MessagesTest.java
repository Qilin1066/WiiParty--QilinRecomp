package io.github.qilin1066.wiiparty;

// The launcher's messages (Messages.java) on a desktop JVM: run by android_touch_test.py.
public final class MessagesTest {
    static int checks;
    static void check(boolean value, String message) {
        ++checks;
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        // A refused disc: qilin identify's own words, unescaped, not "Disc check failed (3)".
        String identify = "\nDisc check\n{\"ok\": false, \"title\": \"\", \"id\": \"\", \"version\": \"\", \"checked\": true, \"plan\": \"\", "
            + "\"message\": \"This is Wii Party for Europe (SUPP01), \\\"x\\\" \\u00e9.\"}\n";
        check("This is Wii Party for Europe (SUPP01), \"x\" \u00e9.".equals(Messages.identifyMessage(identify)), "identify's message");
        check(Messages.stageFailure("Disc check", 3, identify).equals("This is Wii Party for Europe (SUPP01), \"x\" \u00e9."),
            "a refused disc says identify's message alone");
        check(Messages.identifyMessage("Disc check\nno answer\n") == null, "no identify answer");
        check(Messages.identifyMessage("{\"ok\": false, \"message\": \"cut") == null, "a cut answer");
        check(Messages.identifyMessage("{\"ok\": false, \"message\": \"\"}") == null, "an empty answer");
        // Another step: its last line, clipped; a step killed by Android for memory named as such.
        check(Messages.lastLine("Native compilation\nerror: out of memory\n\n").equals("error: out of memory"), "the last non-empty line");
        check(Messages.lastLine("").isEmpty(), "nothing said");
        check(Messages.lastLine("x".repeat(1000)).length() == 400, "a long line is clipped");
        String failed = Messages.stageFailure("Native linker", 1, "ld.lld: error: undefined symbol: f\n");
        check(failed.startsWith("Native linker failed (exit code 1).\n\nld.lld: error: undefined symbol: f")
            && failed.endsWith("Save troubleshooting log has the whole log."), "a failure with its last line: " + failed);
        check(Messages.stageFailure("Native compilation", 137, "").contains("lack of memory"), "a compiler killed for memory");
        check(Messages.stageFailure("Native compilation", 134, "").startsWith("Native compilation stopped on signal 6."), "another signal");
        check(Messages.stageFailure("Game recompiler", 2, "").startsWith("Game recompiler failed (exit code 2).\n\nSave"), "nothing said");
        // A build or an image import short of room, and why an image couldn't be unpacked.
        check(Messages.buildShortfall(1L << 30, 2L << 30) == null && Messages.buildShortfall(1L << 30, 1L << 30).contains("1280 MB"), "a build's room");
        check(Messages.imageShortfall(-1, 5) == null && Messages.imageShortfall(1L << 30, 0).contains("choose the image again"), "an image's room");
        check(Messages.unpackFailure(4, "qilin extract: this image is encrypted\n").contains(".rvz"), "an encrypted image");
        check(Messages.unpackFailure(4, "a newer format\n").startsWith("a newer format On a PC"), "an image not read here");
        check(Messages.unpackFailure(2, "\nthe image is cut short\n").equals("the image is cut short"), "another reason, in its own words");
        check(Messages.unpackFailure(137, "").contains("lack of memory"), "an unpacker killed for memory");
        // Errors are never an empty dialog nor a class name in front; a full phone says so.
        check(Messages.errorText(new NullPointerException()).equals("NullPointerException"), "an error without a message");
        check(Messages.errorText(new java.io.IOException("Cannot open sys.")).equals("Cannot open sys."), "an error's own words");
        check(Messages.errorText(new java.io.IOException("write failed: ENOSPC (No space left on device)")).contains("out of storage"),
            "no space left");
        // Free space before a copy: with room to spare; unknown sizes allowed.
        long mb = 1L << 20;
        check(Messages.spaceShortfall(1400 * mb, 4000 * mb) == null, "a disc that fits");
        check(Messages.spaceShortfall(-1, 0) == null && Messages.spaceShortfall(10 * mb, -1) == null, "a size not told");
        String shortfall = Messages.spaceShortfall(1400 * mb, 1500 * mb);
        check(shortfall != null && shortfall.contains("1656 MB") && shortfall.contains("1500 MB free"), "a disc that doesn't fit: " + shortfall);
        check(Messages.copyProgress(700 * mb, 1400 * mb).equals("Copying your game… 700 of 1400 MB (50%)"), "progress with a size");
        check(Messages.copyProgress(8 * mb, 0).equals("Copying your game… 8 MB"), "progress without one");
        System.out.println("Android launcher messages: " + checks + " checks passed");
    }
}
