package com.recomp.ufc3;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.text.TextUtils;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.nio.channels.FileChannel;
import java.util.concurrent.atomic.AtomicBoolean;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

// UFC Undisputed 3: the launcher (the app's entry point; the game runs in its own process, GameActivity ":game").
// Same pages and choices as the WWE 2K15 port's launcher (recovered from its APK, 2026-12-07), minus what is WWE-only;
// what the UFC 3 port does not have yet is listed on GRÁFICOS under "AINDA NÃO DISPONÍVEL NO UFC 3".
// Files (Android/data/com.recomp.ufc3/files): game/ (or a chosen .iso), dlc/, user/ (saves), snapshots/,
// touch_layout.txt, touch_layout_reborn.txt, logs/.
public class LauncherActivity extends Activity {
    static final String TAG = "ufc3";
    static final String PREFS = "opcoes";
    static final String EXTRA_FPS = "com.recomp.ufc3.FPS", EXTRA_REFRESH = "com.recomp.ufc3.REFRESH";
    static final String EXTRA_ARGS = "com.recomp.ufc3.ARGS", EXTRA_GAME_URI = "com.recomp.ufc3.GAME_URI",
            EXTRA_TOUCH = "com.recomp.ufc3.TOUCH", EXTRA_NO_AUTOSTART = "no_autostart", EXTRA_MOD = "com.recomp.ufc3.MOD";
    private static final int REQ_GAME = 1, REQ_DLC = 2, REQ_EXPORT = 3, REQ_IMPORT = 4, REQ_DRIVER = 5, REQ_MOD = 6;
    private static final int RED = 0xFFD7141A, GOLD = 0xFFD9A62E, BG = 0xFF0B0B0D, FIELD = 0x26FFFFFF, EDGE = 0x2EFFFFFF,
            TEXT = 0xFFF7F7FA, DIM = 0xFFCDCDD6;
    private static final String[] PAGES = {"Jogo", "Gráficos", "Controles", "DLC", "Saves", "Mods", "Atualização", "Início"};
    private static final int[] ICONS = {Icon.DISC, Icon.SCREEN, Icon.PAD, Icon.BOX, Icon.SAVE, Icon.MOD, Icon.UPDATE, Icon.HOME};
    private static final int PAGE_GAME = 0, PAGE_MODS = 5, PAGE_UPDATE = 6, PAGE_HOME = 7;
    private static final int[] MENU = {PAGE_HOME, PAGE_GAME, 1, 2, 3, 4, PAGE_MODS, PAGE_UPDATE};  // the side menu's order

    private SharedPreferences prefs;
    // The look follows what JOGAR starts: the original game's cover and red, or Undisputed Reborn's cover and gold.
    private boolean rebornLook;
    private Bitmap cover;
    private int accent = RED;
    private int current = PAGE_HOME;
    private LinearLayout page, menu;
    private FrameLayout content;
    private Button sidePlay;  // JOGAR under the menu, on every page but the home one (it has its own)
    private TextView status, specs, credit;  // the home page's lines
    private Updater.Release updateFound;  // a newer version waiting for the launcher to be in front, to be offered
    private Button updateButton;  // on the home page, while a newer version is out
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Handler ui = new Handler(Looper.getMainLooper());
    private volatile boolean busy;
    private int confirmSnapshot = -1;
    private boolean askedUsbIso;

    // ---------------------------------------------------------------- folders
    File files() { File f = getExternalFilesDir(null); return f != null ? f : getFilesDir(); }
    File gameDir() { return new File(files(), "game"); }
    File dlcDir() { return new File(files(), "dlc"); }
    // The mod's saves are its own (its roster does not fit the original game's); SAVES shows the ones of what JOGAR starts.
    File userDir() { return new File(files(), "user" + saveSuffix()); }
    File snapDir() { return new File(files(), "snapshots" + saveSuffix()); }
    // A mod of files on the original's code: its own saves too, unless the player shares them (a texture mod changes nothing there).
    private String saveSuffix() {
        if (!modOn()) return "";
        if (modKind().equals(ModFolder.REBORN)) return "_reborn";
        return prefs.getBoolean("mod_share_saves", false) ? "" : "_mod";
    }
    File modsDir() { return new File(files(), "mods"); }  // for copies by USB

    // ---------------------------------------------------------------- life cycle
    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        Lang.init(this);
        dlcDir().mkdirs();
        gameDir().mkdirs();
        modsDir().mkdirs();
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        hideSystemBars();
        noteDriverWorked();
        // A driver trial file still there: the game did not reach 600 frames with the chosen driver (it closed or froze).
        // One that already ran on this system is kept: then something else closed the game (a mod, the player).
        if (trialFile().exists()) {
            String bad = prefs.getString("driver", "");
            trialFile().delete();
            if (!bad.isEmpty() && !driverMark(bad).equals(prefs.getString("driver_ok", ""))) {
                prefs.edit().putString("driver", "").apply();
                toast(Lang.f("O jogo não chegou a rodar com o driver %s: voltei para o driver do celular.", driverName(new File(driversDir(), bad))));
            }
        }
        buildUi();
        boolean noAuto = getIntent().getBooleanExtra(EXTRA_NO_AUTOSTART, false);
        if (b == null && !noAuto && prefs.getBoolean("auto_start", false) && gameReady()) play();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
        if (hasFocus) offerFoundUpdate();
    }

    // Landscape, full screen (like the game): no status bar over the cover.
    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    @Override
    protected void onResume() {
        super.onResume();
        autoCheckUpdate();  // here and not in onCreate: opened again while still in memory, the launcher only resumes
        String pending = prefs.getString("mod_pending", "");  // back from the storage permission screen
        if (!pending.isEmpty() && !busy && storageAccess()) checkMod(new File(pending));
        refreshStatus();
        if (!askedUsbIso && !busy && gameIso() != null && !extracted()) {
            askedUsbIso = true;
            File iso = gameIso();
            new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                    .setTitle(Lang.f("Extrair %s?", iso.getName()))
                    .setMessage(Lang.t("O launcher extrai a imagem de disco para a pasta do jogo (o mesmo formato da pasta extraída, com o default.xex e a pasta DAT). "
                            + "Precisa de espaço livre do tamanho do jogo (~7 GB). Depois você pode apagar o .iso."))
                    .setPositiveButton(Lang.t("EXTRAIR"), (d, w) -> extractUsbIso(iso))
                    .setNegativeButton(Lang.t("Agora não"), null)
                    .show();
        }
    }

    // ---------------------------------------------------------------- UI frame
    // Glass: the cover, blurred and darkened, is the background of every page; the menu and the cards are translucent sheets over it.
    // The menu at the left, the page at the right. The home page: the title, the quick switches, JOGAR and the cover.
    private void buildUi() {
        rebornLook = rebornOn();
        accent = rebornLook ? GOLD : RED;
        cover = null;
        try (InputStream in = getAssets().open(rebornLook ? "cover_reborn.jpg" : "cover.jpg")) {
            cover = BitmapFactory.decodeStream(in);
        } catch (Exception e) {
            Log.w(TAG, "sem capa: " + e);
        }
        FrameLayout back = new FrameLayout(this);
        back.setBackgroundColor(BG);
        if (cover != null) {
            ImageView mist = new ImageView(this);
            mist.setScaleType(ImageView.ScaleType.CENTER_CROP);
            mist.setImageBitmap(blurred(cover));
            back.addView(mist, new FrameLayout.LayoutParams(-1, -1));
            View shade = new View(this);
            shade.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[] {0x8C08080A, 0xB808080A}));
            back.addView(shade, new FrameLayout.LayoutParams(-1, -1));
        }
        LinearLayout root = new LinearLayout(this);
        back.addView(root, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout side = new LinearLayout(this);
        side.setOrientation(LinearLayout.VERTICAL);
        side.setBackground(new android.graphics.drawable.LayerDrawable(new android.graphics.drawable.Drawable[] {dark(20), glass(20)}));
        side.setPadding(dp(6), dp(6), dp(6), dp(6));
        ScrollView ms = new ScrollView(this);
        ms.setVerticalScrollBarEnabled(false);
        menu = new LinearLayout(this);
        menu.setOrientation(LinearLayout.VERTICAL);
        ms.addView(menu);
        side.addView(ms, new LinearLayout.LayoutParams(-1, 0, 1f));
        for (int idx : MENU) {
            TextView t = text(PAGES[idx], 14, DIM);
            t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
            t.setGravity(Gravity.CENTER_VERTICAL);
            t.setSingleLine(true);
            t.setPadding(dp(12), 0, dp(10), 0);
            t.setCompoundDrawablePadding(dp(12));
            t.setFocusable(true);
            t.setOnClickListener(v -> showPage(idx));
            menu.addView(t, new LinearLayout.LayoutParams(-1, dp(38)));
        }
        sidePlay = playButton(16);
        LinearLayout.LayoutParams pl = new LinearLayout.LayoutParams(-1, dp(44));
        pl.topMargin = dp(6);
        side.addView(sidePlay, pl);
        LinearLayout.LayoutParams sl = new LinearLayout.LayoutParams(dp(172), -1);
        sl.setMargins(dp(10), dp(8), 0, dp(8));
        root.addView(side, sl);

        content = new FrameLayout(this);
        root.addView(content, new LinearLayout.LayoutParams(0, -1, 1f));
        setContentView(back);
        showPage(current);
    }

    private Button playButton(int sp) {
        Button b = button("JOGAR", true);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        b.setLetterSpacing(0.06f);
        b.setOnClickListener(v -> play());
        return b;
    }

    private void paintMenu() {
        String v = prefs.getString("update_version", "");
        boolean news = !v.isEmpty() && prefs.getBoolean("update_check", true) && Updater.newer(v, Updater.installed(this));
        for (int i = 0; i < MENU.length; i++) {
            TextView t = (TextView) menu.getChildAt(i);
            boolean on = MENU[i] == current;
            t.setTextColor(on ? TEXT : DIM);
            t.setSelected(on);
            t.setBackground(pressable(on ? (accent & 0xFFFFFF) | 0x66000000 : 0, 14));
            Icon icon = new Icon(ICONS[MENU[i]], on ? TEXT : DIM, dp(20));
            GradientDrawable dot = null;
            if (news && MENU[i] == PAGE_UPDATE) {
                dot = round(accent, 0);
                dot.setSize(dp(8), dp(8));
            }
            t.setCompoundDrawablesWithIntrinsicBounds(icon, null, dot, null);
        }
    }

    private void showPage(int idx) {
        current = idx;
        paintMenu();
        sidePlay.setVisibility(idx == PAGE_HOME ? View.GONE : View.VISIBLE);
        content.removeAllViews();
        confirmSnapshot = -1;
        if (idx == PAGE_HOME) {
            pageHome();
            return;
        }
        ScrollView sv = new ScrollView(this);
        page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(24), dp(16), dp(24), dp(24));
        sv.addView(page, new FrameLayout.LayoutParams(getResources().getConfiguration().screenWidthDp > 1040 ? dp(860) : -1, -2));
        content.addView(sv, new FrameLayout.LayoutParams(-1, -1));
        TextView title = text(PAGES[idx], 24, TEXT);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        page.addView(title);
        switch (idx) {
            case PAGE_GAME: pageGame(); break;
            case 1: pageGraphics(); break;
            case 2: pageTouch(); break;
            case 3: pageDlc(); break;
            case PAGE_MODS: pageMods(); break;
            case PAGE_UPDATE: pageUpdate(); break;
            default: pageSaves(); break;
        }
        page.addView(credits());
    }

    // ---------------------------------------------------------------- INÍCIO
    private void pageHome() {
        LinearLayout home = new LinearLayout(this);
        home.setGravity(Gravity.CENTER_VERTICAL);
        ScrollView sv = new ScrollView(this);
        sv.setFillViewport(true);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER_VERTICAL);
        box.setPadding(dp(28), dp(16), dp(20), dp(16));
        sv.addView(box);
        home.addView(sv, new LinearLayout.LayoutParams(0, -1, 1f));
        android.content.res.Configuration screen = getResources().getConfiguration();
        int side = Math.min(Math.min(screen.screenHeightDp - 110, screen.screenWidthDp - 182 - 340), 420);  // (the column with the title keeps 308 dp)
        if (cover != null && side >= 140) {  // the sharp cover, as a framed sheet
            ImageView art = new ImageView(this);
            art.setScaleType(ImageView.ScaleType.CENTER_CROP);
            art.setImageBitmap(rounded(cover, 26f * cover.getWidth() / side));
            GradientDrawable shape = round(BG, 0), frame = round(0, 0x59FFFFFF);
            shape.setCornerRadius(dp(26));
            frame.setCornerRadius(dp(26));
            art.setBackground(shape);
            art.setForeground(frame);
            art.setElevation(dp(18));
            LinearLayout.LayoutParams al = new LinearLayout.LayoutParams(dp(side), dp(side));
            al.rightMargin = dp(32);
            home.addView(art, al);
            home.setClipChildren(false);
        }

        TextView title = text(rebornLook ? "Undisputed Reborn" : "UFC Undisputed 3", 30, TEXT);
        title.setSingleLine(true);
        title.setTypeface(Typeface.create("sans-serif-black", Typeface.NORMAL));
        box.addView(title);
        status = text("", 14, 0xFFE2E2E8);
        status.setPadding(0, dp(2), 0, 0);
        box.addView(status);
        specs = text("", 13, DIM);
        specs.setPadding(0, dp(2), 0, dp(14));
        box.addView(specs);

        LinearLayout quick = new LinearLayout(this);
        quick.setOrientation(LinearLayout.VERTICAL);
        if (!modPath().isEmpty()) quick.addView(tile(modSwitch(), Icon.MOD, prefs.getBoolean("mod_on", false), on -> {
            prefs.edit().putBoolean("mod_on", on).apply();
            showPage(PAGE_HOME);
        }));
        box.addView(quick);

        LinearLayout go = new LinearLayout(this);
        go.setPadding(0, dp(4), 0, 0);
        go.setOrientation(LinearLayout.VERTICAL);
        Button play;
        if (gameReady()) {
            play = playButton(20);
        } else {
            play = button(modOn() ? "ESCOLHER A PASTA DO MOD" : "ESCOLHER O JOGO", true);
            play.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
            play.setOnClickListener(v -> showPage(modOn() ? PAGE_MODS : PAGE_GAME));
        }
        go.addView(play, new LinearLayout.LayoutParams(dp(250), dp(54)));
        updateButton = button("", false);
        updateButton.setOnClickListener(v -> askUpdate());
        LinearLayout.LayoutParams ul = new LinearLayout.LayoutParams(dp(250), dp(44));
        ul.topMargin = dp(8);
        go.addView(updateButton, ul);
        box.addView(go);
        credit = credits();
        box.addView(credit);

        content.addView(home, new FrameLayout.LayoutParams(-1, -1));
        showUpdateButton();
        refreshStatus();
        play.requestFocus();
    }

    private TextView credits() {
        TextView t = text("Baseado no wwe2k14-recomp de Jarrodfeng. UFC Undisputed 3 pertence aos seus donos: use o seu próprio disco.", 10, 0xFFA2A2AC);
        t.setPadding(0, dp(12), 0, 0);
        return t;
    }

    interface OnSwitch { void set(boolean on); }

    // A quick switch of the home page: the whole tile is the switch.
    private View tile(String label, int icon, boolean on, OnSwitch set) {
        Switch sw = tint(new Switch(this));
        sw.setText(Lang.t(label));
        sw.setTextColor(TEXT);
        sw.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        sw.setGravity(Gravity.CENTER_VERTICAL);
        sw.setSwitchPadding(dp(14));
        sw.setCompoundDrawablesWithIntrinsicBounds(new Icon(icon, 0xFFD0D0D6, dp(20)), null, null, null);
        sw.setCompoundDrawablePadding(dp(10));
        sw.setPadding(dp(14), 0, dp(12), 0);
        sw.setBackground(pressable(FIELD, 16));
        sw.setChecked(on);
        sw.setOnCheckedChangeListener((b, x) -> set.set(x));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(250), dp(46));
        p.bottomMargin = dp(8);
        sw.setLayoutParams(p);
        return sw;
    }

    // What JOGAR will run at ("720p  ·  60 fps").
    private String specsLine() {
        boolean eco = prefs.getBoolean("eco_mode", false);
        String res = prefs.getString("resolution", "1");
        res = res.equals("1") || eco && (res.equals("2") || res.equals("1080")) ? "720p" : res.equals("2") ? "1440p" : res + "p";
        String s = res + "  ·  " + (eco ? "30" : prefs.getString("game_fps", "60")) + " fps";
        return eco ? s + Lang.t("  ·  Modo economia ligado") : s;
    }

    // ---------------------------------------------------------------- ARQUIVOS DO JOGO
    boolean extracted() { return new File(gameDir(), "default.xex").isFile(); }
    boolean gameReady() { return modOn() ? modReady() : gameUri() != null || gameIso() != null || new File(gameDir(), "default.xex").isFile(); }
    String gameUri() { return prefs.getString("game_uri", null); }
    File gameIso() {
        File[] l = gameDir().listFiles();
        if (l != null) for (File f : l) if (f.getName().toLowerCase(Locale.ROOT).endsWith(".iso")) return f;
        return null;
    }

    private void refreshStatus() {
        if (status == null) return;
        if (rebornLook != rebornOn()) buildUi();  // the mod was turned on or off
        String s;
        if (modOn()) s = modReady() ? Lang.f("Mod ligado: %s", modName()) : "Mod ligado, mas a pasta dele não está acessível (MODS)";
        else if (extracted()) s = "Arquivos do jogo: pasta extraída";
        else if (gameUri() != null) s = Lang.f("Arquivos do jogo: %s", prefs.getString("game_name", Lang.t("arquivo escolhido")));
        else if (gameIso() != null) s = Lang.f("Arquivos do jogo: %s (USB)", gameIso().getName());
        else s = "Escolha os arquivos do jogo para jogar";
        int dlc = dlcPacks().size() - offSet().size();
        if (!(modOn() && modKind().equals(ModFolder.REBORN)) && prefs.getBoolean("dlc", true) && dlc > 0) s = Lang.t(s) + Lang.f("  ·  DLC: %s pacote(s)", dlc);
        status.setText(Lang.t(s));
        specs.setText(specsLine());
    }

    private void pageGame() {
        section("SEU JOGO");
        String state;
        if (extracted()) state = Lang.f("Pronto: pasta do jogo extraída\nEm %s", gameDir().getAbsolutePath());
        else if (gameUri() != null) state = Lang.f("Pronto: %s\nO arquivo que você escolheu. O app mantém a permissão para lê-lo.", prefs.getString("game_name", Lang.t("arquivo")));
        else if (gameIso() != null) state = Lang.f("Pronto: %s\nImagem de disco (.iso) da pasta do USB (abaixo).", gameIso().getName());
        else state = "Nenhum arquivo do jogo ainda";
        card(state);
        note("O seu próprio UFC Undisputed 3 de Xbox 360 (o disco, sem atualização), como imagem de disco (.iso) ou a pasta extraída (com o default.xex e a pasta DAT). Nada do jogo vem com o app.\n"
                + "Um .iso escolhido aqui (XISO ou a imagem completa do disco) é extraído pelo próprio launcher para a pasta do jogo.");
        Button pick = button("ESCOLHER ARQUIVO DO JOGO (.ISO)", false);
        pick.setOnClickListener(v -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
            startActivityForResult(i, REQ_GAME);
        });
        page.addView(pick, lp());
        if (gameIso() != null && !extracted()) {
            File iso = gameIso();
            Button ex = button(Lang.f("EXTRAIR %s", iso.getName().toUpperCase(Locale.ROOT)), false);
            ex.setOnClickListener(v -> extractUsbIso(iso));
            page.addView(ex, lp());
        }
        if (gameUri() != null) {
            Button forget = button("ESQUECER O ARQUIVO ESCOLHIDO", false);
            forget.setOnClickListener(v -> {
                try { getContentResolver().releasePersistableUriPermission(Uri.parse(gameUri()), Intent.FLAG_GRANT_READ_URI_PERMISSION); } catch (Exception ignored) {}
                prefs.edit().remove("game_uri").remove("game_name").apply();
                showPage(0);
                refreshStatus();
            });
            page.addView(forget, lp());
        }
        section("OU COPIE PELO USB");
        note("Ligue o celular num PC e copie o .iso (ou o conteúdo da pasta do jogo extraída) para:");
        card(gameDir().getAbsolutePath());
        note("Um arquivo escolhido vale primeiro; sem ele, o app procura nessa pasta.");
    }

    // ---------------------------------------------------------------- GRÁFICOS
    private void pageGraphics() {
        section("ECONOMIA");
        toggle("Modo economia", "Para o celular esquentar menos e a bateria durar mais. Ligado, o jogo roda a 30 fps, sem sombras, com a tela a 60 Hz, resolução de no máximo 720p, resolução dinâmica e o filtro de texturas padrão. Estas opções abaixo ficam guardadas e voltam a valer ao desligar. Vale a partir do próximo JOGAR.", "eco_mode", false);
        note("Para aliviar ainda mais, escolha uma resolução menor (540p, por exemplo): o modo economia respeita.");
        section("RESOLUÇÃO");
        choice("Resolução", "Tamanho em que o jogo desenha; a imagem é ampliada até a tela. Abaixo de 720p fica mais leve "
                + "(540p: GPU de ~21 para ~18 ms na luta), acima fica mais nítido e bem mais pesado. 1080p = 540p desenhado em dobro.",
                "resolution", new String[] {"360p", "480p", "540p", "600p", "640p", "720p", "1080p", "1440p"},
                new String[] {"360", "480", "540", "600", "640", "1", "1080", "2"}, "1");
        section("UPSCALING");
        toggle("Upscaling SGSR", "Snapdragon Game Super Resolution: amplia a imagem até a tela com mais nitidez que um esticar simples.", "sgsr", true);
        choice("Nitidez do SGSR", "Quanto o SGSR realça as bordas. Mais alto = mais nítido, e pode serrilhar.",
                "sgsr_sharpness", new String[] {"Suave", "Padrão", "Forte", "Máxima"}, new String[] {"1.0", "default", "1.6", "2.0"}, "default");
        section("TELA");
        choice("Proporção", "Barras pretas = 16:9 do jogo com bordas nas laterais. Esticar = preenche a tela toda (deforma um pouco).",
                "aspect", new String[] {"Barras pretas", "Esticar"}, new String[] {"letterbox", "stretch"}, "letterbox");
        choice("Taxa de atualização da tela", "60 Hz = cada quadro do jogo fica o mesmo tempo na tela (mais liso; o jogo é 60 fps). "
                + "120 Hz / Automático = a tela do celular decide, pode dar tremidas.", "refresh",
                new String[] {"60 Hz", "120 Hz", "Automático"}, new String[] {"60", "120", "0"}, "60");
        toggle("Sincronia vertical (V-Sync)", "Desligada pode dar mais quadros por segundo, com cortes na imagem (tearing).", "vsync", true);
        section("JOGO");
        choice("Taxa de quadros", "60 = a do jogo. 30 = o modo 30 fps do próprio jogo, em velocidade normal (o mesmo das cinemáticas "
                + "do Xbox 360): mais estável e mais leve para a GPU e a bateria. A seleção de lutador e a criação de "
                + "lutador ficam a 60 (lá as animações só andam na velocidade certa a 60).",
                "game_fps", new String[] {"60 fps", "30 fps"}, new String[] {"60", "30"}, "60");
        choice("Sombras", "Desligadas = sem os mapas de sombra dos lutadores. Na luta a GPU gasta ~9 ms a menos por quadro (720p: ~25 -> ~16 ms) "
                + "(medido no POCO F8 Pro). Os lutadores ficam um pouco mais claros. O resto da imagem não muda.",
                "shadows", new String[] {"Ligadas", "Desligadas"}, new String[] {"on", "off"}, "off");
        section("RENDERIZADOR");
        toggle("TRUE NATIVE", "O TRUE NATIVE completo: o jogo entrega o desenho direto ao renderizador (gancho na camada D3D do jogo, como no 2K15), "
                + "sem passar pelo processador de comandos do Xbox 360. Menos trabalho de GPU e CPU.", "true_native", true);
        toggle("Resolve nativo (experimental)", "As cópias da imagem renderizada para texturas (reflexos, telões, efeitos) "
                + "saem direto da imagem da GPU para a textura, numa passada só, sem a cópia intermediária e sem recarregar a textura. "
                + "Menos trabalho para a GPU. Primeira versão: se alguma textura ficar errada, desligue.", "native_resolve", false);
        toggle("Resolução dinâmica", "Com o TRUE NATIVE: quando a GPU passa de 80% do tempo do quadro, a luta é desenhada um pouco menor (até 75% de cada lado) "
                + "e volta ao tamanho cheio quando a GPU folga. Segura o fps e a temperatura nas cenas pesadas.", "dynamic_res", true);
        section("FILTRO DE TEXTURAS");
        choice("Filtro de texturas", "Padrão = o do próprio jogo. 8x e 16x deixam o octógono e o chão mais nítidos de longe.",
                "texture_filter", new String[] {"Padrão", "8x", "16x"}, new String[] {"-1", "4", "5"}, "-1");
        section("IDIOMA");
        choice("Idioma do launcher", "Automático = português num celular em português, inglês nos outros.", Lang.PREF,
                new String[] {"Automático", "Português (Brasil)", "English"}, new String[] {"auto", "pt", "en"}, "auto");
        choice("Idioma do jogo", "Automático = o do celular, se o jogo tiver (senão inglês).", "language",
                new String[] {"Automático", "Inglês", "Francês", "Alemão", "Espanhol", "Italiano", "Português"},
                new String[] {"auto", "1", "4", "3", "5", "6", "9"}, "auto");
        section("DESEMPENHO");
        toggle("Ajustes de desempenho", "As otimizações de GPU e de envio de quadros do port do WWE 2K15 (as que não dependem do jogo). Desligue só para testar.", "perf_defaults", true);
        toggle("Dica de desempenho para a CPU", "Avisa o Android (ADPF) quais threads do jogo são pesadas e a meta de fps (30 ou 60, a que o jogo está usando), para ele subir o clock na hora certa.", "perf_hint", true);
        toggle("Mostrar FPS na tela", "Barra no topo, ao centro: FPS, uso da CPU e da GPU (%) e a RAM usada pelo jogo, durante o jogo.", "fps_overlay", false);
        toggle("Registro de desempenho (CSV)", "Grava FPS e tempo de quadro a cada segundo em Android/data/com.recomp.ufc3/files/logs/perf.csv.", "perf_csv", false);
        section("DRIVER DE VÍDEO");
        driverOptions();
        section("INÍCIO");
        toggle("Abrir direto no jogo", "O app abre o jogo sem passar por esta tela. No jogo, Voltar → \"Voltar para o launcher\" traz você de volta.", "auto_start", false);
        section("AINDA NÃO DISPONÍVEL NO UFC 3");
        note("Do launcher do 2K15 ainda faltam, porque dependem de endereços do próprio jogo que precisam ser achados no UFC 3:\n"
                + "• Profundidade de campo e densidade da plateia\n"
                + "• Controles por tela (botões com o nome da ação em cada tela)\n"
                + "• Drivers de vídeo embutidos no app (importe um .zip de driver acima: Turnip / AdrenoTools)");
    }

    // ---------------------------------------------------------------- CONTROLES NA TELA
    private void pageTouch() {
        section("MOSTRAR CONTROLES NA TELA");
        choice("Mostrar", "Automático = somem enquanto um controle físico estiver conectado.", "touch_mode",
                new String[] {"Automático", "Sempre", "Desligado"}, new String[] {"0", "1", "2"}, "0");
        note("Um controle de Xbox desenhado sobre o jogo: analógicos, direcional, A B X Y, bumpers, gatilhos, clique dos analógicos e Start / Back no alto.");
        section("APARÊNCIA");
        choice("Skin dos botões", "Octógono UFC = botões em octógono com um ícone de MMA para cada golpe. Com o Undisputed Reborn ligado, eles ficam dourados. Minha imagem = o arquivo skin.png "
                + "(1280 x 2560, no formato das outras skins) na pasta Android/data/com.recomp.ufc3/files. Vale com \"Botões por tela\" ligado.",
                "touch_skin", new String[] {"Clássica", "Octógono UFC", "Minha imagem"}, new String[] {"classica", "octogono", "minha"}, "octogono");
        slider("Tamanho", "touch_size", 50, 150, 100);
        slider("Opacidade", "touch_opacity", 20, 100, 70);
        toggle("Vibrar ao tocar", "Uma vibração curta a cada botão.", "touch_vibrate", true);
        toggle("Botões por tela", "Cada tela mostra só os botões que usa, com ícones próprios: luta, menus, pausa, "
                + "cinemáticas, seleção de lutador e criação de lutador. Desligado = todos os botões sempre.",
                "touch_context", true);
        toggle("Gestos na luta", "Golpes: toque = golpe, arrastar para baixo = golpe técnico, arrastar para cima = altura. "
                + "Um botão DEFESA: segurar = defesa alta, arrastar para baixo = defesa baixa. Técnico, defesa baixa e direcional "
                + "saem da tela (voltam com OCULTAR em Mover os controles). Desligado = os botões de antes.",
                "touch_fight_gestures", true);
        section("POSIÇÕES");
        boolean own = rebornOn();
        if (own) note("Você está arrumando os botões do Undisputed Reborn. Os do jogo original não mudam. Enquanto você não salvar botões para o Reborn, ele usa os do original.");
        Button move = button("MOVER OS CONTROLES", false);
        move.setOnClickListener(v -> {
            Intent i = new Intent(this, TouchEditActivity.class);
            i.putExtra(TouchEditActivity.EXTRA_LOOK, new int[] {prefs.getInt("touch_size", 100), prefs.getInt("touch_opacity", 70)});
            startActivity(i);
        });
        page.addView(move, lp());
        Button reset = button("PÔR OS CONTROLES DE VOLTA", false);
        reset.setOnClickListener(v -> {
            toast(TouchOverlay.resetLayout(this, own) ? "Controles de volta aos lugares padrão" : "Não deu para mudar os controles");
        });
        page.addView(reset, lp());
        if (own) {
            Button same = button("USAR OS BOTÕES DO JOGO ORIGINAL", false);
            same.setOnClickListener(v -> {
                File f = TouchOverlay.layoutFile(this, true);
                toast(!f.isFile() || f.delete() ? "O Reborn agora usa os botões do jogo original" : "Não deu para mudar os controles");
            });
            page.addView(same, lp());
        }
        note("Arraste um controle para onde o polegar quer (A B X Y andam juntos); toque num controle e deslize a barra acima dele para mudar o tamanho. No jogo: Voltar → Mover controles faz o mesmo.");
    }

    // ---------------------------------------------------------------- DLC
    List<File> dlcPacks() {
        List<File> out = new ArrayList<>();
        File[] l = dlcDir().listFiles();
        if (l != null) for (File f : l) if (f.isFile() && !f.getName().endsWith(".part")) out.add(f);
        out.sort((a, c) -> a.getName().compareTo(c.getName()));
        return out;
    }
    Set<String> offSet() {
        Set<String> s = new HashSet<>();
        for (String n : prefs.getString("dlc_off", "").split(",")) if (!n.isEmpty()) s.add(n);
        return s;
    }

    private void pageDlc() {
        section("CONTEÚDO PARA DOWNLOAD");
        toggle("Usar DLC", "Os pacotes abaixo carregam com o jogo. Na primeira vez que um pacote entra, o jogo demora um pouco mais para abrir (ele é desempacotado uma vez).", "dlc", true);
        Button add = button("ADICIONAR ARQUIVOS DE DLC", false);
        add.setOnClickListener(v -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                    .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            startActivityForResult(i, REQ_DLC);
        });
        page.addView(add, lp());
        note("Escolha os pacotes como estão no HD do console (copiados com o FATXplorer, por exemplo: os arquivos da pasta Content\\0000000000000000\\5451087D\\00000002).");
        note("Ou copie pelo USB para essa pasta e toque em PROCURAR DE NOVO:");
        card(dlcDir().getAbsolutePath());
        Button rescan = button("PROCURAR DE NOVO", false);
        rescan.setOnClickListener(v -> showPage(3));
        page.addView(rescan, lp());
        section("PACOTES");
        List<File> packs = dlcPacks();
        if (packs.isEmpty()) note("Nenhum pacote ainda.");
        Set<String> off = offSet();
        for (File f : packs) {
            String name = StfsName.read(f);
            LinearLayout row = cardBox();
            TextView t = text((name != null ? name : f.getName()) + "\n" + String.format(Locale.ROOT, "%.1f MB", f.length() / 1048576.0) + "  ·  " + f.getName(), 13, TEXT);
            row.addView(t);
            LinearLayout line = new LinearLayout(this);
            Switch sw = tint(new Switch(this));
            sw.setText(Lang.t("Ligado"));
            sw.setTextColor(TEXT);
            sw.setChecked(!off.contains(f.getName()));
            sw.setOnCheckedChangeListener((b, on) -> {
                Set<String> s = offSet();
                if (on) s.remove(f.getName()); else s.add(f.getName());
                prefs.edit().putString("dlc_off", TextUtils.join(",", s)).apply();
                refreshStatus();
            });
            line.addView(sw, new LinearLayout.LayoutParams(0, -2, 1f));
            Button rm = button("REMOVER", false);
            rm.setOnClickListener(v -> {
                f.delete();
                toast("Pacote removido");
                showPage(3);
                refreshStatus();
            });
            line.addView(rm);
            row.addView(line);
            page.addView(row);
        }
    }

    // ---------------------------------------------------------------- SAVES
    private void pageSaves() {
        section("SEU SAVE");
        int[] n = new int[1];
        long size = SaveZip.size(userDir(), n);
        card(n[0] == 0 ? "Nenhum save ainda (o jogo cria um na primeira vez que salva)."
                : Lang.f("%s arquivos, %s", n[0], String.format(Locale.ROOT, "%.1f MB", size / 1048576.0)));
        Button exp = button("EXPORTAR SAVE (.ZIP)", false);
        exp.setOnClickListener(v -> {
            if (n[0] == 0) { toast("Nenhum save para exportar"); return; }
            String name = "ufc3-save-" + new SimpleDateFormat("yyyyMMdd-HHmm", Locale.ROOT).format(new Date()) + ".zip";
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                    .setType("application/zip").putExtra(Intent.EXTRA_TITLE, name), REQ_EXPORT);
        });
        page.addView(exp, lp());
        Button imp = button("IMPORTAR SAVE (.ZIP)", false);
        imp.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), REQ_IMPORT));
        page.addView(imp, lp());
        note("Importar troca o save atual; o antigo fica ao lado como cópia de segurança (user.before_import).");
        section("CÓPIAS ANTES DO JOGAR");
        File[] snaps = SaveZip.snapshots(snapDir());
        if (snaps.length == 0) note("Nenhuma ainda: uma cópia do save é guardada a cada JOGAR quando ele mudou (duas cópias, no máximo 64 MB).");
        for (int i = 0; i < snaps.length; i++) {
            final int idx = i;
            File s = snaps[i];
            LinearLayout row = cardBox();
            row.addView(text(Lang.f(i == 0 ? "Cópia %s (a mais nova)" : "Cópia %s", i + 1) + "\n"
                    + new SimpleDateFormat("dd/MM/yyyy HH:mm", Locale.ROOT).format(new Date(s.lastModified())), 13, TEXT));
            Button r = button("RESTAURAR ESTA CÓPIA", false);
            r.setOnClickListener(v -> {
                if (confirmSnapshot != idx) {
                    confirmSnapshot = idx;
                    r.setText(Lang.f("TOQUE DE NOVO PARA RESTAURAR A CÓPIA %s", idx + 1));
                    return;
                }
                runJob("Restaurando...", () -> {
                    SaveZip.restoreSnapshot(s, userDir());
                    return "Cópia restaurada";
                }, () -> showPage(4));
            });
            row.addView(r, lp());
            page.addView(row);
        }
        note("Restaurar guarda o save atual ao lado como user.before_restore.");
    }

    // ---------------------------------------------------------------- MODS (ModFolder.java, src/mod_image.cpp)
    private boolean modBuilt() { return new File(getApplicationInfo().nativeLibraryDir, "lib" + ModFolder.LIBRARY + ".so").isFile(); }
    private String modPath() { return prefs.getString("mod_path", ""); }
    private String modKind() { return prefs.getString("mod_kind", ModFolder.REBORN); }
    private String modName() { return ModFolder.describe(prefs.getString("mod_name", ModFolder.VERSION), prefs.getInt("mod_files", 0)); }
    private String modSwitch() { return modKind().equals(ModFolder.REBORN) ? "Undisputed Reborn" : "Jogar com o mod"; }
    private boolean rebornOn() { return modOn() && modKind().equals(ModFolder.REBORN); }
    boolean modOn() { return prefs.getBoolean("mod_on", false) && !modPath().isEmpty() && (modBuilt() || !modKind().equals(ModFolder.REBORN)); }
    private boolean modReady() { return ModFolder.ready(modKind(), modPath(), extracted() ? gameDir() : null); }
    private File modView() { return new File(getFilesDir(), "mod_view"); }  // links need the app's internal storage

    // The game reads the mod by path, so a folder outside the app's own needs the "all files" access.
    private boolean storageAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(android.Manifest.permission.READ_EXTERNAL_STORAGE) == android.content.pm.PackageManager.PERMISSION_GRANTED;
    }
    private void askStorageAccess() {
        if (Build.VERSION.SDK_INT < 30) {
            requestPermissions(new String[] {android.Manifest.permission.READ_EXTERNAL_STORAGE}, REQ_MOD);
            return;
        }
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(Lang.t("Permitir acesso à pasta do mod"))
                .setMessage(Lang.t("Para ler os arquivos do mod direto da pasta, sem copiar 28 GB, o Android exige o \"acesso a todos os arquivos\". "
                        + "Ligue a chave na próxima tela e volte. O app só lê a pasta escolhida."))
                .setPositiveButton(Lang.t("ABRIR"), (d, w) -> {
                    Uri pkg = Uri.parse("package:" + getPackageName());
                    try { startActivity(new Intent(android.provider.Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, pkg)); }
                    catch (Exception e) { startActivity(new Intent(android.provider.Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)); }
                })
                .setNegativeButton(Lang.t("Agora não"), (d, w) -> prefs.edit().remove("mod_pending").apply())
                .show();
    }

    private void checkMod(File chosen) {
        prefs.edit().remove("mod_pending").apply();
        runJob("Conferindo o mod...", () -> {
            ModFolder m = ModFolder.open(chosen, extracted() ? gameDir() : null);
            if (m.kind.equals(ModFolder.REBORN) && !modBuilt())
                throw new java.io.IOException(Lang.f("Este APK foi montado sem o código do %s", ModFolder.VERSION));
            prefs.edit().putString("mod_path", m.dir.getAbsolutePath()).putString("mod_kind", m.kind).putString("mod_name", m.name()).putInt("mod_files", m.replaced)
                    .putBoolean("mod_on", true).apply();
            return Lang.f("%s: pronto e ligado", m.describe());
        }, () -> { showPage(PAGE_MODS); refreshStatus(); });
    }

    private void pageMods() {
        section("MOD ESCOLHIDO");
        boolean have = !modPath().isEmpty();
        card(!have ? "Nenhuma pasta escolhida"
                : Lang.t(modReady() ? (modOn() ? "Ligado: o JOGAR abre o mod" : "Desligado: o JOGAR abre o jogo original") : "A pasta não está acessível") + "\n" + modName() + "\n" + modPath());
        if (have) {
            LinearLayout row = cardBox();
            Switch sw = tint(new Switch(this));
            sw.setText(Lang.t(modSwitch()));
            sw.setTextColor(TEXT);
            sw.setChecked(prefs.getBoolean("mod_on", false));
            sw.setOnCheckedChangeListener((b, on) -> {
                prefs.edit().putBoolean("mod_on", on).apply();
                showPage(PAGE_MODS);
                refreshStatus();
            });
            row.addView(sw);
            page.addView(row);
            if (!modKind().equals(ModFolder.REBORN))
                toggle("Usar os saves do jogo original", "Desligado, o mod tem saves próprios. Ligue só se o mod não mexe em lutadores nem na carreira (texturas, músicas, menus).",
                        "mod_share_saves", false);
        }
        Button pick = button(have ? "ESCOLHER OUTRA PASTA" : "ESCOLHER A PASTA DO MOD", !have);
        pick.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), REQ_MOD));
        page.addView(pick, lp());
        note("Basta a pasta do mod: copie para o celular e escolha ela aqui. O app descobre o tipo e liga. Nada é copiado nem alterado, e o jogo original continua como está.");
        note(Lang.f(modBuilt() ? "• %s (pasta com o default.xex e a DAT, ~28 GB): não precisa do jogo original.\n" : "• %s: este APK foi montado sem o código dele.\n", ModFolder.VERSION)
                + Lang.t("• Jogo modificado, com o default.xex original: a pasta inteira.\n"
                + "• Só os arquivos trocados (uma pasta DAT ou o que vai dentro dela): precisa do seu jogo extraído em Jogo.\n"
                + "Outros mods que mudam o default.xex não funcionam: o código deles precisa ser recompilado no PC."));
        note("Textos que o mod só mudou em inglês (nomes de lutadores, por exemplo) aparecem também no idioma escolhido para o jogo, no texto do mod.");
        note(Lang.f("O %s tem saves próprios e não usa os pacotes de DLC. Só funciona offline. Nada do mod vem com o app: use a sua cópia, dos autores dele.", ModFolder.VERSION));
        section("OU COPIE PELO USB");
        note("Copie a pasta do mod para dentro desta e toque em PROCURAR (assim não precisa de permissão):");
        card(modsDir().getAbsolutePath());
        Button scan = button("PROCURAR", false);
        scan.setOnClickListener(v -> checkMod(modsDir()));
        page.addView(scan, lp());
        if (have) {
            Button forget = button("ESQUECER ESTA PASTA", false);
            forget.setOnClickListener(v -> {
                prefs.edit().remove("mod_path").remove("mod_on").remove("mod_kind").remove("mod_name").remove("mod_files").apply();
                showPage(PAGE_MODS);
                refreshStatus();
            });
            page.addView(forget, lp());
        }
    }

    // ---------------------------------------------------------------- JOGAR
    private void play() {
        if (modOn() && !modReady()) {
            toast("A pasta do mod não está acessível: escolha de novo ou desligue o mod");
            showPage(PAGE_MODS);
            return;
        }
        if (!gameReady()) {
            toast("Escolha os arquivos do jogo primeiro (Jogo)");
            showPage(0);
            return;
        }
        if (busy) { toast("Espere a cópia terminar"); return; }
        List<String> args = new ArrayList<>();
        final boolean mod = modOn(), reborn = mod && modKind().equals(ModFolder.REBORN), files = mod && modKind().equals(ModFolder.FILES);
        String uri = mod ? null : gameUri();
        if (mod) args.add("--game_data_root=" + (files ? modView().getAbsolutePath() : modPath()));
        else if (extracted()) args.add("--game_data_root=" + gameDir().getAbsolutePath());
        else if (uri != null) args.add("--game_data_root=@GAME_FD@");
        else if (gameIso() != null) args.add("--game_data_root=" + gameIso().getAbsolutePath());
        else args.add("--game_data_root=" + gameDir().getAbsolutePath());
        if (mod && !reborn) {  // the original's code on a mod's files
            args.add("--ufc3_mod_files=true");
            if (extracted()) args.add("--ufc3_mod_original=" + gameDir().getAbsolutePath());
            args.add("--ufc3_save_folder=" + userDir().getName());
        }
        // Battery saver: over the player's options, which stay as they are. Only settings the page offers one by one.
        final boolean eco = prefs.getBoolean("eco_mode", false);
        String res = prefs.getString("resolution", "1");
        if (eco && (res.equals("1080") || res.equals("2"))) res = "1";
        int renderHeight = res.equals("1080") ? 540 : res.equals("360") || res.equals("480") || res.equals("540") || res.equals("600") || res.equals("640") ? Integer.parseInt(res) : 0;
        args.add("--resolution_scale=" + (res.equals("2") || res.equals("1080") ? "2" : "1"));
        if (renderHeight > 0) args.add("--ufc3_render_height=" + renderHeight);
        args.add("--present_effect=" + (prefs.getBoolean("sgsr", true) ? "sgsr" : "bilinear"));
        String sharp = prefs.getString("sgsr_sharpness", "default");
        if (!sharp.equals("default")) args.add("--present_sgsr_edge_sharpness=" + sharp);
        args.add("--present_letterbox=" + !prefs.getString("aspect", "letterbox").equals("stretch"));
        args.add("--vsync=" + (eco || prefs.getBoolean("vsync", true)));
        args.add("--ufc3_fps=" + (eco ? "30" : prefs.getString("game_fps", "60")));
        if (eco || prefs.getString("shadows", "off").equals("off")) args.add("--ufc3_shadows=false");
        if (prefs.getBoolean("true_native", true)) args.add("--ufc3_true_native=true");
        if (eco || prefs.getBoolean("dynamic_res", true)) args.add("--ufc3_dynamic_res=true");
        if (prefs.getBoolean("native_resolve", false)) args.add("--vulkan_native_resolve=2");
        if (!prefs.getBoolean("perf_hint", true)) args.add("--ufc3_perf_hint=false");
        boolean fps = prefs.getBoolean("fps_overlay", false);
        if (fps) args.add("--ufc3_fps_stats=true");
        if (prefs.getBoolean("perf_csv", false)) {
            File logs = new File(getExternalFilesDir(null), "logs");
            logs.mkdirs();
            args.add("--perf_log_csv=" + new File(logs, "perf.csv").getAbsolutePath());
        }
        // Warnings and errors only: the [info] measurements were ~10 KB/s of writing in a fight. extra_args can ask for them (the last one counts).
        args.add("--log_level=warn");
        args.add("--ufc3_nf_log_s=0");
        // Hidden (adb / run-as only): extra flags for diagnosis, space-separated.
        for (String x : prefs.getString("extra_args", "").trim().split(" +")) if (x.startsWith("--")) args.add(x);
        String drv = prefs.getString("driver", "");
        File drvDir = new File(driversDir(), drv);
        String drvLib = drv.isEmpty() ? "" : driverLibrary(drvDir);
        if (!drvLib.isEmpty()) {
            args.add("--ufc3_android_driver=" + drvLib);
            args.add("--ufc3_android_driver_dir=" + drvDir.getAbsolutePath() + "/");
            args.add("--ufc3_android_lib_dir=" + getApplicationInfo().nativeLibraryDir + "/");
            args.add("--ufc3_android_tmp_dir=" + getCacheDir().getAbsolutePath() + "/");
            noteDriverWorked();  // the previous game's trial, with the launcher still open
            prefs.edit().putString("driver_tried", driverMark(drv)).apply();
            try { trialFile().createNewFile(); } catch (Exception e) { Log.w(TAG, "trial: " + e); }
            args.add("--ufc3_driver_trial=" + trialFile().getAbsolutePath());
        }
        String af = eco ? "-1" : prefs.getString("texture_filter", "-1");
        if (!af.equals("-1")) args.add("--anisotropic_override=" + af);
        String lang = prefs.getString("language", "auto");
        if (lang.equals("auto")) lang = autoLanguage();
        args.add("--user_language=" + lang);
        if (!prefs.getBoolean("perf_defaults", true)) args.add("--ufc3_perf_defaults=false");
        args.add("--ufc3_dlc=" + (!reborn && prefs.getBoolean("dlc", true)));  // the mod has its own roster
        args.add("--ufc3_dlc_dir=" + dlcDir().getAbsolutePath());
        String off = prefs.getString("dlc_off", "");
        if (!off.isEmpty()) args.add("--ufc3_dlc_off=" + off);

        int[] touch = {Integer.parseInt(prefs.getString("touch_mode", "0")), prefs.getInt("touch_size", 100),
                prefs.getInt("touch_opacity", 70), prefs.getBoolean("touch_vibrate", true) ? 1 : 0};
        // A copy of the save before the game can change it (when it changed since the last copy).
        final boolean[] ready = {false};
        final File gameRoot = gameDir(), modRoot = new File(modPath()), view = modView();
        runJob(files ? "Juntando o mod ao jogo..." : null, () -> {
            if (files) ModFolder.view(gameRoot, modRoot, view);
            ready[0] = true;  // (a save copy that fails does not stop the game)
            SaveZip.snapshotIfChanged(userDir(), snapDir(), prefs);
            return null;
        }, () -> {
            if (!ready[0]) return;
            Intent i = new Intent(this, GameActivity.class)
                    .putExtra(EXTRA_ARGS, args.toArray(new String[0]))
                    .putExtra(EXTRA_TOUCH, touch).putExtra(EXTRA_FPS, fps).putExtra(EXTRA_MOD, reborn)
                    .putExtra(EXTRA_REFRESH, eco ? 60 : Integer.parseInt(prefs.getString("refresh", "60")));
            if (uri != null) i.putExtra(EXTRA_GAME_URI, uri);
            Log.i(TAG, "jogar: " + args);
            startActivity(i);
        });
    }

    // The phone's language when UFC 3 has it (XLanguage ids), English otherwise.
    private static String autoLanguage() {
        switch (Locale.getDefault().getLanguage()) {
            case "fr": return "4";
            case "de": return "3";
            case "es": return "5";
            case "it": return "6";
            case "pt": return "9";
            default: return "1";
        }
    }

    // ---------------------------------------------------------------- results
    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (res != RESULT_OK || data == null) return;
        ContentResolver cr = getContentResolver();
        if (req == REQ_GAME && data.getData() != null) {
            Uri u = data.getData();
            try {
                cr.takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (Exception e) {
                Log.w(TAG, "sem permissao duradoura para " + u + ": " + e);
            }
            String name = displayName(u);
            prefs.edit().putString("game_uri", u.toString()).putString("game_name", name).apply();
            showPage(0);
            refreshStatus();
            extractIso(name, () -> getContentResolver().openFileDescriptor(u, "r"), () -> {
                // the folder is used from now on: the chosen file is no longer needed
                try { getContentResolver().releasePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION); } catch (Exception ignored) {}
                prefs.edit().remove("game_uri").remove("game_name").apply();
            });
        } else if (req == REQ_MOD && data.getData() != null) {
            File dir = ModFolder.fromTree(data.getData());
            if (dir == null) { toast("Escolha uma pasta do armazenamento do celular ou do cartão SD"); return; }
            prefs.edit().putString("mod_pending", dir.getAbsolutePath()).apply();
            if (storageAccess()) checkMod(dir);
            else askStorageAccess();
        } else if (req == REQ_DLC) {
            List<Uri> uris = new ArrayList<>();
            if (data.getClipData() != null) for (int i = 0; i < data.getClipData().getItemCount(); i++) uris.add(data.getClipData().getItemAt(i).getUri());
            else if (data.getData() != null) uris.add(data.getData());
            runJob(Lang.f("Copiando %s pacote(s)...", uris.size()), () -> {
                for (Uri u : uris) {
                    String n = displayName(u).replaceAll("[\\\\/:*?\"<>|]", "_");
                    File part = new File(dlcDir(), n + ".part");
                    try (InputStream in = cr.openInputStream(u); OutputStream out = new FileOutputStream(part)) {
                        SaveZip.copy(in, out);
                    }
                    File dst = new File(dlcDir(), n);
                    dst.delete();
                    if (!part.renameTo(dst)) throw new java.io.IOException(Lang.f("não deu para criar %s", dst));
                }
                return Lang.f("%s pacote(s) adicionado(s)", uris.size());
            }, () -> { showPage(3); refreshStatus(); });
        } else if (req == REQ_EXPORT && data.getData() != null) {
            Uri u = data.getData();
            runJob("Exportando o save...", () -> {
                int n;
                try (OutputStream out = cr.openOutputStream(u)) { n = SaveZip.zip(userDir(), out); }
                return Lang.f("Save exportado (%s arquivos)", n);
            }, null);
        } else if (req == REQ_DRIVER && data.getData() != null) {
            Uri u = data.getData();
            String name = displayName(u);
            runJob("Importando o driver...", () -> {
                DriverImport.Result r;
                try (InputStream in = cr.openInputStream(u)) { r = DriverImport.run(in, name, driversDir()); }
                if (!r.ok) throw new java.io.IOException(r.message);
                prefs.edit().putString("driver", r.folder).remove("driver_ok").remove("driver_tried").apply();
                return r.message;
            }, () -> showPage(1));
        } else if (req == REQ_IMPORT && data.getData() != null) {
            Uri u = data.getData();
            runJob("Importando o save...", () -> {
                int n;
                try (InputStream in = cr.openInputStream(u)) { n = SaveZip.importZip(in, userDir()); }
                return Lang.f("Save importado (%s arquivos)", n);
            }, () -> showPage(4));
        }
    }

    // ---------------------------------------------------------------- drivers (DriverImport.java, src/android_driver.cpp)
    // Imported drivers live in the app's internal storage (files/drivers/<folder>/): the external folder is noexec.
    private File driversDir() { return new File(getFilesDir(), "drivers"); }
    private File trialFile() { return new File(getFilesDir(), "driver_trial"); }

    // The driver on this version of the system (an update may break a driver that worked).
    private static String driverMark(String driver) { return driver + "|" + Build.FINGERPRINT; }

    // The last game started with an imported driver removed its trial file (600 frames shown): that driver works here.
    private void noteDriverWorked() {
        String tried = prefs.getString("driver_tried", "");
        if (tried.isEmpty() || trialFile().exists()) return;
        prefs.edit().putString("driver_ok", tried).remove("driver_tried").apply();
    }

    private String driverInfo(File dir) {
        try { return new String(java.nio.file.Files.readAllBytes(new File(dir, DriverImport.INFO).toPath()), java.nio.charset.StandardCharsets.UTF_8); }
        catch (Exception e) { return ""; }
    }
    private String driverName(File dir) {
        String n = DriverImport.field(driverInfo(dir), "name");
        return n.isEmpty() ? dir.getName() : n;
    }
    private String driverLibrary(File dir) {
        String l = DriverImport.field(driverInfo(dir), "library");
        return !l.isEmpty() && new File(dir, l).isFile() ? l : "";
    }

    private void driverOptions() {
        List<String> names = new ArrayList<>(), values = new ArrayList<>();
        names.add("Do celular");
        values.add("");
        File[] ds = driversDir().listFiles();
        if (ds != null) {
            java.util.Arrays.sort(ds);
            for (File d : ds)
                if (d.isDirectory() && !d.getName().startsWith(".") && !driverLibrary(d).isEmpty()) {
                    String v = DriverImport.field(driverInfo(d), "version");
                    names.add(driverName(d) + (v.isEmpty() ? "" : " " + v));
                    values.add(d.getName());
                }
        }
        String cur = prefs.getString("driver", "");
        if (!values.contains(cur)) { prefs.edit().putString("driver", "").apply(); cur = ""; }
        choice("Driver de vídeo", "Do celular = o driver Adreno do sistema. Um driver importado (Turnip/Mesa, pacotes do AdrenoTools) "
                + "pode render mais ou corrigir gráficos. Se o jogo fechar com ele, o launcher volta sozinho para o do celular.",
                "driver", names.toArray(new String[0]), values.toArray(new String[0]), "");
        Button imp = button("IMPORTAR DRIVER (.ZIP OU .SO)", false);
        imp.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), REQ_DRIVER));
        page.addView(imp, lp());
        if (values.size() > 1) {
            Button rm = button("APAGAR O DRIVER ESCOLHIDO", false);
            rm.setOnClickListener(v -> {
                String d = prefs.getString("driver", "");
                if (d.isEmpty()) { toast("Escolha acima o driver importado que quer apagar"); return; }
                DriverImport.deleteTree(new File(driversDir(), d));
                prefs.edit().putString("driver", "").apply();
                toast("Driver apagado");
                showPage(1);
            });
            page.addView(rm, lp());
        }
    }

    private String displayName(Uri u) {
        try (Cursor c = getContentResolver().query(u, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) return c.getString(0);
        } catch (Exception ignored) {}
        String s = u.getLastPathSegment();
        return s != null ? s : Lang.t("arquivo");
    }

    // ---------------------------------------------------------------- background jobs
    // ---------------------------------------------------------------- .iso -> pasta do jogo (IsoExtract)
    interface FdSource { ParcelFileDescriptor open() throws Exception; }

    private void extractUsbIso(File iso) {
        extractIso(iso.getName(), () -> ParcelFileDescriptor.open(iso, ParcelFileDescriptor.MODE_READ_ONLY), () -> ui.post(() ->
                new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setTitle(Lang.f("Apagar %s?", iso.getName()))
                        .setMessage(Lang.f("O jogo já está extraído e roda da pasta. O .iso não é mais necessário e ocupa %s.",
                                String.format(Locale.ROOT, "%.1f GB", iso.length() / 1073741824.0)))
                        .setPositiveButton(Lang.t("APAGAR"), (d, w) -> { iso.delete(); showPage(0); refreshStatus(); })
                        .setNegativeButton(Lang.t("Manter"), null)
                        .show()));
    }

    // Reads the image's Xbox 360 file system and writes the files into game/ (default.xex, DAT/...). Not an Xbox image:
    // left as it was (the game opens the file itself, as before). onDone runs on the worker after a full extraction.
    private void extractIso(String name, FdSource src, Runnable onDone) {
        if (busy) { toast("Espere a cópia anterior terminar"); return; }
        busy = true;
        AtomicBoolean cancel = new AtomicBoolean();
        TextView msg = text(Lang.f("Lendo %s...", name), 14, TEXT);
        msg.setPadding(dp(20), dp(12), dp(20), dp(4));
        android.widget.ProgressBar bar = new android.widget.ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.addView(msg);
        LinearLayout.LayoutParams bl = new LinearLayout.LayoutParams(-1, -2);
        bl.setMargins(dp(20), dp(4), dp(20), dp(12));
        box.addView(bar, bl);
        AlertDialog dlg = new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(Lang.t("Extraindo o jogo")).setView(box).setCancelable(false)
                .setNegativeButton(Lang.t("CANCELAR"), null).create();
        dlg.show();
        dlg.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener(v -> { cancel.set(true); msg.setText(Lang.t("Cancelando...")); });
        worker.execute(() -> {
            String result;
            long[] lastUi = {0};
            try (ParcelFileDescriptor pfd = src.open(); FileInputStream in = new FileInputStream(pfd.getFileDescriptor());
                 FileChannel ch = in.getChannel()) {
                IsoExtract iso = new IsoExtract(ch);
                if (!iso.open()) {
                    result = Lang.f("%s não é uma imagem de Xbox 360 reconhecida; o jogo vai tentar abri-lo assim mesmo.", name);
                } else if (!iso.has("default.xex")) {
                    result = Lang.f("%s não tem o default.xex: não parece ser o disco do jogo.", name);
                } else {
                    long total = iso.totalBytes(), free = gameDir().getUsableSpace();
                    if (free < total + (200L << 20))
                        throw new java.io.IOException(String.format(Locale.ROOT, Lang.t("espaço insuficiente: precisa de %.1f GB, livre %.1f GB"),
                                total / 1073741824.0, free / 1073741824.0));
                    iso.extractTo(gameDir(), (done, all, file) -> {
                        long now = System.nanoTime();
                        if (now - lastUi[0] < 250_000_000L && done < all) return;
                        lastUi[0] = now;
                        ui.post(() -> {
                            if (cancel.get()) return;
                            bar.setProgress(all > 0 ? (int) (done * 1000 / all) : 0);
                            msg.setText(String.format(Locale.ROOT, Lang.t("%d%%  (%.1f de %.1f GB)\n%s"), all > 0 ? done * 100 / all : 0,
                                    done / 1073741824.0, all / 1073741824.0, file));
                        });
                    }, cancel);
                    if (onDone != null) onDone.run();
                    result = Lang.f("Jogo extraído: %s arquivos", iso.fileCount());
                }
            } catch (IsoExtract.Cancelled e) {
                IsoExtract.deleteTree(new File(gameDir(), ".extracting"));
                result = "Extração cancelada";
            } catch (Exception e) {
                Log.e(TAG, "extracao falhou", e);
                IsoExtract.deleteTree(new File(gameDir(), ".extracting"));
                result = Lang.f("Falhou: %s", e.getMessage());
            }
            final String m = result;
            ui.post(() -> {
                busy = false;
                dlg.dismiss();
                toast(m);
                showPage(0);
                refreshStatus();
            });
        });
    }

    // ---------------------------------------------------------------- ATUALIZAÇÃO (Updater)
    private void pageUpdate() {
        section("VERSÃO");
        card(Lang.f("Instalada: %s", Updater.installed(this)));
        Button b = button("PROCURAR ATUALIZAÇÃO", true);
        b.setOnClickListener(v -> askUpdate());
        page.addView(b, lp());
        toggle("Avisar quando houver versão nova", "Ao abrir, o launcher pergunta ao GitHub qual é a última versão e mostra as novidades. Nada do celular é enviado.", "update_check", true);
        note("O app baixa a versão nova do GitHub, confere o arquivo e abre o instalador do Android. Os saves e as opções continuam. "
                + "Na primeira vez o Android pede para permitir a instalação por este app.");
    }

    private void showUpdateButton() {
        paintMenu();
        if (updateButton == null) return;
        String v = prefs.getString("update_version", "");
        boolean on = !v.isEmpty() && prefs.getBoolean("update_check", true) && Updater.newer(v, Updater.installed(this));
        updateButton.setVisibility(on ? View.VISIBLE : View.GONE);
        credit.setVisibility(on ? View.GONE : View.VISIBLE);  // (one screen, no scrolling; it is on the other pages too)
        if (on) updateButton.setText(Lang.f("ATUALIZAR PARA A v%s", v));
    }

    // Quiet: no connection = nothing shown, asked again at the next start. Its own thread: the worker may be copying a game.
    private void autoCheckUpdate() {
        if (!prefs.getBoolean("update_check", true)) return;
        long now = System.currentTimeMillis(), last = prefs.getLong("update_last", 0);
        if (now >= last && now - last < 60_000L) return;
        new Thread(() -> {
            try {
                Updater.Release r = Updater.latest();
                prefs.edit().putString("update_version", r.version).putLong("update_last", now).apply();
                ui.post(() -> {
                    if (isDestroyed()) return;
                    showUpdateButton();
                    updateFound = r;
                    offerFoundUpdate();
                });
            } catch (Exception e) {
                Log.i(TAG, "update check: " + e);
            }
        }, "update check").start();
    }

    // The window with the news, by itself: only over the launcher (not the game, another window or a copy), and after
    // "Agora não" the same version waits a day; the button stays on the screen.
    private void offerFoundUpdate() {
        Updater.Release r = updateFound;
        if (r == null || busy || isFinishing() || !hasWindowFocus()) return;
        updateFound = null;
        if (!prefs.getBoolean("update_check", true) || !Updater.newer(r.version, Updater.installed(this))) return;
        long now = System.currentTimeMillis(), shown = prefs.getLong("update_shown", 0);
        if (r.version.equals(prefs.getString("update_shown_version", "")) && now >= shown && now - shown < 24L * 3600 * 1000) return;
        offerUpdate(r);
    }

    private void offerUpdate(Updater.Release r) {
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(Lang.f("Atualizar para a v%s?", r.version))
                .setMessage(r.news + "\n\n" + String.format(Locale.ROOT, Lang.t("Download de %d MB. Se o jogo estiver aberto, ele fecha na instalação."), Math.round(r.size / 1048576.0)))
                .setPositiveButton(Lang.t("ATUALIZAR"), (d, w) -> downloadUpdate(r))
                .setNegativeButton(Lang.t("Agora não"), (d, w) -> prefs.edit().putString("update_shown_version", r.version)
                        .putLong("update_shown", System.currentTimeMillis()).apply())
                .show();
    }

    private void askUpdate() {
        Updater.Release[] got = {null};
        runJob("Procurando atualização...", () -> {
            got[0] = Updater.latest();
            prefs.edit().putString("update_version", got[0].version).putLong("update_last", System.currentTimeMillis()).apply();
            return Updater.newer(got[0].version, Updater.installed(this)) ? null : Lang.f("Você já tem a última versão (%s)", Updater.installed(this));
        }, () -> {
            if (isDestroyed()) return;
            showUpdateButton();
            Updater.Release r = got[0];
            if (r == null || !Updater.newer(r.version, Updater.installed(this))) return;
            updateFound = null;
            offerUpdate(r);
        });
    }

    private void downloadUpdate(Updater.Release r) {
        if (busy) { toast("Espere a cópia anterior terminar"); return; }
        busy = true;
        AtomicBoolean cancel = new AtomicBoolean();
        TextView msg = text("Baixando...", 14, TEXT);
        msg.setPadding(dp(20), dp(12), dp(20), dp(4));
        android.widget.ProgressBar bar = new android.widget.ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.addView(msg);
        LinearLayout.LayoutParams bl = new LinearLayout.LayoutParams(-1, -2);
        bl.setMargins(dp(20), dp(4), dp(20), dp(12));
        box.addView(bar, bl);
        AlertDialog dlg = new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(Lang.f("Atualizando para a v%s", r.version)).setView(box).setCancelable(false)
                .setNegativeButton(Lang.t("CANCELAR"), null).create();
        dlg.show();
        dlg.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener(v -> { cancel.set(true); msg.setText(Lang.t("Cancelando...")); });
        worker.execute(() -> {
            String result = null;
            long[] lastUi = {0};
            try {
                File apk = Updater.download(this, r, (done, total) -> {
                    long now = System.nanoTime();
                    if (now - lastUi[0] < 250_000_000L && done < total) return;
                    lastUi[0] = now;
                    ui.post(() -> {
                        if (cancel.get()) return;
                        bar.setProgress((int) (done * 1000 / total));
                        msg.setText(String.format(Locale.ROOT, Lang.t("%d%%  (%.1f de %.1f MB)"), done * 100 / total, done / 1048576.0, total / 1048576.0));
                    });
                }, cancel);
                if (cancel.get()) throw new Updater.Cancelled();
                ui.post(() -> msg.setText(Lang.t("Abrindo o instalador do Android...")));
                Updater.install(this, apk);
            } catch (Updater.Cancelled e) {
                result = "Atualização cancelada";
            } catch (Exception e) {
                Log.e(TAG, "update failed", e);
                result = Lang.f("Falhou: %s", e.getMessage());
            }
            final String m = result;
            ui.post(() -> {
                busy = false;
                if (!isDestroyed()) dlg.dismiss();
                if (m != null) toast(m);
            });
        });
    }

    interface Job { String run() throws Exception; }

    private void runJob(String what, Job job, Runnable after) {
        if (busy) { toast("Espere a cópia anterior terminar"); return; }
        busy = true;
        if (what != null) toast(what);
        worker.execute(() -> {
            String msg;
            try { msg = job.run(); } catch (Exception e) { Log.e(TAG, "falhou", e); msg = Lang.f("Falhou: %s", e.getMessage()); }
            final String m = msg;
            ui.post(() -> {
                busy = false;
                if (m != null) toast(m);
                if (after != null) after.run();
            });
        });
    }

    // ---------------------------------------------------------------- widgets
    private int dp(float v) { return Math.round(v * getResources().getDisplayMetrics().density); }
    private LinearLayout.LayoutParams lp() {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = dp(6);
        return p;
    }
    private TextView text(String s, int sp, int color) {
        TextView t = new TextView(this);
        t.setText(Lang.t(s));
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        return t;
    }
    private GradientDrawable round(int color, int strokeColor) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(dp(10));
        if (strokeColor != 0) g.setStroke(dp(1), strokeColor);
        return g;
    }
    private GradientDrawable sheet(int color, int edge) {
        if (color == 0) return round(0, 0);
        int a = Color.alpha(color);
        int top = a == 255 ? mix(color, Color.WHITE, 0.16f) : (color & 0xFFFFFF) | Math.min(255, a * 5 / 4) << 24;
        int low = a == 255 ? mix(color, Color.BLACK, 0.10f) : (color & 0xFFFFFF) | a * 3 / 4 << 24;
        GradientDrawable g = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, new int[] {top, low});
        if (edge != 0) g.setStroke(dp(1), edge);
        return g;
    }
    private static int mix(int a, int b, float t) {
        return Color.rgb(Math.round(Color.red(a) + (Color.red(b) - Color.red(a)) * t), Math.round(Color.green(a) + (Color.green(b) - Color.green(a)) * t),
                Math.round(Color.blue(a) + (Color.blue(b) - Color.blue(a)) * t));
    }
    private GradientDrawable dark(int radius) {  // under the menu's glass: its small text on a bright cover
        GradientDrawable g = round(0x47000000, 0);
        g.setCornerRadius(dp(radius));
        return g;
    }
    private GradientDrawable glass(int radius) {
        GradientDrawable g = sheet(0x1CFFFFFF, EDGE);
        g.setCornerRadius(dp(radius));
        return g;
    }
    private static int tone(int v, int grey) { return Math.max(0, Math.min(255, Math.round(grey * 0.62f + (v - grey) * 1.9f))); }
    private static Bitmap rounded(Bitmap from, float radius) {
        Bitmap out = Bitmap.createBitmap(from.getWidth(), from.getHeight(), Bitmap.Config.ARGB_8888);
        android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
        p.setShader(new android.graphics.BitmapShader(from, android.graphics.Shader.TileMode.CLAMP, android.graphics.Shader.TileMode.CLAMP));
        new android.graphics.Canvas(out).drawRoundRect(0, 0, from.getWidth(), from.getHeight(), radius, radius, p);
        return out;
    }
    // A small copy with three box blurs (close to a gaussian); the view's scaling smooths it further.
    private static Bitmap blurred(Bitmap from) {
        final int n = 96, reach = 7;
        Bitmap small = Bitmap.createScaledBitmap(from, n, n, true);
        int[] a = new int[n * n], b = new int[n * n];
        small.getPixels(a, 0, n, 0, 0, n, n);
        for (int pass = 0; pass < 6; pass++) {  // across, then down (each pass turns the picture)
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++) {
                    int red = 0, green = 0, blue = 0;
                    for (int k = -reach; k <= reach; k++) {
                        int p = a[y * n + Math.max(0, Math.min(n - 1, x + k))];
                        red += p >> 16 & 255;
                        green += p >> 8 & 255;
                        blue += p & 255;
                    }
                    final int w = 2 * reach + 1;
                    b[x * n + y] = 0xFF000000 | red / w << 16 | green / w << 8 | blue / w;
                }
            int[] t = a;
            a = b;
            b = t;
        }
        for (int i = 0; i < a.length; i++) {  // stronger colours, highlights held back
            int red = a[i] >> 16 & 255, green = a[i] >> 8 & 255, blue = a[i] & 255, grey = (red * 3 + green * 6 + blue) / 10;
            a[i] = Color.rgb(tone(red, grey), tone(green, grey), tone(blue, grey));
        }
        return Bitmap.createBitmap(a, n, n, Bitmap.Config.ARGB_8888);
    }
    // A rounded fill that answers to touch and shows a ring when a controller or keyboard is on it.
    private android.graphics.drawable.Drawable pressable(int color, int radius) {
        // (a solid colour gets a light at the top and a light edge: tinted glass)
        GradientDrawable rest = sheet(color, EDGE), focus = sheet(color, 0), mask = round(Color.WHITE, 0);
        focus.setStroke(dp(2), Color.WHITE);
        for (GradientDrawable g : new GradientDrawable[] {rest, focus, mask}) g.setCornerRadius(dp(radius));
        android.graphics.drawable.StateListDrawable st = new android.graphics.drawable.StateListDrawable();
        st.addState(new int[] {android.R.attr.state_focused}, focus);
        st.addState(new int[0], rest);
        return new android.graphics.drawable.RippleDrawable(android.content.res.ColorStateList.valueOf(0x33FFFFFF), st, mask);
    }
    private void paint(Button b, boolean on) {
        b.setBackground(pressable(on ? accent : FIELD, 12));
        b.setTextColor(on && rebornLook ? 0xFF17120A : Color.WHITE);  // white does not read on the gold
    }
    // One of a choice's options, inside their common strip.
    private void paintOption(Button b, boolean on) {
        b.setBackground(pressable(on ? accent : 0, 8));
        b.setTextColor(on ? (rebornLook ? 0xFF17120A : Color.WHITE) : 0xFFC4C4CC);
    }
    private Switch tint(Switch sw) {
        GradientDrawable knob = new GradientDrawable();
        knob.setShape(GradientDrawable.OVAL);
        knob.setColor(Color.WHITE);
        knob.setSize(dp(18), dp(18));
        GradientDrawable on = round(accent, 0), off = round(0x59FFFFFF, 0);
        for (GradientDrawable g : new GradientDrawable[] {on, off}) {
            g.setCornerRadius(dp(13));
            g.setSize(dp(46), dp(26));
        }
        android.graphics.drawable.StateListDrawable track = new android.graphics.drawable.StateListDrawable();
        track.addState(new int[] {android.R.attr.state_checked}, on);
        track.addState(new int[0], off);
        sw.setThumbTintList(null);
        sw.setTrackTintList(null);
        sw.setThumbDrawable(new android.graphics.drawable.InsetDrawable(knob, dp(4)));
        sw.setTrackDrawable(track);
        sw.setSwitchMinWidth(dp(46));
        sw.setShowText(false);
        return sw;
    }
    private Button button(String s, boolean primary) {
        Button b = new Button(this);
        b.setText(Lang.t(s));
        b.setAllCaps(false);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setStateListAnimator(null);  // flat
        paint(b, primary);
        b.setPadding(dp(16), dp(8), dp(16), dp(8));
        return b;
    }
    private void section(String s) {
        TextView t = text(s, 12, rebornLook ? GOLD : 0xFFFF5257);
        t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setLetterSpacing(0.08f);
        t.setPadding(dp(2), dp(20), 0, dp(4));
        page.addView(t);
    }
    private void note(String s) {
        TextView t = text(s, 12, DIM);
        t.setPadding(dp(2), dp(6), dp(2), dp(4));
        t.setLineSpacing(0, 1.1f);
        page.addView(t);
    }
    private LinearLayout cardBox() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setBackground(glass(18));
        c.setPadding(dp(16), dp(12), dp(16), dp(12));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = dp(8);
        c.setLayoutParams(p);
        return c;
    }
    private void card(String s) {
        LinearLayout c = cardBox();
        TextView t = text(s, 13, TEXT);
        t.setTextIsSelectable(true);
        c.addView(t);
        page.addView(c);
    }
    private void toggle(String label, String help, String key, boolean def) {
        LinearLayout c = cardBox();
        Switch sw = tint(new Switch(this));
        sw.setText(Lang.t(label));
        sw.setTextColor(TEXT);
        sw.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        sw.setChecked(prefs.getBoolean(key, def));
        sw.setOnCheckedChangeListener((b, on) -> { prefs.edit().putBoolean(key, on).apply(); refreshStatus(); });
        c.addView(sw);
        if (help != null) c.addView(help(help));
        page.addView(c);
    }
    private TextView help(String s) {
        TextView t = text(s, 12, DIM);
        t.setPadding(0, dp(4), 0, 0);
        t.setLineSpacing(0, 1.1f);
        return t;
    }
    private void choice(String label, String help, String key, String[] names, String[] values, String def) {
        LinearLayout c = cardBox();
        c.addView(text(label, 15, TEXT));
        if (help != null) c.addView(help(help));
        LinearLayout row = new LinearLayout(this);
        row.setBackground(round(0x40000000, 0));
        row.setPadding(dp(3), dp(3), dp(3), dp(3));
        HorizontalScrollView hs = new HorizontalScrollView(this);
        hs.setHorizontalScrollBarEnabled(false);
        hs.addView(row);
        String cur = prefs.getString(key, def);
        List<Button> bs = new ArrayList<>();
        for (int i = 0; i < names.length; i++) {
            final String v = values[i];
            Button b = button(names[i], false);
            paintOption(b, v.equals(cur));
            b.setMinWidth(dp(56));
            b.setMinimumWidth(dp(56));
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, dp(38));
            b.setOnClickListener(x -> {
                prefs.edit().putString(key, v).apply();
                if (key.equals(Lang.PREF)) {  // the whole screen again, in the language chosen
                    Lang.init(this);
                    buildUi();
                    refreshStatus();
                    return;
                }
                for (int j = 0; j < bs.size(); j++) paintOption(bs.get(j), values[j].equals(v));
            });
            bs.add(b);
            row.addView(b, p);
        }
        LinearLayout.LayoutParams hp = new LinearLayout.LayoutParams(-2, -2);
        hp.topMargin = dp(8);
        c.addView(hs, hp);
        page.addView(c);
    }
    private void slider(String name, String key, int min, int max, int def) {
        final String label = Lang.t(name);
        LinearLayout c = cardBox();
        TextView t = text(label + ": " + prefs.getInt(key, def) + "%", 15, TEXT);
        c.addView(t);
        SeekBar sb = new SeekBar(this);
        sb.setProgressTintList(android.content.res.ColorStateList.valueOf(accent));
        sb.setThumbTintList(android.content.res.ColorStateList.valueOf(accent));
        sb.setMax(max - min);
        sb.setProgress(prefs.getInt(key, def) - min);
        sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar s, int p, boolean user) {
                prefs.edit().putInt(key, p + min).apply();
                t.setText(label + ": " + (p + min) + "%");
            }
            @Override public void onStartTrackingTouch(SeekBar s) {}
            @Override public void onStopTrackingTouch(SeekBar s) {}
        });
        c.addView(sb);
        page.addView(c);
    }
    private void toast(String s) { Toast.makeText(this, Lang.t(s), Toast.LENGTH_SHORT).show(); }
}
