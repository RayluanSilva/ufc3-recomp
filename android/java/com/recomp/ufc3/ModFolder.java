package com.recomp.ufc3;

import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;

import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.security.MessageDigest;
import java.util.Locale;

// The MODS page's folder: the player's own copy of Undisputed Reborn (default.xex + DAT), read where it is.
// The mod changes the game's code, and that code is compiled into the app (libmain_reborn.so): only the version it was
// compiled from can run, so default.xex is checked by its SHA-256 (tools/reborn/prepare.py has the same one).
final class ModFolder {
    static final String VERSION = "Undisputed Reborn 1.2";
    static final String LIBRARY = "main_reborn";
    private static final String XEX_SHA256 = "6a8cdf67d72a81a1c8ff5548bf58e47841a8ec8a2f993187cbb6a3cfaeef22d4";
    private static final long XEX_SIZE = 31555584L;
    private static final String[] NEEDED = {"DAT/static_x.mpc", "DAT/game_x.mpc", "DAT/chara", "DAT/k1chr", "DAT/bkchr",
            "DAT/wbchr", "DAT/menu", "DAT/sound/sound.pck", "DAT/stage"};

    private ModFolder() {}

    // The file system path of a folder picked with the system's folder picker (internal storage or an SD card), or null.
    static File fromTree(Uri tree) {
        String id;
        try { id = DocumentsContract.getTreeDocumentId(tree); } catch (Exception e) { return null; }
        if (id.startsWith("raw:")) return new File(id.substring(4));
        int c = id.indexOf(':');
        if (c <= 0 || !"com.android.externalstorage.documents".equals(tree.getAuthority())) return null;
        String volume = id.substring(0, c), path = id.substring(c + 1);
        File root = volume.equals("primary") ? Environment.getExternalStorageDirectory() : new File("/storage", volume);
        return path.isEmpty() ? root : new File(root, path);
    }

    // The mod may be the folder itself or one folder inside it. null = no default.xex + DAT in either.
    static File find(File dir) {
        if (dir == null) return null;
        if (looksRight(dir)) return dir;
        File[] l = dir.listFiles();
        if (l != null) for (File f : l) if (f.isDirectory() && looksRight(f)) return f;
        return null;
    }

    private static boolean looksRight(File d) { return new File(d, "default.xex").isFile() && new File(d, "DAT").isDirectory(); }

    // Fast check before each start (the full one runs when the folder is chosen).
    static boolean ready(String path) {
        return !path.isEmpty() && new File(path, "default.xex").length() == XEX_SIZE
                && new File(path, "default.xex").canRead() && new File(path, NEEDED[0]).isFile();
    }

    // null = the version this app runs, complete as far as the main files go; otherwise what is wrong. Reads 30 MB.
    static String problem(File dir) throws Exception {
        File xex = new File(dir, "default.xex");
        if (!xex.canRead()) return "O app não consegue ler " + xex;
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        byte[] buf = new byte[1 << 20];
        try (InputStream in = new FileInputStream(xex)) {
            for (int n; (n = in.read(buf)) > 0; ) md.update(buf, 0, n);
        }
        StringBuilder hex = new StringBuilder();
        for (byte b : md.digest()) hex.append(String.format(Locale.ROOT, "%02x", b));
        if (!hex.toString().equals(XEX_SHA256))
            return "O default.xex dessa pasta não é o do " + VERSION + " que este app conhece (o mod foi atualizado ou é outra versão).";
        for (String n : NEEDED) if (!new File(dir, n).exists()) return "A cópia do mod está incompleta: falta " + n;
        return null;
    }
}
