package com.recomp.ufc3;

import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;

// The MODS page's folder: the player's own copy of a mod, read where it is. What the folder holds decides how it runs:
//   REBORN  Undisputed Reborn's own default.xex + DAT. It changes the game's code, and that code is compiled into the app
//           (libmain_reborn.so): only the version it was compiled from runs, checked by the SHA-256 of default.xex
//           (tools/reborn/prepare.py has the same one).
//   FULL    a whole game folder with the original default.xex and changed files: the original's code runs it as it is.
//   FILES   only the changed files (a DAT folder or what goes in it): a folder of links joins them with the player's
//           extracted game (view()); nothing is copied.
// Another default.xex is other code, which this app does not have: refused.
final class ModFolder {
    static final String VERSION = "Undisputed Reborn 1.2";
    static final String LIBRARY = "main_reborn";
    static final String REBORN = "reborn", FULL = "full", FILES = "files";
    /** True when JOGAR starts Undisputed Reborn (the launcher's choices): its cover, its gold and its gold buttons. */
    static boolean rebornOn(android.content.SharedPreferences p) {
        return p.getBoolean("mod_on", false) && !p.getString("mod_path", "").isEmpty() && p.getString("mod_kind", REBORN).equals(REBORN);
    }
    private static final String REBORN_SHA256 = "6a8cdf67d72a81a1c8ff5548bf58e47841a8ec8a2f993187cbb6a3cfaeef22d4";
    private static final String GAME_SHA256 = "39fb34cb7c42526469e85e2a1068a34eeddcb82abcd85e0937fc35b8b363d8e8";
    private static final long REBORN_SIZE = 31555584L;
    private static final String[] NEEDED = {"DAT/static_x.mpc", "DAT/game_x.mpc", "DAT/chara", "DAT/k1chr", "DAT/bkchr",
            "DAT/wbchr", "DAT/menu", "DAT/sound/sound.pck", "DAT/stage"};

    final String kind;
    final File dir;      // REBORN, FULL: the folder with default.xex. FILES: the one whose content goes over the game's DAT
    final int replaced;  // FILES: how many of the game's files it replaces

    private ModFolder(String kind, File dir, int replaced) { this.kind = kind; this.dir = dir; this.replaced = replaced; }

    String name() { return kind.equals(REBORN) ? VERSION : kind.equals(FULL) ? "Jogo modificado (pasta completa)" : "Mod de arquivos (%s arquivo(s) do jogo trocado(s))"; }
    String describe() { return describe(name(), replaced); }
    static String describe(String name, int replaced) { return Lang.f(name, replaced); }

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

    // The mod in the chosen folder or in one folder inside it; an exception says what is wrong. game = the player's extracted
    // game, or null. Reads default.xex (30 MB) when there is one.
    static ModFolder open(File chosen, File game) throws Exception {
        List<File> dirs = new ArrayList<>();
        dirs.add(chosen);
        File[] l = chosen.listFiles();
        if (l == null) throw new IOException(Lang.f("O app não consegue ler %s", chosen));
        Arrays.sort(l);
        for (File f : l) if (f.isDirectory()) dirs.add(f);
        for (File d : dirs) if (child(d, "default.xex") != null && child(d, "DAT") != null) return whole(d, game);
        boolean files = false;
        for (File d : dirs) {
            File dat = child(d, "DAT");
            if (dat == null || !dat.isDirectory()) dat = d;
            else files = true;
            if (game == null) continue;
            int n = replaces(new File(game, "DAT"), dat);
            if (n > 0) return new ModFolder(FILES, dat, n);
        }
        if (game == null)
            throw new IOException((files ? Lang.t("Essa pasta só tem os arquivos trocados pelo mod.") : Lang.f("Não achei um default.xex com a pasta DAT em %s.", chosen))
                    + Lang.t(" Para usar um mod só de arquivos, extraia antes o seu jogo em ARQUIVOS DO JOGO."));
        throw new IOException(Lang.f("Não reconheci um mod em %s: não tem o default.xex com a pasta DAT, nem arquivos com o nome dos arquivos do jogo", chosen));
    }

    private static ModFolder whole(File dir, File game) throws Exception {
        String sha = sha256(new File(dir, "default.xex"));
        String kind;
        if (sha.equals(REBORN_SHA256)) kind = REBORN;
        else if (sha.equals(GAME_SHA256) || game != null && sha.equals(sha256(new File(game, "default.xex")))) kind = FULL;
        else throw new IOException(Lang.f("O default.xex dessa pasta tem um código que este app não conhece (não é o do jogo original nem o do %s). "
                + "Mod que muda o código precisa ser recompilado no PC para uma versão nova do app.", VERSION));
        for (String n : NEEDED) if (!new File(dir, n).exists()) throw new IOException(Lang.f("A cópia está incompleta: falta %s", n));
        return new ModFolder(kind, dir, 0);
    }

    private static String sha256(File f) throws Exception {
        if (!f.canRead()) throw new IOException(Lang.f("O app não consegue ler %s", f));
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        byte[] buf = new byte[1 << 20];
        try (InputStream in = new FileInputStream(f)) {
            for (int n; (n = in.read(buf)) > 0; ) md.update(buf, 0, n);
        }
        StringBuilder hex = new StringBuilder();
        for (byte b : md.digest()) hex.append(String.format(Locale.ROOT, "%02x", b));
        return hex.toString();
    }

    // Fast check before each start (the full one runs when the folder is chosen).
    static boolean ready(String kind, String path, File game) {
        if (path.isEmpty()) return false;
        if (kind.equals(FILES)) return game != null && new File(path).canRead() && new File(path).isDirectory();
        File xex = new File(path, "default.xex");
        return xex.canRead() && (!kind.equals(REBORN) || xex.length() == REBORN_SIZE) && new File(path, NEEDED[0]).isFile();
    }

    // The game does not tell upper from lower case.
    private static File child(File dir, String name) {
        File exact = new File(dir, name);
        if (exact.exists()) return exact;
        File[] l = dir.listFiles();
        if (l != null) for (File f : l) if (f.getName().equalsIgnoreCase(name)) return f;
        return null;
    }

    private static Map<String, File> children(File dir) {
        Map<String, File> m = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
        File[] l = dir.listFiles();
        if (l != null) for (File f : l) m.put(f.getName(), f);
        return m;
    }

    // How many of the game's files the mod has too.
    private static int replaces(File game, File mod) {
        Map<String, File> own = children(game);
        int n = 0;
        for (File f : children(mod).values()) {
            File g = own.get(f.getName());
            if (g == null || g.isDirectory() != f.isDirectory()) continue;
            n += f.isDirectory() ? replaces(g, f) : 1;
        }
        return n;
    }

    // FILES: `view` becomes a game folder of links: the game's files, the mod's in their place (and the ones only it has).
    static void view(File game, File mod, File view) throws IOException {
        remove(view);
        if (!view.mkdirs()) throw new IOException(Lang.f("não deu para criar %s", view));
        for (File f : children(game).values()) {
            if (f.getName().equalsIgnoreCase("DAT")) join(f, mod, new File(view, f.getName()));
            else link(f, view);
        }
    }

    private static void join(File game, File mod, File out) throws IOException {
        if (!out.mkdir()) throw new IOException(Lang.f("não deu para criar %s", out));
        Map<String, File> left = children(mod);
        for (File g : children(game).values()) {
            File m = left.remove(g.getName());
            if (m == null || m.isDirectory() != g.isDirectory()) link(g, out);
            else if (m.isDirectory()) join(g, m, new File(out, g.getName()));
            else Files.createSymbolicLink(new File(out, g.getName()).toPath(), m.toPath());
        }
        for (File m : left.values()) link(m, out);
    }

    private static void link(File target, File dir) throws IOException {
        Files.createSymbolicLink(new File(dir, target.getName()).toPath(), target.toPath());
    }

    // Links are removed, never followed: what they point to is the player's game and mod.
    private static void remove(File f) throws IOException {
        if (!Files.exists(f.toPath(), LinkOption.NOFOLLOW_LINKS)) return;
        if (!Files.isSymbolicLink(f.toPath())) {
            File[] l = f.listFiles();
            if (l != null) for (File c : l) remove(c);
        }
        Files.delete(f.toPath());
    }
}
