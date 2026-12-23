package com.recomp.ufc3;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.os.Build;
import android.util.Log;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

// The app's own update: the latest release on GitHub, its .apk downloaded, checked (SHA-256, package, version) and handed to
// Android's installer, which asks the player and refuses an .apk signed with another key. Nothing about the phone is sent.
// The network is the launcher's only: the game's process has no INTERNET permission (AndroidManifest.xml).
final class Updater {
    private static final String LATEST = "https://api.github.com/repos/RayluanSilva/ufc3-recomp/releases/latest";

    static final class Release {
        String version, url, sha256, news;
        long size;
    }
    interface Progress { void at(long done, long total); }
    static final class Cancelled extends IOException {}

    private Updater() {}

    /** The installed version ("0.2.10"; a build made outside a release is "0.1.<code>", older than every release). */
    static String installed(Context c) {
        try { return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName; } catch (Exception e) { return "0"; }
    }

    /** True when version a ("0.2.10") comes after b. */
    static boolean newer(String a, String b) {
        String[] x = a.split("\\."), y = b.split("\\.");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int d = Integer.compare(number(x, i), number(y, i));
            if (d != 0) return d > 0;
        }
        return false;
    }
    private static int number(String[] v, int i) {
        try { return i < v.length ? Integer.parseInt(v[i].replaceAll("\\D", "")) : 0; } catch (NumberFormatException e) { return 0; }
    }

    private static HttpURLConnection open(String url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(15000);
        c.setReadTimeout(30000);
        c.setRequestProperty("User-Agent", "ufc3-recomp");
        if (c.getResponseCode() != 200) {
            int code = c.getResponseCode();
            c.disconnect();
            throw new IOException("GitHub: HTTP " + code);
        }
        return c;
    }

    static Release latest() throws Exception {
        HttpURLConnection c = open(LATEST);
        JSONObject o;
        try (InputStream in = c.getInputStream()) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            o = new JSONObject(new String(out.toByteArray(), StandardCharsets.UTF_8));
        } finally {
            c.disconnect();
        }
        Release r = new Release();
        r.version = o.getString("tag_name").replaceFirst("^v", "");
        r.news = news(o.optString("body", ""));
        JSONArray files = o.getJSONArray("assets");
        for (int i = 0; i < files.length(); i++) {
            JSONObject f = files.getJSONObject(i);
            String digest = f.optString("digest", "");
            if (!f.getString("name").endsWith(".apk") || !digest.startsWith("sha256:")) continue;
            r.url = f.getString("browser_download_url");
            r.size = f.getLong("size");
            r.sha256 = digest.substring(7).toLowerCase(Locale.ROOT);
        }
        if (r.url == null || !r.url.startsWith("https://github.com/")) throw new IOException(Lang.t("a versão publicada não tem o .apk"));
        return r;
    }

    // The release notes' first "###" section, without the markdown marks.
    static String news(String body) {
        String s = body.replace("\r", "");
        int a = s.indexOf("### ");
        if (a < 0) return "";
        a = s.indexOf('\n', a);
        if (a < 0) return "";
        int b = s.indexOf("\n### ", a);
        return s.substring(a, b < 0 ? s.length() : b).replace("**", "").replace("`", "").replaceAll("(?m)^- ", "• ").trim();
    }

    /** The release's .apk in the cache folder, checked. A whole one from an earlier try is used again. */
    static File download(Context c, Release r, Progress p, AtomicBoolean cancel) throws Exception {
        File dir = new File(c.getCacheDir(), "update"), apk = new File(dir, "ufc3-" + r.sha256 + ".apk");
        if (!apk.isFile() || !sha256(apk).equals(r.sha256)) {
            File[] old = dir.listFiles();
            if (old != null) for (File f : old) f.delete();
            dir.mkdirs();
            if (dir.getUsableSpace() < r.size * 4) throw new IOException(Lang.t("espaço insuficiente no celular"));  // the copy + the install
            File part = new File(dir, "part");
            HttpURLConnection h = open(r.url);
            try (InputStream in = h.getInputStream(); OutputStream out = new FileOutputStream(part)) {
                byte[] buf = new byte[1 << 16];
                long done = 0;
                for (int n; (n = in.read(buf)) > 0; ) {
                    if (cancel.get()) throw new Cancelled();
                    out.write(buf, 0, n);
                    done += n;
                    if (done > r.size) break;
                    p.at(done, r.size);
                }
            } catch (Exception e) {
                part.delete();
                throw e;
            } finally {
                h.disconnect();
            }
            if (part.length() != r.size || !sha256(part).equals(r.sha256)) {
                part.delete();
                throw new IOException(Lang.t("o arquivo baixado veio com defeito, tente de novo"));
            }
            if (!part.renameTo(apk)) throw new IOException("rename " + part);
        }
        PackageInfo got = c.getPackageManager().getPackageArchiveInfo(apk.getPath(), 0);
        PackageInfo own = c.getPackageManager().getPackageInfo(c.getPackageName(), 0);
        if (got == null || !c.getPackageName().equals(got.packageName)) throw new IOException(Lang.t("o arquivo baixado não é deste app"));
        if (got.getLongVersionCode() <= own.getLongVersionCode()) throw new IOException(Lang.t("a versão instalada já é mais nova"));
        return apk;
    }
    private static String sha256(File f) throws Exception {
        MessageDigest d = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0; ) d.update(buf, 0, n);
        }
        StringBuilder s = new StringBuilder();
        for (byte b : d.digest()) s.append(String.format(Locale.ROOT, "%02x", b));
        return s.toString();
    }

    /** Hands the .apk to Android's installer; Result gets its question and its answer. */
    static void install(Context c, File apk) throws Exception {
        PackageInstaller pi = c.getPackageManager().getPackageInstaller();
        for (PackageInstaller.SessionInfo s : pi.getMySessions()) try { pi.abandonSession(s.getSessionId()); } catch (Exception ignored) { }
        PackageInstaller.SessionParams sp = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        sp.setAppPackageName(c.getPackageName());
        sp.setSize(apk.length());
        int id = pi.createSession(sp);
        try (PackageInstaller.Session s = pi.openSession(id)) {
            try (InputStream in = new FileInputStream(apk); OutputStream out = s.openWrite("ufc3.apk", 0, apk.length())) {
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
                s.fsync(out);
            }
            int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);  // the installer adds its extras
            s.commit(PendingIntent.getBroadcast(c, id, new Intent(c, Result.class), flags).getIntentSender());
        }
    }

    /** The installer's answers (not exported: only our own PendingIntent reaches it). */
    public static final class Result extends BroadcastReceiver {
        @Override
        @SuppressWarnings("deprecation")
        public void onReceive(Context c, Intent i) {
            int st = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
            if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                Intent ask = i.getParcelableExtra(Intent.EXTRA_INTENT);
                if (ask != null) c.startActivity(ask.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                return;
            }
            String why = i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
            Log.i(LauncherActivity.TAG, "update: status " + st + " " + why);
            if (st == PackageInstaller.STATUS_SUCCESS) return;
            Toast.makeText(c, st == PackageInstaller.STATUS_FAILURE_ABORTED ? Lang.t("Atualização cancelada") : Lang.f("O Android não instalou: %s", String.valueOf(why)),
                    Toast.LENGTH_LONG).show();
        }
    }
}
