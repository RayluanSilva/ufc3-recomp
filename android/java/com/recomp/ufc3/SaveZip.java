package com.recomp.ufc3;

import android.content.SharedPreferences;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

// The save folder (files/user) as a .zip: export, import, and the two automatic copies made before JOGAR.
final class SaveZip {
    private static final long SNAP_MAX = 64L << 20;
    private static final int SNAP_KEEP = 2;

    private SaveZip() {}

    static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] b = new byte[1 << 16];
        for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
    }

    private static void list(File dir, List<File> out) {
        File[] l = dir.listFiles();
        if (l == null) return;
        for (File f : l) {
            if (f.isDirectory()) list(f, out);
            else out.add(f);
        }
    }

    /** Total size; n[0] = file count. */
    static long size(File dir, int[] n) {
        List<File> fs = new ArrayList<>();
        list(dir, fs);
        long s = 0;
        for (File f : fs) s += f.length();
        n[0] = fs.size();
        return s;
    }

    static int zip(File dir, OutputStream rawOut) throws IOException {
        List<File> fs = new ArrayList<>();
        list(dir, fs);
        String base = dir.getAbsolutePath() + File.separator;
        try (ZipOutputStream z = new ZipOutputStream(rawOut)) {
            for (File f : fs) {
                z.putNextEntry(new ZipEntry("user/" + f.getAbsolutePath().substring(base.length()).replace('\\', '/')));
                try (InputStream in = new FileInputStream(f)) { copy(in, z); }
                z.closeEntry();
            }
        }
        return fs.size();
    }

    private static int unzipTo(InputStream raw, File dir) throws IOException {
        int n = 0;
        String root = dir.getCanonicalPath() + File.separator;
        try (ZipInputStream z = new ZipInputStream(raw)) {
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                String name = e.getName().replace('\\', '/');
                if (name.startsWith("user/")) name = name.substring(5);
                if (name.isEmpty()) continue;
                File out = new File(dir, name);
                if (!out.getCanonicalPath().startsWith(root)) throw new IOException(Lang.f("caminho inválido no .zip: %s", e.getName()));
                if (e.isDirectory()) { out.mkdirs(); continue; }
                out.getParentFile().mkdirs();
                try (OutputStream o = new FileOutputStream(out)) { copy(z, o); }
                n++;
            }
        }
        return n;
    }

    static void deleteTree(File f) {
        File[] l = f.listFiles();
        if (l != null) for (File c : l) deleteTree(c);
        f.delete();
    }

    /** Replaces the save with the .zip's; the old one goes aside as user.before_<why>. */
    private static int replaceWith(InputStream in, File user, String why) throws IOException {
        File parent = user.getParentFile();
        File tmp = new File(parent, "user.restore_tmp");
        deleteTree(tmp);
        tmp.mkdirs();
        int n = unzipTo(in, tmp);
        File before = new File(parent, "user.before_" + why);
        deleteTree(before);
        if (user.exists() && !user.renameTo(before)) throw new IOException(Lang.t("não deu para separar o save atual"));
        if (!tmp.renameTo(user)) throw new IOException(Lang.f("não deu para pôr o save novo (o antigo está em %s)", before));
        return n;
    }

    static int importZip(InputStream in, File user) throws IOException { return replaceWith(in, user, "import"); }

    static void restoreSnapshot(File snap, File user) throws IOException {
        try (InputStream in = new FileInputStream(snap)) { replaceWith(in, user, "restore"); }
    }

    /** Newest first. */
    static File[] snapshots(File dir) {
        File[] l = dir.listFiles((d, n) -> n.endsWith(".zip"));
        if (l == null) return new File[0];
        Arrays.sort(l, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
        return l;
    }

    /** A copy before the game runs, when the save changed since the last copy (count + size + newest time). */
    static void snapshotIfChanged(File user, File dir, SharedPreferences prefs) throws IOException {
        List<File> fs = new ArrayList<>();
        list(user, fs);
        if (fs.isEmpty()) return;
        long size = 0, newest = 0;
        for (File f : fs) { size += f.length(); newest = Math.max(newest, f.lastModified()); }
        if (size > SNAP_MAX) return;
        String sig = fs.size() + ":" + size + ":" + newest;
        if (sig.equals(prefs.getString("snapshot_sig", ""))) return;
        dir.mkdirs();
        File out = new File(dir, "save-" + System.currentTimeMillis() + ".zip");
        try (OutputStream o = new FileOutputStream(out)) { zip(user, o); }
        File[] all = snapshots(dir);
        for (int i = SNAP_KEEP; i < all.length; i++) all[i].delete();
        prefs.edit().putString("snapshot_sig", sig).apply();
    }
}
