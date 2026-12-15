package com.recomp.ufc3;

import android.app.ActivityManager;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.system.Os;
import android.system.OsConstants;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.RandomAccessFile;
import java.util.Locale;

// The performance HUD (launcher "Mostrar FPS na tela"): one pill at the top center of the game,
//   60 FPS | CPU 38% | GPU 71% | RAM 2.4 GB
// FPS and GPU ms come from libmain.so (src/frame_stats.cpp, GameActivity.nativeFps). CPU = this process (the game runs in
// its own ":game" process) from /proc/self/stat, as a share of all cores. GPU = the driver's busy counter where the phone
// lets an app read it (Adreno kgsl / Mali), otherwise the GPU time per frame over the frame interval. RAM = the game
// process's resident memory, from /proc/self/statm. Read twice a second; nothing here touches the game's threads.
final class PerfHud {
    private static final String[] GPU_BUSY = {
            "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage",  // Adreno: "57 %"
            "/sys/kernel/gpu/gpu_busy",                       // some Mali / Exynos kernels: "57"
    };
    private static final int GREEN = 0xFF4CD964, YELLOW = 0xFFFFCC00, RED = 0xFFFF453A, LABEL = 0xFFB8B8C0, SEP = 0xFF5A5A62;

    final TextView view;
    private final long clockTick = Math.max(1, Os.sysconf(OsConstants._SC_CLK_TCK));
    private final long pageSize = Math.max(1, Os.sysconf(OsConstants._SC_PAGESIZE));
    private final int cores = Math.max(1, Runtime.getRuntime().availableProcessors());
    private final long totalRam;
    private String gpuBusyPath;  // null = none readable (checked once)
    private boolean gpuChecked;
    private long lastCpuTicks = -1, lastWallNs;

    PerfHud(Context ctx) {
        view = new TextView(ctx);
        view.setTextColor(Color.WHITE);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        view.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        view.setShadowLayer(2, 0, 1, Color.BLACK);
        float d = ctx.getResources().getDisplayMetrics().density;
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0x99000000);
        bg.setCornerRadius(14 * d);
        bg.setStroke(Math.max(1, Math.round(d)), 0x33FFFFFF);
        view.setBackground(bg);
        view.setPadding(Math.round(12 * d), Math.round(3 * d), Math.round(12 * d), Math.round(3 * d));
        view.setText("FPS --");
        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
        ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
        if (am != null) am.getMemoryInfo(mi);
        totalRam = mi.totalMem;
    }

    FrameLayout.LayoutParams layoutParams(Context ctx) {
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        lp.topMargin = Math.round(6 * ctx.getResources().getDisplayMetrics().density);
        return lp;
    }

    // fpsGpu = GameActivity.nativeFps() ({fps, GPU ms per frame}), or null when libmain.so has no such function.
    void update(float[] fpsGpu) {
        SpannableStringBuilder s = new SpannableStringBuilder();
        if (fpsGpu == null) {
            add(s, "FPS --", Color.WHITE);
        } else {
            float fps = fpsGpu[0];
            add(s, String.format(Locale.ROOT, "%2.0f", fps), fps >= 55 ? GREEN : fps >= 28 ? YELLOW : RED);
            add(s, " FPS", LABEL);
        }
        sep(s);
        int cpu = cpuPercent();
        add(s, "CPU ", LABEL);
        add(s, cpu < 0 ? "--" : String.format(Locale.ROOT, "%2d%%", cpu), load(cpu));
        sep(s);
        int gpu = gpuPercent(fpsGpu);
        add(s, "GPU ", LABEL);
        add(s, gpu < 0 ? "--" : String.format(Locale.ROOT, "%2d%%", gpu), load(gpu));
        sep(s);
        long rss = rssBytes();
        add(s, "RAM ", LABEL);
        String ram = rss < 0 ? "--" : String.format(Locale.ROOT, "%.1f", rss / 1073741824.0);
        int ramColor = (totalRam > 0 && rss > 0) ? load((int) (rss * 100 / totalRam)) : Color.WHITE;
        add(s, ram, ramColor);
        add(s, totalRam > 0 ? String.format(Locale.ROOT, "/%.0f GB", Math.ceil(totalRam / 1073741824.0)) : " GB", LABEL);
        view.setText(s);
    }

    private static int load(int pct) { return pct < 0 ? Color.WHITE : pct < 70 ? GREEN : pct < 90 ? YELLOW : RED; }

    private static void add(SpannableStringBuilder s, String t, int color) {
        int a = s.length();
        s.append(t);
        s.setSpan(new ForegroundColorSpan(color), a, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }

    private static void sep(SpannableStringBuilder s) { add(s, "  |  ", SEP); }

    // The game process's CPU time (user + system) since the last call, as a share of all cores.
    private int cpuPercent() {
        String st = readLine("/proc/self/stat");
        if (st == null) return -1;
        int close = st.lastIndexOf(')');  // the process name may hold spaces
        if (close < 0) return -1;
        String[] f = st.substring(close + 2).split(" ");
        if (f.length < 13) return -1;
        long ticks;
        try { ticks = Long.parseLong(f[11]) + Long.parseLong(f[12]); } catch (NumberFormatException e) { return -1; }  // utime, stime
        long now = System.nanoTime();
        int pct = -1;
        if (lastCpuTicks >= 0 && now > lastWallNs) {
            double busy = (ticks - lastCpuTicks) / (double) clockTick;
            double wall = (now - lastWallNs) / 1e9;
            pct = (int) Math.round(Math.min(100.0, busy / wall / cores * 100.0));
        }
        lastCpuTicks = ticks;
        lastWallNs = now;
        return pct;
    }

    private int gpuPercent(float[] fpsGpu) {
        if (!gpuChecked) {
            gpuChecked = true;
            for (String p : GPU_BUSY) if (parsePercent(readLine(p)) >= 0) { gpuBusyPath = p; break; }
        }
        if (gpuBusyPath != null) {
            int v = parsePercent(readLine(gpuBusyPath));
            if (v >= 0) return Math.min(100, v);
        }
        if (fpsGpu == null || fpsGpu.length < 2 || fpsGpu[0] <= 0 || fpsGpu[1] <= 0) return -1;
        return (int) Math.min(100, Math.round(fpsGpu[1] * fpsGpu[0] / 10.0));  // GPU ms per frame / (1000 / fps) * 100
    }

    private long rssBytes() {
        String st = readLine("/proc/self/statm");
        if (st == null) return -1;
        String[] f = st.trim().split("\\s+");
        if (f.length < 2) return -1;
        try { return Long.parseLong(f[1]) * pageSize; } catch (NumberFormatException e) { return -1; }
    }

    private static int parsePercent(String s) {
        if (s == null) return -1;
        StringBuilder d = new StringBuilder();
        for (char c : s.toCharArray()) { if (Character.isDigit(c)) d.append(c); else if (d.length() > 0) break; }
        if (d.length() == 0 || d.length() > 3) return -1;
        return Integer.parseInt(d.toString());
    }

    private static String readLine(String path) {
        try (RandomAccessFile f = new RandomAccessFile(path, "r")) {
            return f.readLine();
        } catch (Exception e) {
            return null;
        }
    }
}
