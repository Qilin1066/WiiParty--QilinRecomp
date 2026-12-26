package io.github.qilin1066.wiiparty;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

// Another game's disc image is told by its first bytes; every other file goes through whole.
public final class DiscStartTest {
    private static byte[] image(String kind, int at, String id, int size) {
        byte[] all = new byte[size];
        for (int i = 0; i < size; ++i) all[i] = (byte) (i * 31);
        Arrays.fill(all, 0, Math.min(size, 0x9000), (byte) 0);
        byte[] name = kind.getBytes(StandardCharsets.ISO_8859_1);
        System.arraycopy(name, 0, all, 0, name.length);
        if (kind.equals("CISO")) all[8] = 1;
        System.arraycopy(id.getBytes(StandardCharsets.US_ASCII), 0, all, at, 6);
        byte[] wii = { 0x5D, 0x1C, (byte) 0x9E, (byte) 0xA3 };
        System.arraycopy(wii, 0, all, at + 0x18, 4);
        return all;
    }

    // "whole", or what the player is told.
    private static String read(byte[] file) {
        try (InputStream in = DiscStart.checked(new ByteArrayInputStream(file), "Wii Party", "SUP")) {
            return Arrays.equals(in.readAllBytes(), file) ? "whole" : "changed";
        } catch (IOException e) {
            return e.getMessage();
        }
    }

    private static void check(String what, String got, String wanted) {
        if (!got.equals(wanted)) throw new AssertionError(what + ": " + got);
    }

    public static void main(String[] args) {
        String other = "This is another game's disc (RSBE01). This app plays Wii Party: choose its disc image.";
        String[] kinds = { "", "RVZ\1", "WIA\1", "CISO", "WBFS" };
        int[] places = { 0, 0x58, 0x58, 0x8000, 0x200 };
        for (int i = 0; i < kinds.length; ++i) {
            check(kinds[i] + ", this game", read(image(kinds[i], places[i], "SUPP01", 100_000)), "whole");
            check(kinds[i] + ", another", read(image(kinds[i], places[i], "RSBE01", 100_000)), other);
        }
        check("empty", read(new byte[0]), "whole");
        check("cut short", read(Arrays.copyOf(image("RVZ\1", 0x58, "RSBE01", 100_000), 0x60)), "whole");
        check("no disc", read(new byte[70_000]), "whole");
        System.out.println("DiscStartTest: passed");
    }
}
