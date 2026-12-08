package com.recomp.ufc3;

import java.io.File;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

// The English display name of an Xbox 360 content pack (STFS header: magic CON / LIVE / PIRS, name at 0x411 as UTF-16BE).
final class StfsName {
    private StfsName() {}

    static String read(File f) {
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            byte[] h = new byte[0x411 + 0x80];
            if (r.read(h) < h.length) return null;
            String magic = new String(h, 0, 4, StandardCharsets.US_ASCII);
            if (!magic.equals("LIVE") && !magic.equals("PIRS") && !magic.startsWith("CON")) return null;
            String s = new String(h, 0x411, 0x80, StandardCharsets.UTF_16BE);
            int z = s.indexOf('\0');
            s = (z >= 0 ? s.substring(0, z) : s).trim();
            return s.isEmpty() ? null : s;
        } catch (Exception e) {
            return null;
        }
    }
}
