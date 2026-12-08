package com.recomp.ufc3;

import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.system.Os;
import android.util.Log;
import android.graphics.Color;
import android.os.Handler;
import android.os.Looper;
import android.view.Display;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

// Runs the recompiled game in its own process (":game"). SDL loads libmain.so and calls SDL_main (the SDK's
// windowed_app_main_sdl.cpp), which makes WWE2K14_FILES_DIR (the SDK's name for it) the working folder:
// Android/data/com.recomp.ufc3/files. The launcher's choices arrive as command-line flags (EXTRA_ARGS) and the
// touch controls' look (EXTRA_TOUCH = mode, size, opacity, vibrate). Back asks first.
public class GameActivity extends SDLActivity {
    private static final String TAG = "ufc3";
    private static final String GAME_FD = "@GAME_FD@";

    private String[] args = new String[0];
    private TouchOverlay overlay;
    private AlertDialog quitDialog;
    private OnBackInvokedCallback backCallback;
    private ParcelFileDescriptor gameFd;
    private TextView fpsView;
    private final Handler ui = new Handler(Looper.getMainLooper());

    // libmain.so (src/frame_stats.cpp): {fps, GPU ms per frame}.
    private static native float[] nativeFps();  // kept open for the whole run (the game reads the .iso through /proc/self/fd)

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        File files = getExternalFilesDir(null);
        if (files == null) files = getFilesDir();
        try {
            Os.setenv("WWE2K14_FILES_DIR", files.getAbsolutePath(), true);
        } catch (Exception e) {
            Log.e(TAG, "setenv failed", e);
        }
        args = buildArgs(files);
        Log.i(TAG, "argumentos do jogo: " + Arrays.toString(args));
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        hideSystemBars();

        int[] touch = getIntent().getIntArrayExtra(LauncherActivity.EXTRA_TOUCH);
        if (touch == null || touch.length != 4) touch = new int[] {TouchOverlay.MODE_AUTO, 100, 70, 1};
        if (touch[0] != TouchOverlay.MODE_OFF && mLayout != null) {
            overlay = new TouchOverlay(this, touch[0], touch[1], touch[2], touch[3] != 0);
            mLayout.addView(overlay, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            if (overlay.toggle() != null)
                mLayout.addView(overlay.toggle(), new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }
        setRefreshRate(getIntent().getIntExtra(LauncherActivity.EXTRA_REFRESH, 60));
        surfaceRate(getIntent().getIntExtra(LauncherActivity.EXTRA_REFRESH, 60), 0);
        if (getIntent().getBooleanExtra(LauncherActivity.EXTRA_FPS, false) && mLayout != null) {
            fpsView = new TextView(this);
            fpsView.setTextColor(Color.WHITE);
            fpsView.setTextSize(13);
            fpsView.setShadowLayer(3, 1, 1, Color.BLACK);
            fpsView.setBackgroundColor(0x66000000);
            fpsView.setPadding(12, 4, 12, 4);
            FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.START);
            mLayout.addView(fpsView, lp);
            ui.postDelayed(this::updateFps, 1000);
        }
        if (Build.VERSION.SDK_INT >= 33) {
            backCallback = this::askQuit;
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, backCallback);
        }
    }

    // The launcher's flags; started without them (adb, an old shortcut): the game folder and the defaults.
    private String[] buildArgs(File files) {
        String[] launched = getIntent().getStringArrayExtra(LauncherActivity.EXTRA_ARGS);
        List<String> out = new ArrayList<>();
        if (launched == null) launched = new String[] {"--game_data_root=" + new File(files, "game").getAbsolutePath()};
        for (String a : launched) {
            if (a.contains(GAME_FD)) {
                String uri = getIntent().getStringExtra(LauncherActivity.EXTRA_GAME_URI);
                try {
                    gameFd = getContentResolver().openFileDescriptor(Uri.parse(uri), "r");
                    a = a.replace(GAME_FD, "/proc/self/fd/" + gameFd.getFd());
                } catch (Exception e) {
                    Log.e(TAG, "nao deu para abrir o arquivo do jogo " + uri, e);
                    a = "--game_data_root=" + new File(files, "game").getAbsolutePath();
                }
            }
            out.add(a);
        }
        return out.toArray(new String[0]);
    }

    private void updateFps() {
        if (fpsView == null) return;
        try {
            float[] v = nativeFps();
            fpsView.setText(v[1] > 0 ? String.format(java.util.Locale.ROOT, "%.0f FPS  GPU %.1f ms", v[0], v[1])
                                     : String.format(java.util.Locale.ROOT, "%.0f FPS", v[0]));
        } catch (UnsatisfiedLinkError e) {
            fpsView.setText("FPS: -");
        }
        ui.postDelayed(this::updateFps, 500);
    }

    // The display mode at the current size with the refresh rate closest to hz (0 = leave it to the phone). A 60 fps game
    // on a 120 Hz panel shows every frame for 2 refreshes; at "automatic" a 90 Hz panel would show 1, 2, 1, 2 (judder).
    private void setRefreshRate(int hz) {
        if (hz <= 0) return;
        try {
            Display d = getWindowManager().getDefaultDisplay();
            Display.Mode cur = d.getMode(), best = null;
            for (Display.Mode m : d.getSupportedModes()) {
                if (m.getPhysicalWidth() != cur.getPhysicalWidth() || m.getPhysicalHeight() != cur.getPhysicalHeight()) continue;
                if (best == null || Math.abs(m.getRefreshRate() - hz) < Math.abs(best.getRefreshRate() - hz)) best = m;
            }
            if (best == null) return;
            WindowManager.LayoutParams a = getWindow().getAttributes();
            a.preferredDisplayModeId = best.getModeId();
            a.preferredRefreshRate = best.getRefreshRate();
            getWindow().setAttributes(a);
            Log.i(TAG, "tela: " + best.getRefreshRate() + " Hz (pedido " + hz + ")");
        } catch (Exception e) {
            Log.w(TAG, "taxa da tela: " + e);
        }
    }

    // The same rate asked on the game's video surface (Surface.setFrameRate, Android 12+): the window's display mode alone
    // was ignored on the POCO F8 Pro (HyperOS kept the panel at 120 Hz; the presenter measured 8.33 ms refreshes). Retried
    // until SDL's surface exists.
    private void surfaceRate(int hz, int tries) {
        if (hz <= 0 || Build.VERSION.SDK_INT < 31 || tries > 40) return;
        try {
            if (mSurface == null || !mSurface.getHolder().getSurface().isValid()) {
                ui.postDelayed(() -> surfaceRate(hz, tries + 1), 250);
                return;
            }
            mSurface.getHolder().getSurface().setFrameRate(hz, android.view.Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,
                                                           android.view.Surface.CHANGE_FRAME_RATE_ALWAYS);
            Log.i(TAG, "superficie: " + hz + " Hz pedido");
        } catch (Exception e) {
            Log.w(TAG, "taxa da superficie: " + e);
        }
    }

    // SDL sets the orientation from the window size at run time (portrait allowed), over the manifest: always landscape.
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected String[] getArguments() { return args; }

    @Override
    protected String[] getLibraries() { return new String[] {"c++_shared", "rexruntime", "main"}; }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    private void hideSystemBars() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() { askQuit(); }

    private void askQuit() {
        if (overlay != null && overlay.editing()) {
            overlay.cancelEdit();
            return;
        }
        if (quitDialog != null && quitDialog.isShowing()) return;
        boolean canMove = overlay != null && overlay.controlsShown();
        String[] items = canMove
                ? new String[] {"Continuar jogando", "Mover controles", "Voltar para o launcher", "Sair"}
                : new String[] {"Continuar jogando", "Voltar para o launcher", "Sair"};
        quitDialog = new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Sair do jogo? O que não foi salvo será perdido.")
                .setItems(items, (d, w) -> {
                    String c = items[w];
                    if (c.equals("Mover controles")) overlay.startEdit(null);
                    else if (c.equals("Voltar para o launcher")) quit(true);
                    else if (c.equals("Sair")) quit(false);
                })
                .create();
        quitDialog.show();
    }

    // This process ends at once (no game shutdown to wait for); the launcher, in its own process, comes back if wanted.
    private void quit(boolean toLauncher) {
        Log.i(TAG, toLauncher ? "o jogador voltou ao launcher" : "o jogador saiu pelo Voltar");
        if (toLauncher)
            startActivity(new Intent(this, LauncherActivity.class).putExtra(LauncherActivity.EXTRA_NO_AUTOSTART, true)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP));
        else
            finishAffinity();
        finish();
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override
    protected void onDestroy() {
        ui.removeCallbacksAndMessages(null);
        if (overlay != null) overlay.release();
        if (backCallback != null && Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback(backCallback);
        super.onDestroy();
    }
}
