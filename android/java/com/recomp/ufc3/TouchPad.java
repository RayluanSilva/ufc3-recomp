// wwe2k14 Android port (Session 71, ANDROID_PLAN F1): the touch controls' layout, drawing and touch logic. Plain Java
// with no Android types; the Android side (TouchOverlay) only hands it a Painter and the touches.
//
// Layout (Jarrod's reference picture, 2026-10-28): left - LT in the top corner, LB inside it, the left stick upper
// left, the d-pad below and inward of it, L3 in the bottom corner; right - RT in the top corner, RB inside it, A B X Y
// (coloured rings: Y yellow, X blue, B red, A green), the right stick below and inward, R3 in the bottom corner; View
// and Start at the top centre. Positions are in units of the screen's height, measured from the nearer side edge, so the
// clusters stay at the edges on any width.
//
// Session 72 part 8: each side reaches 0.735 units in from its edge, so the layout needs a screen at least kMinAspect
// times as wide as tall. On a squarer screen the unit is the width / kMinAspect instead of the height; the top row keeps
// its place from the top, everything else from the bottom (the thumbs' corners).
//
// Session 74: an edit mode where a finger drags a control to a new place, with CANCEL / RESET / DONE in the middle. Each
// control keeps an offset from its default place in units. S114 PADSIZE: a tap on a control in the edit mode shows a
// size slider; each control keeps its own size k.
//
// ufc3 (2026-12-07, the 2K15 port's per-screen buttons): SETS. The game library tells which screen is up
// (TouchOverlay.nativeContext: the fight, the menus, the pause, the walk-in, fighter select, the fighter creator) and
// each set shows only the buttons that screen uses, with their own art (assets/ufc_skin.png, tools/android/make_skin.py)
// at the 2K15 places and sizes. Set 0 ("completo") is the old layout, unchanged. Each set keeps its own moves, sizes and
// hidden buttons; the edit mode edits one set at a time (TELA cycles them, OCULTAR hides a button on that set).
package com.recomp.ufc3;

public final class TouchPad {

    /** What TouchPad draws with (Android Canvas on the phone). Colours are ARGB. */
    public interface Painter {
        void circle(float cx, float cy, float r, int argb, boolean fill, float stroke);
        void roundRect(float l, float t, float r, float b, float radius, int argb, boolean fill, float stroke);
        void line(float x0, float y0, float x1, float y1, int argb, float stroke);
        void text(String s, float cx, float cy, float size, int argb);
        /** Atlas cell `cell` with its point (ax, ay) at (cx, cy), scaled by k; false when there is no atlas. */
        default boolean image(int cell, float cx, float cy, float ax, float ay, float k, float alpha) { return false; }
    }

    // SDL_GamepadButton numbers (src/android_touch.h): the bit of each button in buttons().
    public static final int A = 0, B = 1, X = 2, Y = 3, BACK = 4, START = 6, L3 = 7, R3 = 8, LB = 9, RB = 10,
            UP = 11, DOWN = 12, LEFT = 13, RIGHT = 14;
    // Controls that are not buttons in SDL's sense.
    public static final int LT = 100, RT = 101, LSTICK = 102, RSTICK = 103, DPAD = 104;
    static final float kMinAspect = 1.65f;

    private static final int GREEN = 0xFF6CC24A, RED = 0xFFE5533D, BLUE = 0xFF3B8EDE, YELLOW = 0xFFE8C23A;

    // ------------------------------------------------------------------ screen sets
    // The numbers are the 2K15 port's (src/screen_navi.cpp returns them); UFC uses these seven.
    public static final int SET_FULL = 0, SET_FIGHT = 1, SET_MENU = 2, SET_PAUSE = 3, SET_ENTRANCE = 4, SET_SELECT = 5,
            SET_CREATE = 9;
    static final int kSetCount = 11;
    // Index 6 is not a screen: it is the layout key of the fight set with gestures on (KEY_FIGHT_GESTURES), so its places, sizes and
    // hidden buttons are kept apart from the plain fight layout (which the menu scheme shares).
    static final int KEY_FIGHT_GESTURES = 6;
    static final String[] kSetNames = {"completo", "luta", "menus", "pausa", "entrada", "selecao", "luta_gestos", "", "", "criar", ""};
    static final String[] kSetTitles = {"COMPLETO", "LUTA", "MENUS", "PAUSA", "CINEMÁTICAS", "SELEÇÃO", "LUTA", "", "",
            "CRIAR LUTADOR", ""};
    // 2026-12-08 (the user): two schemes only - gameplay (the fight set) and menus / screens (every other screen, the menu
    // set) - both with the fight's places and sizes. The game's other set numbers are mapped onto the menu set (setSet).
    static final int[] kEditSets = {SET_FIGHT, SET_MENU, SET_FULL};
    static final float kBtn = 0.075f, kRise = 0.2f;                  // grid button radius / row step (2K15)
    static final float[] kColX = {0.661f, 0.477f, 0.293f, 0.1085f};  // grid column x, units from the RIGHT edge
    static final float[] kLow = {0.88f, 0.82f, 0.76f, 0.70f};        // grid column y of row 0 (rows go up by kRise)

    // Atlas cells (assets/ufc_skin.png: 4 columns of 320x320 cells, cell = row * 4 + col; tools/android/make_skin.py).
    static final int C_SOCO_ESQ = 0, C_SOCO_DIR = 1, C_CHUTE_ESQ = 2, C_CHUTE_DIR = 3, C_ALTURA = 4, C_TECNICO = 5,
            C_DEF_BAIXA = 6, C_DEF_ALTA = 7, C_LEVANTAR = 8, C_SUBMISSAO = 9, C_ACEITAR = 10, C_VOLTAR = 11,
            C_ESTATISTICAS = 12, C_FECHAR = 13, C_PULAR = 14, C_AJUDA = 15, C_CAMERA = 16, C_PAUSA = 17, C_MENU = 18,
            C_CONTINUAR = 19, C_STICK_BASE = 20, C_STICK_KNOB = 21, C_DPAD = 22, C_OPCOES = 23, C_ABA_ANT = 24,
            C_ABA_PROX = 25, C_PAG_ANT = 26, C_PAG_PROX = 27, C_DETALHES = 28, C_GIRAR = 29, C_DEFESA = 30, C_DERRUBADA = 31;

    // ------------------------------------------------------------------ fight gestures (2026-12-19, the launcher's "Gestos na luta")
    // On the fight set: each strike button (X Y A B) is tap = the strike, drag down = strike + TÉCNICO (LB), drag up = strike + ALTURA (LT);
    // one DEFESA button (RB's place) is hold = high guard (RB), drag down while holding = low guard (RT), back up = high again. TÉCNICO,
    // DEF. BAIXA and the d-pad start hidden (OCULTAR in the edit mode brings them back); LT stays as DERRUBADA (LT + the grapple stick =
    // takedown). Holding DEFESA and moving the left stick is still the sway (RB + stick).
    static volatile boolean sFightGestures = true;
    public static void setFightGestures(boolean on) { sFightGestures = on; }

    /** What one control looks like on a set: shown, the caption drawn by code (sticks / d-pad), the atlas cell. */
    static final class Look {
        final boolean shown;
        final String word;
        final int cell;
        Look(boolean shown, String word, int cell) { this.shown = shown; this.word = word; this.cell = cell; }
    }
    private static Look L(int cell) { return new Look(true, "", cell); }
    private static Look L(String word, int cell) { return new Look(true, word, cell); }
    private static final Look PLAIN = new Look(true, "", -1), HIDDEN = new Look(false, "", -1);

    /** The look of control `id` on set `set` (the buttons each screen's own bar lists; the captions are in the art). */
    static Look lookFor(int set, int id) {
        switch (set) {
            case SET_FIGHT:
                switch (id) {
                    case X: return L(C_SOCO_ESQ);
                    case Y: return L(C_SOCO_DIR);
                    case A: return L(C_CHUTE_ESQ);
                    case B: return L(C_CHUTE_DIR);
                    case LT: return L(sFightGestures ? C_DERRUBADA : C_ALTURA);
                    case LB: return L(C_TECNICO);
                    case RT: return L(C_DEF_BAIXA);
                    case RB: return L(sFightGestures ? C_DEFESA : C_DEF_ALTA);
                    case L3: return L(C_LEVANTAR);
                    case R3: return L(C_SUBMISSAO);
                    case START: return L(C_PAUSA);
                    case LSTICK: return L(C_STICK_BASE);
                    case RSTICK: return L("GRAPPLE", C_STICK_BASE);
                    case DPAD: return L(C_DPAD);
                    default: return HIDDEN;
                }
            case SET_MENU:  // every screen but the fight: the fight's controls, the menu ones with their own art
                switch (id) {
                    case A: return L(C_ACEITAR);
                    case B: return L(C_VOLTAR);
                    case Y: return L(C_ESTATISTICAS);
                    case BACK: return L(C_AJUDA);
                    case START: return L(C_MENU);
                    case X: return L(C_OPCOES);
                    case LB: return L(C_ABA_ANT);
                    case RB: return L(C_ABA_PROX);
                    case LT: return L(C_PAG_ANT);
                    case RT: return L(C_PAG_PROX);
                    case L3: return L(C_DETALHES);
                    case R3: return L(C_GIRAR);
                    case LSTICK: return L(C_STICK_BASE);
                    case RSTICK: return L("GIRAR", C_STICK_BASE);
                    case DPAD: return L(C_DPAD);
                    default: return HIDDEN;
                }
            case SET_PAUSE:
                switch (id) {
                    case A: return L(C_ACEITAR);
                    case B: return L(C_FECHAR);
                    case START: return L(C_CONTINUAR);
                    case DPAD: return L(C_DPAD);
                    default: return HIDDEN;
                }
            case SET_ENTRANCE:
                switch (id) {
                    case A: return L(C_PULAR);
                    case START: return L(C_PAUSA);
                    default: return HIDDEN;
                }
            case SET_SELECT:
                switch (id) {
                    case A: return L(C_ACEITAR);
                    case B: return L(C_VOLTAR);
                    case Y: return L(C_ESTATISTICAS);
                    case START: return L(C_MENU);
                    case DPAD: return L(C_DPAD);
                    default: return HIDDEN;
                }
            case SET_CREATE:
                switch (id) {
                    case A: return L(C_ACEITAR);
                    case B: return L(C_VOLTAR);
                    case BACK: return L(C_AJUDA);
                    case START: return L(C_PAUSA);
                    case RB: return L(C_CAMERA);
                    case RSTICK: return L("GIRAR / ZOOM", C_STICK_BASE);
                    case DPAD: return L(C_DPAD);
                    default: return HIDDEN;
                }
            default:
                return PLAIN;  // set 0: every control, the old vector look
        }
    }

    /** grid(col, row) -> {x (negative = from the right), y, r}: the 2K15 four columns on the right side. */
    private static float[] grid(int col, int row) { return new float[] {-kColX[col], kLow[col] - row * kRise, kBtn}; }
    private static float[] at(float x, float y, float r) { return new float[] {x, y, r}; }

    /** The default place of control `id` on set `set` (sets other than 0; the 2K15 tables). */
    static float[] spot(int set, int id) {
        if (set == SET_FIGHT && sFightGestures) {  // fewer buttons, so the strikes and the guard are bigger (~20%)
            switch (id) {
                case X: return at(-0.477f, 0.82f, 0.09f);
                case Y: return at(-0.477f, 0.62f, 0.09f);
                case A: return at(-0.293f, 0.76f, 0.09f);
                case B: return at(-0.293f, 0.56f, 0.09f);
                case RB: return at(-0.1f, 0.86f, 0.095f);    // DEFESA, the thumb's corner
                case R3: return at(-0.1085f, 0.52f, 0.075f);
                case LT: return grid(0, 0);                     // DERRUBADA
                case L3: return grid(0, 1);
                case LB: return grid(0, 2);                     // (hidden unless brought back)
                case RT: return at(-0.1085f, 0.30f, kBtn);      // (hidden unless brought back)
                case START: return at(-0.093f, 0.075f, 0.058f);
                case LSTICK: return at(0.29f, 0.67f, 0.155f);
                case RSTICK: return at(-0.385f, 0.33f, 0.1f);
                case DPAD: return at(0.6f, 0.84f, 0.075f);       // (hidden unless brought back)
                default: return null;
            }
        }
        if (set == SET_FIGHT || set == SET_ENTRANCE || set == SET_MENU) {
            switch (id) {
                case A: return grid(2, 0);
                case B: return grid(2, 1);
                case X: return grid(1, 0);
                case Y: return grid(1, 1);
                case LT: return grid(0, 0);
                case LB: return grid(0, 1);
                case L3: return grid(0, 2);
                case RT: return grid(3, 0);
                case RB: return grid(3, 1);
                case R3: return grid(3, 2);
                case START: return at(-0.093f, 0.075f, 0.058f);
                case BACK: return at(0.093f, 0.075f, 0.058f);  // (menus only: START's mirror at the top left)
                case LSTICK: return at(0.28f, 0.68f, 0.143f);
                case RSTICK: return at(-0.385f, 0.33f, 0.1f);
                case DPAD: return at(0.6f, 0.84f, 0.075f);
                default: return null;
            }
        }
        if (set == SET_CREATE) {
            switch (id) {
                case A: return at(-0.4237f, 0.7969f, kBtn);
                case B: return at(-0.427f, 0.6306f, kBtn);
                case X: return at(-0.575f, 0.8422f, kBtn);
                case BACK: return at(-0.7307f, 0.8643f, kBtn);
                case START: return at(-0.093f, 0.075f, 0.058f);
                case LB: return at(-0.7272f, 0.707f, kBtn);
                case RB: return at(-0.2855f, 0.5886f, kBtn);
                case RSTICK: return at(-0.9096f, 0.833f, 0.1f);
                case DPAD: return at(0.3473f, 0.7037f, 0.14f);
                default: return null;
            }
        }
        switch (id) {  // the menus, the pause, fighter select: 8 buttons in a 4 x 2 grid, a big d-pad at the left
            case LB: return grid(0, 0);
            case RB: return grid(1, 0);
            case A: return grid(2, 0);
            case B: return grid(3, 0);
            case LT: return grid(0, 1);
            case RT: return grid(1, 1);
            case X: return grid(2, 1);
            case Y: return grid(3, 1);
            case START: return at(-0.093f, 0.075f, 0.058f);
            case LSTICK: return at(0.28f, 0.68f, 0.143f);
            case DPAD: return at(0.28f, 0.72f, 0.14f);
            default: return null;
        }
    }
    /** Each control's own size when nothing was changed: the creator's controls start at 70% (2K15). */
    static float defaultK(int set) { return 1f; }
    /** Hidden until the player brings it back (OCULTAR): on the gesture fight layout, what the gestures replace. */
    static boolean defaultOff(int key, int id) { return key == KEY_FIGHT_GESTURES && (id == LB || id == RT || id == DPAD); }

    /** One control: where it is (pixels, set by layout()) and how it looks. */
    private static final class Control {
        final int id;
        final String label;
        final int color;
        float cx, cy, r;   // centre; r = radius (round controls) or half height (pills)
        float hw;          // pills: half width (0 = round)
        float offX, offY;  // Session 74: moved this far from the default place (units)
        float k = 1f;      // S114 PADSIZE: this control's own size, times the overall Size
        boolean off;       // hidden by the player on this set (edit mode: OCULTAR)
        Control(int id, String label, int color) { this.id = id; this.label = label; this.color = color; }
        float halfWidth() { return hw > 0 ? hw : r; }
        String name() { return !label.isEmpty() ? label : id == LSTICK ? "LSTICK" : id == RSTICK ? "RSTICK" : "DPAD"; }
        boolean hit(float x, float y, float slack) {
            if (hw > 0) return Math.abs(x - cx) <= hw * slack && Math.abs(y - cy) <= r * slack;
            float dx = x - cx, dy = y - cy, rr = r * slack;
            return dx * dx + dy * dy <= rr * rr;
        }
    }

    private final Control[] controls = {
        new Control(LT, "LT", 0), new Control(LB, "LB", 0), new Control(RT, "RT", 0), new Control(RB, "RB", 0),
        new Control(LSTICK, "", 0), new Control(RSTICK, "", 0), new Control(DPAD, "", 0),
        new Control(A, "A", GREEN), new Control(B, "B", RED), new Control(X, "X", BLUE), new Control(Y, "Y", YELLOW),
        new Control(L3, "L3", 0), new Control(R3, "R3", 0), new Control(BACK, "BACK", 0), new Control(START, "START", 0),
    };

    private float width, height, unit, scale = 1f, alpha = 0.7f;
    private int sizePercent = 100, opacityPercent = 70;

    // Pad state.
    private int buttons;
    private float lx, ly, rx, ry, lt, rt;
    // Each finger (pointer id -> the control it went down on; 16 at most).
    private final int[] pointerControl = new int[16];
    private final float[] pointerX = new float[16], pointerY = new float[16];
    // Fight gestures: where each finger went down and when, and what its gesture turned into.
    private static final int G_PENDING = 0, G_PLAIN = 1, G_TEC = 2, G_ALT = 3, G_GUARD = 4, G_GUARD_LOW = 5, G_NONE = 6;
    private static final long DECIDE_NS = 55_000_000L, LEAD_NS = 35_000_000L, TAP_NS = 80_000_000L;
    private final float[] pointerX0 = new float[16], pointerY0 = new float[16];
    private final long[] pointerT0 = new long[16], pointerModT = new long[16];
    private final int[] pointerG = new int[16];
    // A finger lifted before its strike was sent: the press goes on by itself ({button bit, 0 / LB / LT modifier, start ns, end ns}).
    private final java.util.ArrayList<long[]> pulses = new java.util.ArrayList<>();
    private int modEvents;  // counts the modifiers that engaged (the overlay's distinct vibration)
    private boolean guardOn;

    // Sets: the screen's set (from the game), the set being edited, the set whose moves are loaded in controls[], and
    // each set's moves {offX, offY, k, off} per control (null = all defaults).
    private int set = SET_FULL, editSet = SET_FULL, curKey = -1;
    private float[][] store = new float[kSetCount][];
    private float[][] editStore;
    private boolean gold;  // Undisputed Reborn: SALVAR in its gold
    public void setGold(boolean on) { gold = on; }
    // The app's own default moves (assets/touch_layout_default.txt, 2026-12-23): in use while the player has no saved file, and where
    // PADRÃO goes back to. A set that is null here has the built-in places.
    private float[][] base = new float[kSetCount][];

    public TouchPad() {
        java.util.Arrays.fill(pointerControl, -1);
        sync();
    }

    private int shownSet() { return editing ? editSet : set; }
    private boolean gestureFight() { return shownSet() == SET_FIGHT && sFightGestures; }
    private Look look(int id) { return lookFor(shownSet(), id); }
    private boolean visible(Control c) { return look(c.id).shown && (!c.off || editing); }
    private static boolean face(int id) { return id == A || id == B || id == X || id == Y; }
    // The face buttons move and size as one only in set 0 (the old cluster); elsewhere each button on its own.
    private boolean cluster(int id) { return shownSet() == SET_FULL && face(id); }

    /** The screen's set (TouchOverlay, from the game). True when it changed (the fingers are let go). */
    public boolean setSet(int s) {
        if (s < 0 || s >= kSetCount) s = SET_FULL;
        if (s != SET_FIGHT && s != SET_FULL) s = SET_MENU;  // the two schemes (kEditSets)
        if (s == set) return false;
        set = s;
        if (editing) return false;
        java.util.Arrays.fill(pointerControl, -1);
        sync();
        if (unit > 0) layout(width, height, sizePercent, opacityPercent);
        update();
        return true;
    }
    public int set() { return set; }

    // Loads the shown set's moves into controls[] (saving the previous set's first).
    // The menu scheme has no layout of its own: it uses the fight's saved places and sizes (the user's request).
    private static int layoutKey(int s) { return s == SET_MENU ? SET_FIGHT : s == SET_FIGHT && sFightGestures ? KEY_FIGHT_GESTURES : s; }
    private void sync() {
        int want = layoutKey(shownSet());
        if (want == curKey) return;
        saveKey();
        curKey = want;
        load(store[want] != null ? store[want] : plainMoves(want));
    }
    private void load(float[] v) {
        for (int i = 0; i < controls.length; i++) {
            Control c = controls[i];
            c.offX = v[4 * i]; c.offY = v[4 * i + 1]; c.k = v[4 * i + 2]; c.off = v[4 * i + 3] != 0;
        }
    }
    private void saveKey() {
        if (curKey < 0) return;
        float dk = defaultK(curKey);
        boolean plain = true;
        float[] v = new float[controls.length * 4];
        for (int i = 0; i < controls.length; i++) {
            Control c = controls[i];
            v[4 * i] = c.offX; v[4 * i + 1] = c.offY; v[4 * i + 2] = c.k; v[4 * i + 3] = c.off ? 1 : 0;
            if (c.offX != 0 || c.offY != 0 || c.k != dk || c.off != defaultOff(curKey, c.id)) plain = false;
        }
        store[curKey] = plain ? null : v;
    }

    /** size: percent (60..150, the launcher's Size); opacity: percent (20..100). */
    public void layout(float w, float h, int sizePercent, int opacityPercent) {
        this.sizePercent = sizePercent;
        this.opacityPercent = opacityPercent;
        sync();
        width = w;
        height = h;
        unit = Math.min(h, w / kMinAspect);
        alpha = Math.max(0.2f, Math.min(1f, opacityPercent / 100f));
        // Part 8: the chosen Size, or the largest below it that fits: 5% steps down until no two controls overlap.
        for (scale = Math.max(0.6f, Math.min(1.5f, sizePercent / 100f)); ; scale -= 0.05f) {
            placeDefaults();
            if (scale <= 0.6f || fits()) break;
        }
        applySizes();  // S114 PADSIZE: after the fit (a control's own size never shrinks the others)
        applyOffsets();
    }

    private void place() {
        placeDefaults();
        applySizes();
        applyOffsets();
    }

    private void placeDefaults() {
        float w = width, H = unit, s = scale;
        int sh = shownSet();
        if (sh != SET_FULL) {
            for (Control c : controls) {
                float[] sp = spot(sh, c.id);
                if (sp == null) sp = at(0.5f, 0.5f, 0.01f);  // never shown on this set
                round(c, sp[0] >= 0 ? left(sp[0]) : right(-sp[0]), sp[1], sp[2] * s);
            }
            return;
        }
        for (Control c : controls) {
            switch (c.id) {
                case LT: pill(c, left(0.12f), 0.20f, 0.075f * s, 0.045f * s); break;
                case LB: pill(c, left(0.40f), 0.20f, 0.075f * s, 0.045f * s); break;
                case RT: pill(c, right(0.12f), 0.20f, 0.075f * s, 0.045f * s); break;
                case RB: pill(c, right(0.40f), 0.20f, 0.075f * s, 0.045f * s); break;
                case LSTICK: round(c, left(0.27f), 0.47f, 0.135f * s); break;
                case RSTICK: round(c, right(0.60f), 0.74f, 0.135f * s); break;
                case DPAD: round(c, left(0.60f), 0.74f, 0.13f * s); break;
                case Y: round(c, right(0.27f), 0.47f - 0.125f * s, 0.058f * s); break;
                case X: round(c, right(0.27f) - 0.125f * s * H, 0.47f, 0.058f * s); break;
                case B: round(c, right(0.27f) + 0.125f * s * H, 0.47f, 0.058f * s); break;
                case A: round(c, right(0.27f), 0.47f + 0.125f * s, 0.058f * s); break;
                case L3: round(c, left(0.13f), 0.86f, 0.05f * s); break;
                case R3: round(c, right(0.13f), 0.86f, 0.05f * s); break;
                case BACK: pill(c, w / 2 - 0.13f * H, 0.08f, 0.075f * s, 0.035f * s); break;
                case START: pill(c, w / 2 + 0.13f * H, 0.08f, 0.075f * s, 0.035f * s); break;
                default: break;
            }
        }
    }
    /** Every shown control on the screen and none overlapping another (boxes: a round control's square). */
    private boolean fits() {
        java.util.List<Object[]> b = boxes();
        for (int i = 0; i < b.size(); i++) {
            float[] p = (float[]) b.get(i)[1];
            if (p[0] < 0 || p[1] < 0 || p[2] > width || p[3] > height) return false;
            for (int j = i + 1; j < b.size(); j++) {
                float[] q = (float[]) b.get(j)[1];
                if (p[0] < q[2] && q[0] < p[2] && p[1] < q[3] && q[1] < p[3]) return false;
            }
        }
        return true;
    }
    /** The Size in use after layout (percent): the chosen one, or the largest below it that fits. */
    public int sizeUsed() { return Math.round(scale * 100); }
    private float left(float u) { return u * unit; }
    private float right(float u) { return width - u * unit; }
    // A height in units: the top row (yu <= 0.25) from the top edge, the rest from the bottom.
    private float y(float yu) { return yu <= 0.25f || unit == height ? yu * unit : height - (1 - yu) * unit; }
    private void round(Control c, float x, float yu, float ru) { c.cx = x; c.cy = y(yu); c.r = ru * unit; c.hw = 0; }
    private void pill(Control c, float x, float yu, float hwu, float hhu) { c.cx = x; c.cy = y(yu); c.hw = hwu * unit; c.r = hhu * unit; }
    private Control find(int id) { for (Control c : controls) if (c.id == id) return c; return null; }
    /** A control's centre in pixels (after layout); null for an unknown id. */
    public float[] centre(int id) { Control c = find(id); return c == null ? null : new float[] {c.cx, c.cy}; }
    /** The layout's unit in pixels: the height, or the width / kMinAspect on a squarer screen. */
    public float unit() { return unit; }
    /** Every shown control's box (left, top, right, bottom) in pixels with its name. */
    public java.util.List<Object[]> boxes() {
        java.util.List<Object[]> out = new java.util.ArrayList<>();
        for (Control c : controls) {
            if (!visible(c)) continue;
            float hx = c.halfWidth();
            out.add(new Object[] {c.name(), new float[] {c.cx - hx, c.cy - c.r, c.cx + hx, c.cy + c.r}});
        }
        return out;
    }

    // ------------------------------------------------------------------ moving the controls (Session 74)

    /** What a tap in the edit mode's middle row did (editUp). RESET has already put the controls back. */
    public static final int EDIT_NONE = 0, EDIT_DONE = 1, EDIT_RESET = 2, EDIT_CANCEL = 3, EDIT_SET = 4, EDIT_HIDE = 5;
    private static final String[] kEditLabels = {"", "SALVAR", "PADRÃO", "CANCELAR", "", ""};
    private boolean editing;
    // Each finger in the edit mode: the edit button it went down on, or (pointerControl) the control it drags, where
    // the finger started and the control's offset then.
    private final int[] pointerEdit = new int[16];
    private final float[] dragX0 = new float[16], dragY0 = new float[16], dragOffX0 = new float[16], dragOffY0 = new float[16];
    // S114 PADSIZE: the control whose size slider shows (an index; the face cluster: A's), the fingers on the slider and
    // the slider's box when the finger went down.
    private int selected = -1;
    private final boolean[] pointerSlider = new boolean[16];
    private float[] sliderGrab;
    private int sliderId = -1;
    private float[] sliderOff;

    // The face buttons move as one (by A's offset) in set 0, every other control on its own; each group is held wholly
    // on the screen, and the offset it ended up with is kept.
    private void applyOffsets() {
        java.util.List<Control> faceButtons = new java.util.ArrayList<>();
        for (Control c : controls) {
            if (cluster(c.id)) faceButtons.add(c);
            else shift(java.util.Collections.singletonList(c));
        }
        if (!faceButtons.isEmpty()) shift(faceButtons);
    }
    private void shift(java.util.List<Control> group) {
        Control lead = null;
        for (Control c : group) if (lead == null || c.id == A) lead = c;
        float dx = lead.offX * unit, dy = lead.offY * unit;
        float l = Float.MAX_VALUE, t = Float.MAX_VALUE, r = -Float.MAX_VALUE, b = -Float.MAX_VALUE;
        for (Control c : group) {
            float hx = c.halfWidth();
            l = Math.min(l, c.cx - hx); r = Math.max(r, c.cx + hx); t = Math.min(t, c.cy - c.r); b = Math.max(b, c.cy + c.r);
        }
        dx = Math.max(-l, Math.min(width - r, dx));
        dy = Math.max(-t, Math.min(height - b, dy));
        for (Control c : group) {
            c.cx += dx; c.cy += dy;
            c.offX = unit > 0 ? dx / unit : 0; c.offY = unit > 0 ? dy / unit : 0;
        }
    }

    // S114 PADSIZE: each control's own size k around its centre; the set-0 face cluster as one (A's k).
    private void applySizes() {
        Control lead = find(A);
        float fk = lead != null ? lead.k : 1f, mx = 0, my = 0;
        int n = 0;
        for (Control c : controls) if (cluster(c.id)) { mx += c.cx; my += c.cy; n++; }
        if (n > 0) { mx /= n; my /= n; }
        for (Control c : controls) {
            if (cluster(c.id)) {
                c.cx = mx + (c.cx - mx) * fk; c.cy = my + (c.cy - my) * fk; c.r *= fk;
            } else {
                c.r *= c.k; c.hw *= c.k;
            }
        }
    }
    /** A control's own size (1 = the plain size); 0 for an unknown id. */
    public float controlSize(int id) { Control c = find(id); return c == null ? 0 : c.k; }
    /** Sets a control's own size (the set-0 face cluster as one) and lays the controls out again. */
    public void setControlSize(int id, float k) {
        Control c = find(id);
        if (c == null) return;
        k = TouchSizeSlider.clamp(k);
        for (Control o : controls) if (o == c || (cluster(c.id) && cluster(o.id))) o.k = k;
        if (unit > 0) place();
    }
    /** The control whose size slider shows (its id), or -1. */
    public int selectedControl() { return selected < 0 ? -1 : controls[selected].id; }
    /** The selected control's size slider {l, t, r, b, above} (TouchSizeSlider.place), or null when none shows. */
    public float[] slider() {
        if (!editing || selected < 0 || unit <= 0) return null;
        Control c = controls[selected];
        float l = Float.MAX_VALUE, t = Float.MAX_VALUE, r = -Float.MAX_VALUE, b = -Float.MAX_VALUE;
        for (Control o : controls) {
            if (o != c && !(cluster(c.id) && cluster(o.id))) continue;
            float hx = o.halfWidth();
            l = Math.min(l, o.cx - hx); r = Math.max(r, o.cx + hx); t = Math.min(t, o.cy - o.r); b = Math.max(b, o.cy + o.r);
        }
        float[] s = TouchSizeSlider.place(l, t, r, b, width, height, unit, false);
        if (s[4] == 1f && coversEditButton(s)) {
            float[] below = TouchSizeSlider.place(l, t, r, b, width, height, unit, true);
            if (!coversEditButton(below)) s = below;
        }
        return s;
    }
    // The slider's touch reach (half its height past every side) meets an edit button.
    private boolean coversEditButton(float[] s) {
        float m = (s[3] - s[1]) / 2;
        for (int k = EDIT_DONE; k <= EDIT_HIDE; k++) {
            if (!editButtonOn(k)) continue;
            float[] o = editButton(k);
            if (s[0] - m < o[2] && o[0] < s[2] + m && s[1] - m < o[3] && o[1] < s[3] + m) return true;
        }
        return false;
    }
    private int indexOf(int id) { for (int i = 0; i < controls.length; i++) if (controls[i].id == id) return i; return -1; }

    public boolean editing() { return editing; }
    /** True when any set has a control away from its default (setDefaultText) place, size or shown state. */
    public boolean moved() {
        saveKey();
        for (int s = 0; s < kSetCount; s++) {
            float[] v = store[s] != null ? store[s] : plainMoves(s), d = base[s] != null ? base[s] : plainMoves(s);
            for (int i = 0; i < v.length; i++) if (Math.abs(v[i] - d[i]) > 1e-4f) return true;
        }
        return false;
    }
    // Set s with every control at its built-in place, size and shown state.
    private float[] plainMoves(int s) {
        float[] v = new float[controls.length * 4];
        for (int i = 0; i < controls.length; i++) { v[4 * i + 2] = defaultK(s); v[4 * i + 3] = defaultOff(s, controls[i].id) ? 1 : 0; }
        return v;
    }
    /** The edit mode on the screen's set: the pad lets go of everything (nothing reaches the game while editing). */
    public void startEdit() {
        cancel();
        saveKey();
        editStore = new float[kSetCount][];
        for (int i = 0; i < kSetCount; i++) editStore[i] = store[i] == null ? null : store[i].clone();
        editing = true;
        editSet = set;
        java.util.Arrays.fill(pointerEdit, EDIT_NONE);
        java.util.Arrays.fill(pointerSlider, false);
        selected = -1;
        sync();
        if (unit > 0) layout(width, height, sizePercent, opacityPercent);
    }
    /** Leaves the edit mode: keep = the new places stay (DONE), else the ones from before editing (CANCEL). */
    public void endEdit(boolean keep) {
        if (keep) saveKey();
        else if (editStore != null) store = editStore;
        editStore = null;
        editing = false;
        curKey = -1;  // reload the screen's set from the store
        selected = -1;
        java.util.Arrays.fill(pointerControl, -1);
        java.util.Arrays.fill(pointerEdit, EDIT_NONE);
        java.util.Arrays.fill(pointerSlider, false);
        sync();
        if (unit > 0) layout(width, height, sizePercent, opacityPercent);
    }
    /** Every control of the edited set (or the screen's set) back to its default place, size and shown state. */
    public void resetLayout() {
        int key = layoutKey(shownSet());
        load(base[key] != null ? base[key] : plainMoves(key));
        if (unit > 0) layout(width, height, sizePercent, opacityPercent);
    }
    private void nextEditSet() {
        int i = 0;
        while (i < kEditSets.length && kEditSets[i] != editSet) i++;
        editSet = kEditSets[(i + 1) % kEditSets.length];
        selected = -1;
        java.util.Arrays.fill(pointerControl, -1);
        sync();
        if (unit > 0) layout(width, height, sizePercent, opacityPercent);
    }

    // The edit mode's buttons in the middle of the screen: CANCEL, RESET, DONE in a row, TELA above, OCULTAR below.
    private float[] editButton(int k) {
        float cx, cy, hw, hh;
        if (k == EDIT_HIDE) { cx = width / 2; cy = height / 2 + 0.13f * unit; hw = 0.17f * unit; hh = 0.05f * unit; }
        else if (k == EDIT_SET) { cx = width / 2; cy = height / 2 - 0.13f * unit; hw = 0.22f * unit; hh = 0.05f * unit; }
        else {
            cx = width / 2 + (k == EDIT_CANCEL ? -0.23f : k == EDIT_RESET ? 0 : 0.23f) * unit; cy = height / 2;
            hw = 0.1f * unit; hh = 0.05f * unit;
        }
        return new float[] {cx - hw, cy - hh, cx + hw, cy + hh};
    }
    // OCULTAR only while a control is picked, and not for the set-0 face cluster.
    private boolean editButtonOn(int k) {
        if (k != EDIT_HIDE) return true;
        return selected >= 0 && !cluster(controls[selected].id);
    }
    private String editLabel(int k) {
        if (k == EDIT_SET) return Lang.f("TELA: %s  ▶", Lang.t(kSetTitles[editSet]));
        if (k == EDIT_HIDE) return selected >= 0 && controls[selected].off ? "MOSTRAR BOTÃO" : "OCULTAR BOTÃO";
        return kEditLabels[k];
    }
    /** An edit button's centre in pixels. */
    public float[] editButtonCentre(int k) { float[] b = editButton(k); return new float[] {(b[0] + b[2]) / 2, (b[1] + b[3]) / 2}; }
    private int editButtonAt(float x, float y) {
        for (int k = EDIT_DONE; k <= EDIT_HIDE; k++) {
            if (!editButtonOn(k)) continue;
            float[] b = editButton(k);
            if (x >= b[0] && x <= b[2] && y >= b[1] && y <= b[3]) return k;
        }
        return EDIT_NONE;
    }

    /** A finger went down in the edit mode (true = redraw). */
    public boolean editDown(int pointer, float x, float y) {
        if (!editing || pointer < 0 || pointer >= pointerControl.length) return false;
        float[] s = slider();
        if (s != null && TouchSizeSlider.hit(s, x, y)) {
            pointerSlider[pointer] = true;
            pointerControl[pointer] = -1;
            pointerEdit[pointer] = EDIT_NONE;
            sliderGrab = s;
            sliderId = controls[selected].id;
            sliderOff = new float[controls.length * 2];
            for (int i = 0; i < controls.length; i++) { sliderOff[2 * i] = controls[i].offX; sliderOff[2 * i + 1] = controls[i].offY; }
            setControlSize(sliderId, TouchSizeSlider.kFromT(TouchSizeSlider.tAt(s, x)));
            return true;
        }
        pointerEdit[pointer] = editButtonAt(x, y);
        int best = nearestControl(x, y, 1f);
        if (best < 0 && pointerEdit[pointer] == EDIT_NONE) best = nearestControl(x, y, 1.15f);
        pointerControl[pointer] = best;
        if (best < 0) {
            boolean hid = selected >= 0 && pointerEdit[pointer] == EDIT_NONE;
            if (hid) selected = -1;
            return pointerEdit[pointer] != EDIT_NONE || hid;
        }
        selected = cluster(controls[best].id) ? indexOf(A) : best;
        dragX0[pointer] = x; dragY0[pointer] = y;
        dragOffX0[pointer] = controls[best].offX; dragOffY0[pointer] = controls[best].offY;
        return true;
    }
    private int nearestControl(float x, float y, float slack) {
        int best = -1;
        float bestD = Float.MAX_VALUE;
        for (int i = 0; i < controls.length; i++) {
            Control c = controls[i];
            if (!visible(c) || !c.hit(x, y, slack)) continue;
            float d = (x - c.cx) * (x - c.cx) + (y - c.cy) * (y - c.cy);
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }
    /** A finger moved in the edit mode (true = a control moved). */
    public boolean editMove(int pointer, float x, float y) {
        if (editing && pointer >= 0 && pointer < pointerSlider.length && pointerSlider[pointer] && sliderId >= 0 && sliderGrab != null) {
            for (int i = 0; i < controls.length; i++) {
                Control o = controls[i];
                if (o.id != sliderId && !(cluster(sliderId) && cluster(o.id))) continue;
                o.offX = sliderOff[2 * i]; o.offY = sliderOff[2 * i + 1];
            }
            setControlSize(sliderId, TouchSizeSlider.kFromT(TouchSizeSlider.tAt(sliderGrab, x)));
            return true;
        }
        if (!editing || pointer < 0 || pointer >= pointerControl.length || pointerControl[pointer] < 0 || unit <= 0) return false;
        Control dragged = controls[pointerControl[pointer]];
        if (pointerEdit[pointer] != EDIT_NONE) {  // a tap on a button until the finger has really moved
            float mx = x - dragX0[pointer], my = y - dragY0[pointer], still = 0.025f * unit;
            if (mx * mx + my * my < still * still) return false;
            pointerEdit[pointer] = EDIT_NONE;
        }
        float ox = dragOffX0[pointer] + (x - dragX0[pointer]) / unit, oy = dragOffY0[pointer] + (y - dragY0[pointer]) / unit;
        for (Control c : controls) {
            if (c == dragged || (cluster(dragged.id) && cluster(c.id))) { c.offX = ox; c.offY = oy; }
        }
        place();
        return true;
    }
    /** A finger went up in the edit mode: the edit button tapped (TELA and OCULTAR are handled here), else EDIT_NONE. */
    public int editUp(int pointer, float x, float y) {
        if (!editing || pointer < 0 || pointer >= pointerControl.length) return EDIT_NONE;
        int k = pointerEdit[pointer] != EDIT_NONE && editButtonAt(x, y) == pointerEdit[pointer] ? pointerEdit[pointer] : EDIT_NONE;
        pointerEdit[pointer] = EDIT_NONE;
        pointerControl[pointer] = -1;
        pointerSlider[pointer] = false;
        if (k == EDIT_RESET) resetLayout();
        else if (k == EDIT_SET) { nextEditSet(); return EDIT_NONE; }
        else if (k == EDIT_HIDE) {
            if (selected >= 0) controls[selected].off = !controls[selected].off;
            return EDIT_NONE;
        }
        return k;
    }

    // ------------------------------------------------------------------ the saved layout
    // "ufc3 touch layout 2": set 0's lines first in the old form ("NAME dx dy", "SIZE NAME k": a build from before reads
    // them), then per set a "SET name" line and its "NAME dx dy", "SIZE NAME k", "HIDE NAME" lines.

    /** The moved controls as text (the file touch_layout.txt). */
    public String layoutText() {
        saveKey();
        StringBuilder sb = new StringBuilder("ufc3 touch layout 2\n");
        for (int s = 0; s < kSetCount; s++) {
            float[] v = store[s];
            if (v == null) continue;
            if (s != SET_FULL) sb.append("SET ").append(kSetNames[s]).append('\n');
            float dk = defaultK(s);
            for (int i = 0; i < controls.length; i++) {
                if (v[4 * i] == 0 && v[4 * i + 1] == 0) continue;
                sb.append(controls[i].name()).append(String.format(java.util.Locale.ROOT, " %.4f %.4f\n", v[4 * i], v[4 * i + 1]));
            }
            for (int i = 0; i < controls.length; i++) {
                if (v[4 * i + 2] == dk) continue;
                sb.append("SIZE ").append(controls[i].name()).append(String.format(java.util.Locale.ROOT, " %.4f\n", v[4 * i + 2]));
            }
            for (int i = 0; i < controls.length; i++) {
                if (v[4 * i + 3] != 0) sb.append("HIDE ").append(controls[i].name()).append('\n');
                else if (defaultOff(s, controls[i].id)) sb.append("SHOW ").append(controls[i].name()).append('\n');
            }
        }
        return sb.toString();
    }
    /** The default places as layoutText's text (null = the built-in ones). Call it before setLayoutText. */
    public void setDefaultText(String text) { base = parse(text); }
    /** Places the controls from layoutText's text (unknown names and broken lines are skipped; null = defaults). */
    public void setLayoutText(String text) {
        store = parse(text);
        if (text == null) for (int i = 0; i < kSetCount; i++) store[i] = base[i] == null ? null : base[i].clone();
        curKey = -1;
        sync();
        if (unit > 0) layout(width, height, sizePercent, opacityPercent);
    }
    private float[][] parse(String text) {
        float[][] store = new float[kSetCount][];
        if (text != null) {
            int s = SET_FULL;
            for (String line : text.split("\n")) {
                String[] f = line.trim().split("\\s+");
                if (f.length == 2 && f[0].equals("SET")) {
                    s = -1;
                    for (int i = 0; i < kSetCount; i++) if (!kSetNames[i].isEmpty() && kSetNames[i].equals(f[1])) s = i;
                    continue;
                }
                if (s < 0) continue;
                int idx = -1;
                String name = f.length == 3 && !f[0].equals("SIZE") ? f[0] : f.length >= 2 ? f[1] : "";
                for (int i = 0; i < controls.length; i++) if (controls[i].name().equals(name)) idx = i;
                if (idx < 0) continue;
                float[] v = store[s];
                if (v == null) v = store[s] = plainMoves(s);
                try {
                    if (f.length == 2 && f[0].equals("HIDE")) v[4 * idx + 3] = 1;
                    else if (f.length == 2 && f[0].equals("SHOW")) v[4 * idx + 3] = 0;
                    else if (f.length == 3 && f[0].equals("SIZE")) {
                        float k = Float.parseFloat(f[2]);
                        if (Float.isFinite(k)) v[4 * idx + 2] = TouchSizeSlider.clamp(k);
                    } else if (f.length == 3) {
                        float x = Float.parseFloat(f[1]), y = Float.parseFloat(f[2]);
                        if (Float.isFinite(x) && Float.isFinite(y)) {
                            v[4 * idx] = Math.max(-3f, Math.min(3f, x));
                            v[4 * idx + 1] = Math.max(-3f, Math.min(3f, y));
                        }
                    }
                } catch (NumberFormatException ignored) {
                }
            }
            float[] v0 = store[SET_FULL];  // set 0: the face buttons share A's size (sized as one)
            int a = indexOf(A);
            if (v0 != null) for (int i = 0; i < controls.length; i++) if (face(controls[i].id)) v0[4 * i + 2] = v0[4 * a + 2];
        }
        return store;
    }

    // ------------------------------------------------------------------ touches

    /** A finger went down / moved (true = the pad state changed). */
    public boolean down(int pointer, float x, float y) {
        if (pointer < 0 || pointer >= pointerControl.length) return false;
        int best = -1;
        float bestD = Float.MAX_VALUE;
        // The nearest shown control within reach (sticks and the d-pad reach further: thumbs land loosely).
        for (int i = 0; i < controls.length; i++) {
            Control c = controls[i];
            if (!visible(c)) continue;
            float slack = (c.id == LSTICK || c.id == RSTICK) ? 1.5f : 1.35f;
            if (!c.hit(x, y, slack)) continue;
            float d = (x - c.cx) * (x - c.cx) + (y - c.cy) * (y - c.cy);
            if (d < bestD) { bestD = d; best = i; }
        }
        pointerControl[pointer] = best;
        pointerX[pointer] = x;
        pointerY[pointer] = y;
        pointerX0[pointer] = x;
        pointerY0[pointer] = y;
        pointerT0[pointer] = System.nanoTime();
        pointerG[pointer] = G_NONE;
        if (best >= 0 && gestureFight()) {
            int id = controls[best].id;
            if (face(id)) pointerG[pointer] = G_PENDING;
            else if (id == RB) pointerG[pointer] = G_GUARD;
        }
        return update();
    }
    public boolean move(int pointer, float x, float y) {
        if (pointer < 0 || pointer >= pointerControl.length || pointerControl[pointer] < 0) return false;
        pointerX[pointer] = x;
        pointerY[pointer] = y;
        return update();
    }
    public boolean up(int pointer) {
        if (pointer < 0 || pointer >= pointerControl.length) return false;
        if (pointerControl[pointer] >= 0) {
            int g = pointerG[pointer], bit = 1 << controls[pointerControl[pointer]].id;
            long now = System.nanoTime();
            if (g == G_PENDING) {  // a tap shorter than the decision time: the plain strike, sent now as a short press
                resolve(pointer, now);
                g = pointerG[pointer];
            }
            if (g == G_PENDING) {
                pulses.add(new long[] {bit, 0, now, now + TAP_NS});
            } else if (g == G_PLAIN && now < pointerT0[pointer] + DECIDE_NS + TAP_NS) {  // held at least TAP_NS in all
                pulses.add(new long[] {bit, 0, now, pointerT0[pointer] + DECIDE_NS + TAP_NS});
            } else if (g == G_TEC || g == G_ALT) {  // the strike goes out after the modifier's lead even if the finger is gone
                long go = pointerModT[pointer] + LEAD_NS;
                if (now < go + TAP_NS) pulses.add(new long[] {bit, g == G_TEC ? 1 : 2, now, Math.max(go, now) + TAP_NS});
            }
        }
        pointerControl[pointer] = -1;
        pointerG[pointer] = G_NONE;
        return update();
    }
    /** All fingers gone (the view lost its touches). */
    public boolean cancel() {
        java.util.Arrays.fill(pointerControl, -1);
        java.util.Arrays.fill(pointerG, G_NONE);
        pulses.clear();
        return update();
    }

    /** Fight gestures: a pending strike finger becomes plain, TÉCNICO (drag down) or ALTURA (drag up). */
    private void resolve(int p, long now) {
        Control c = controls[pointerControl[p]];
        float dx = pointerX[p] - pointerX0[p], dy = pointerY[p] - pointerY0[p];
        float thr = Math.max(c.r * 0.45f, 0.025f * unit);
        if (Math.abs(dy) > thr && Math.abs(dy) > Math.abs(dx)) {
            pointerG[p] = dy > 0 ? G_TEC : G_ALT;
            pointerModT[p] = now;
            modEvents++;
        } else if (now - pointerT0[p] >= DECIDE_NS) {
            pointerG[p] = G_PLAIN;
        }
    }
    /** True while time alone can change the pad (a strike being decided, a modifier's lead, a short press running). */
    public boolean needsTick() {
        if (!pulses.isEmpty()) return true;
        long now = System.nanoTime();
        for (int p = 0; p < pointerControl.length; p++) {
            if (pointerControl[p] < 0) continue;
            if (pointerG[p] == G_PENDING) return true;
            if ((pointerG[p] == G_TEC || pointerG[p] == G_ALT) && now - pointerModT[p] < LEAD_NS) return true;
        }
        return false;
    }
    /** Re-reads the pad for the time-driven parts (TouchOverlay calls it each frame while needsTick()). True when it changed. */
    public boolean tick() { return update(); }
    /** The modifiers engaged so far (the overlay vibrates differently when this grows). */
    public int modEvents() { return modEvents; }

    /** Recomputes the pad from the fingers. True when something changed. */
    private boolean update() {
        int nb = 0;
        float nlx = 0, nly = 0, nrx = 0, nry = 0, nlt = 0, nrt = 0;
        long now = System.nanoTime();
        boolean guard = false;
        for (int p = 0; p < pointerControl.length; p++) {
            if (pointerControl[p] < 0) continue;
            Control c = controls[pointerControl[p]];
            float x = pointerX[p], y = pointerY[p];
            switch (pointerG[p]) {
                case G_PENDING:
                    resolve(p, now);
                    if (pointerG[p] == G_PENDING) continue;  // nothing sent until the gesture is known
                    if (pointerG[p] == G_PLAIN) { nb |= 1 << c.id; continue; }
                    // fall through: a modifier just engaged
                case G_TEC: case G_ALT:
                    if (pointerG[p] == G_TEC) nb |= 1 << LB; else nlt = 1;
                    if (now - pointerModT[p] >= LEAD_NS) nb |= 1 << c.id;  // the modifier first, then the strike
                    continue;
                case G_PLAIN:
                    nb |= 1 << c.id;  // held while the finger stays down, wherever it slides (a gesture, not a hit test)
                    continue;
                case G_GUARD: case G_GUARD_LOW: {
                    float dy = y - pointerY0[p], thr = Math.max(c.r * 0.45f, 0.025f * unit);
                    int g = pointerG[p];
                    if (g == G_GUARD && dy > thr) { g = G_GUARD_LOW; modEvents++; }
                    else if (g == G_GUARD_LOW && dy < thr * 0.5f) { g = G_GUARD; modEvents++; }
                    pointerG[p] = g;
                    if (g == G_GUARD_LOW) nrt = 1; else nb |= 1 << RB;
                    guard = true;
                    continue;
                }
                default:
                    break;
            }
            switch (c.id) {
                case LSTICK: case RSTICK: {
                    float dx = (x - c.cx) / c.r, dy = (y - c.cy) / c.r;
                    float len = (float) Math.sqrt(dx * dx + dy * dy);
                    if (len > 1) { dx /= len; dy /= len; }
                    if (c.id == LSTICK) { nlx = dx; nly = dy; } else { nrx = dx; nry = dy; }
                    break;
                }
                case DPAD: {
                    float dx = x - c.cx, dy = y - c.cy;
                    float dead = c.r * 0.22f;
                    if (dx * dx + dy * dy < dead * dead) break;
                    double a = Math.toDegrees(Math.atan2(dy, dx));  // 0 = right, 90 = down
                    if (a > -67.5 && a < 67.5) nb |= 1 << RIGHT;
                    if (a > 22.5 && a < 157.5) nb |= 1 << DOWN;
                    if (a > 112.5 || a < -112.5) nb |= 1 << LEFT;
                    if (a > -157.5 && a < -22.5) nb |= 1 << UP;
                    break;
                }
                case LT: if (c.hit(x, y, 1.6f)) nlt = 1; break;
                case RT: if (c.hit(x, y, 1.6f)) nrt = 1; break;
                default:
                    if (c.hit(x, y, 1.6f)) nb |= 1 << c.id;  // pressed while the finger is on it (sliding off lets go)
                    break;
            }
        }
        for (java.util.Iterator<long[]> it = pulses.iterator(); it.hasNext(); ) {
            long[] q = it.next();
            if (now >= q[3]) { it.remove(); continue; }
            if (q[1] == 1) nb |= 1 << LB; else if (q[1] == 2) nlt = 1;
            if (q[1] == 0 || now >= q[3] - TAP_NS) nb |= (int) q[0];
        }
        guardOn = guard;
        boolean changed = nb != buttons || nlx != lx || nly != ly || nrx != rx || nry != ry || nlt != lt || nrt != rt;
        buttons = nb; lx = nlx; ly = nly; rx = nrx; ry = nry; lt = nlt; rt = nrt;
        return changed;
    }

    /** The gesture each finger on a strike / the guard is doing, for the indicator: {x, y, r, kind} (1 TÉC, 2 ALT, 3 BAIXA). */
    private void drawGestureHints(Painter p) {
        for (int i = 0; i < pointerControl.length; i++) {
            if (pointerControl[i] < 0) continue;
            int g = pointerG[i];
            String word = g == G_TEC ? "TÉCNICO" : g == G_ALT ? "ALTURA" : g == G_GUARD_LOW ? "DEF. BAIXA" : null;
            if (word == null) continue;
            Control c = controls[pointerControl[i]];
            boolean upArrow = g == G_ALT;
            float size = 0.03f * unit * scale, ty = c.cy - c.r * 1.25f;
            float pad = size * 0.35f, hw = size * 0.32f * (word.length() + 2);
            int col = g == G_ALT ? 0xFFE8A23A : g == G_TEC ? 0xFFA06EE6 : 0xFF3B8EDE;
            p.roundRect(c.cx - hw, ty - size * 0.75f - pad, c.cx + hw, ty + size * 0.45f + pad, size * 0.5f, a(col, 1f) | 0xE0000000, true, 0);
            p.text((upArrow ? "▲ " : "▼ ") + Lang.t(word), c.cx, ty, size, 0xFFFFFFFF);
        }
    }

    public int buttons() { return buttons; }
    public float lx() { return lx; }
    public float ly() { return ly; }
    public float rx() { return rx; }
    public float ry() { return ry; }
    public float lt() { return lt; }
    public float rt() { return rt; }

    // ------------------------------------------------------------------ drawing

    private int a(int argb, float k) {
        int alpha8 = Math.round(((argb >>> 24) & 0xFF) * k * alpha);
        return (alpha8 << 24) | (argb & 0xFFFFFF);
    }
    /** A caption under a stick / the d-pad: a drop shadow, then white. */
    private void label(Painter p, String s, float cx, float cy, float size) {
        if (s.isEmpty()) return;
        float o = Math.max(1f, 0.07f * size);
        p.text(s, cx + o, cy + o, size, a(0xB3000000, 1f));
        p.text(s, cx, cy, size, a(0xF2FFFFFF, 1f));
    }
    private boolean pressed(Control c) {
        if (c.id == RB && gestureFight()) return guardOn;  // DEFESA: high or low
        return c.id == LT ? lt > 0 : c.id == RT ? rt > 0 : (buttons & (1 << c.id)) != 0;
    }

    public void draw(Painter p) {
        float stroke = Math.max(1.5f, 0.0055f * unit * scale);
        if (editing) p.roundRect(0, 0, width, height, 0, 0x73000000, true, 0);  // the game dimmed behind the edit mode
        for (Control c : controls) {
            Look lk = look(c.id);
            if (!visible(c)) continue;
            float saved = alpha;
            if (c.off) alpha *= 0.3f;  // hidden by the player: ghosted in the edit mode
            if (lk.cell < 0 || !drawArt(p, c, lk)) {
                drawPlain(p, c, stroke);
                if (!lk.word.isEmpty()) label(p, lk.word, c.cx, c.cy + c.r * 1.12f, 0.024f * unit * scale);
            }
            alpha = saved;
        }
        if (editing) drawEdit(p, stroke);
        else if (gestureFight()) drawGestureHints(p);
    }

    // The art from the atlas (the 2K15 anchors: buttons and sticks (160, 140) at r / 110, the d-pad (160, 160) at r / 148).
    private boolean drawArt(Painter p, Control c, Look lk) {
        switch (c.id) {
            case DPAD: {
                if (!p.image(C_DPAD, c.cx, c.cy, 160f, 160f, c.r / 148f, alpha)) return false;
                float half = c.r * 0.33f;
                for (int d : new int[] {UP, DOWN, LEFT, RIGHT}) {
                    if ((buttons & (1 << d)) == 0) continue;
                    float ox = d == LEFT ? -1 : d == RIGHT ? 1 : 0, oy = d == UP ? -1 : d == DOWN ? 1 : 0;
                    float x = c.cx + ox * c.r * 0.62f, y = c.cy + oy * c.r * 0.62f;
                    p.roundRect(x - half, y - half, x + half, y + half, 0.4f * half, a(0x59FFFFFF, 1f), true, 0);
                }
                label(p, lk.word, c.cx, c.cy + c.r * 1.12f, 0.024f * unit * scale);
                return true;
            }
            case LSTICK: case RSTICK: {
                float kx = c.id == LSTICK ? lx : rx, ky = c.id == LSTICK ? ly : ry;
                if (!p.image(C_STICK_BASE, c.cx, c.cy, 160f, 140f, c.r / 110f, alpha)) return false;
                float kr = c.r * 0.42f;
                float kcx = c.cx + kx * (c.r - 0.7f * kr), kcy = c.cy + ky * (c.r - 0.7f * kr);
                p.image(C_STICK_KNOB, kcx, kcy, 160f, 140f, kr / 60f, Math.min(1f, alpha + 0.2f));
                label(p, lk.word, c.cx, c.cy + c.r * 1.12f, 0.022f * unit * scale);
                return true;
            }
            default: {
                boolean on = pressed(c);
                if (!p.image(lk.cell, c.cx, c.cy, 160f, 140f, c.r / 110f * (on ? 0.92f : 1f), alpha)) return false;
                if (on) p.circle(c.cx, c.cy, c.r * 0.9f, a(0x4DFFFFFF, 1f), true, 0);
                if (!editing && gestureFight() && face(c.id)) {  // the gestures' hint, in any skin: ▲ altura, ▼ técnico
                    float ts = 0.022f * unit * scale, mx = c.cx - c.r * 0.86f;
                    label(p, "▲", mx, c.cy - c.r * 0.5f, ts);
                    label(p, "▼", mx, c.cy + c.r * 0.42f, ts);
                }
                return true;  // the caption is in the art
            }
        }
    }

    // The old vector look (set 0, or no atlas).
    private void drawPlain(Painter p, Control c, float stroke) {
        int line = a(0xE6FFFFFF, 1), pressedFill = a(0x55FFFFFF, 1);
        switch (c.id) {
            case LSTICK: case RSTICK: {
                boolean left = c.id == LSTICK;
                float kx = left ? lx : rx, ky = left ? ly : ry;
                p.circle(c.cx, c.cy, c.r, a(0x30FFFFFF, 1), true, 0);
                p.circle(c.cx, c.cy, c.r, a(0x99FFFFFF, 1), false, stroke);
                float kr = c.r * 0.45f;
                float kcx = c.cx + kx * (c.r - kr * 0.6f), kcy = c.cy + ky * (c.r - kr * 0.6f);
                p.circle(kcx, kcy, kr, a(0x66FFFFFF, 1), true, 0);
                p.circle(kcx, kcy, kr, line, false, stroke * 1.4f);
                break;
            }
            case DPAD: drawDpad(p, c, line, pressedFill, stroke); break;
            case A: case B: case X: case Y: {
                boolean on = pressed(c);
                p.circle(c.cx, c.cy, c.r, on ? a(c.color, 0.55f) : a(0x40000000, 1), true, 0);
                p.circle(c.cx, c.cy, c.r, a(c.color, 1), false, stroke * 1.2f);
                p.text(c.label, c.cx, c.cy, c.r * 0.95f, a(c.color, 1));
                break;
            }
            default: {
                boolean on = pressed(c);
                if (c.hw > 0) {
                    p.roundRect(c.cx - c.hw, c.cy - c.r, c.cx + c.hw, c.cy + c.r, c.r * 0.6f, on ? pressedFill : a(0x40000000, 1), true, 0);
                    p.roundRect(c.cx - c.hw, c.cy - c.r, c.cx + c.hw, c.cy + c.r, c.r * 0.6f, line, false, stroke);
                    p.text(c.label, c.cx, c.cy, c.r * (c.label.length() > 2 ? 0.8f : 1.0f), line);
                } else {
                    p.circle(c.cx, c.cy, c.r, on ? pressedFill : a(0x40000000, 1), true, 0);
                    p.circle(c.cx, c.cy, c.r, line, false, stroke);
                    p.text(c.label, c.cx, c.cy, c.r * (c.label.length() > 2 ? 0.5f : 0.8f), line);
                }
                break;
            }
        }
    }

    // The edit mode on top: an outline per control (yellow while dragged, red where it overlaps another control or the
    // edit buttons, blue when picked), a hint, the edit buttons. Not faded by the Opacity setting.
    private void drawEdit(Painter p, float stroke) {
        for (int i = 0; i < controls.length; i++) {
            Control c = controls[i];
            if (!visible(c)) continue;
            float[] q = box(c);
            boolean clash = false;
            for (int j = 0; j < controls.length && !clash; j++) {
                Control o = controls[j];
                if (j == i || !visible(o) || o.off || c.off || (cluster(c.id) && cluster(o.id))) continue;
                float[] b = box(o);
                clash = q[0] < b[2] && b[0] < q[2] && q[1] < b[3] && b[1] < q[3];
            }
            for (int k = EDIT_DONE; k <= EDIT_HIDE && !clash; k++) {
                if (!editButtonOn(k)) continue;
                float[] o = editButton(k);
                clash = q[0] < o[2] && o[0] < q[2] && q[1] < o[3] && o[1] < q[3];
            }
            boolean dragged = false;
            for (int pc : pointerControl) {
                if (pc < 0) continue;
                if (pc == i || (cluster(c.id) && cluster(controls[pc].id))) dragged = true;
            }
            boolean picked = selected >= 0 && (i == selected || (cluster(c.id) && cluster(controls[selected].id)));
            int color = dragged ? 0xFFFFD54A : clash ? 0xFFFF4D4D : picked ? 0xFF4AC8FF : 0x99FFFFFF;
            float pad = 0.012f * unit, hx = c.halfWidth() + pad, hy = c.r + pad;
            if (c.hw > 0) p.roundRect(c.cx - hx, c.cy - hy, c.cx + hx, c.cy + hy, hy * 0.6f, color, false, stroke * 1.3f);
            else p.circle(c.cx, c.cy, c.r + pad, color, false, stroke * 1.3f);
        }
        p.text("ARRASTE PARA MOVER, TOQUE PARA MUDAR O TAMANHO", width / 2, height / 2 - 0.22f * unit, 0.036f * unit, 0xFFFFFFFF);
        for (int k = EDIT_DONE; k <= EDIT_HIDE; k++) {
            if (!editButtonOn(k)) continue;
            float[] r = editButton(k);
            boolean down = false;
            for (int pe : pointerEdit) down |= pe == k;
            int fill = k == EDIT_DONE ? (gold ? (down ? 0xFFB8891F : 0xFF80600F) : down ? 0xFFBF2630 : 0xFF8C1C21) : (down ? 0xFF4A4E57 : 0xE62A2D33);
            float rad = (r[3] - r[1]) * 0.3f;
            p.roundRect(r[0], r[1], r[2], r[3], rad, fill, true, 0);
            p.roundRect(r[0], r[1], r[2], r[3], rad, 0xE6FFFFFF, false, stroke);
            p.text(editLabel(k), (r[0] + r[2]) / 2, (r[1] + r[3]) / 2, 0.032f * unit, 0xFFFFFFFF);
        }
        float[] s = slider();
        if (s != null) TouchSizeSlider.draw(p, s, controls[selected].k, stroke);
    }
    private static float[] box(Control c) {
        float hx = c.halfWidth();
        return new float[] {c.cx - hx, c.cy - c.r, c.cx + hx, c.cy + c.r};
    }

    private void drawDpad(Painter p, Control c, int line, int pressedFill, float stroke) {
        float arm = c.r, half = c.r * 0.34f;
        int[] dirs = {UP, DOWN, LEFT, RIGHT};
        for (int d : dirs) {
            float l, t, r, b;
            switch (d) {
                case UP: l = c.cx - half; r = c.cx + half; t = c.cy - arm; b = c.cy - half; break;
                case DOWN: l = c.cx - half; r = c.cx + half; t = c.cy + half; b = c.cy + arm; break;
                case LEFT: l = c.cx - arm; r = c.cx - half; t = c.cy - half; b = c.cy + half; break;
                default: l = c.cx + half; r = c.cx + arm; t = c.cy - half; b = c.cy + half; break;
            }
            boolean on = (buttons & (1 << d)) != 0;
            p.roundRect(l, t, r, b, half * 0.25f, on ? pressedFill : a(0x40000000, 1), true, 0);
        }
        float[][] pts = {
            {c.cx - half, c.cy - arm}, {c.cx + half, c.cy - arm}, {c.cx + half, c.cy - half}, {c.cx + arm, c.cy - half},
            {c.cx + arm, c.cy + half}, {c.cx + half, c.cy + half}, {c.cx + half, c.cy + arm}, {c.cx - half, c.cy + arm},
            {c.cx - half, c.cy + half}, {c.cx - arm, c.cy + half}, {c.cx - arm, c.cy - half}, {c.cx - half, c.cy - half}};
        for (int i = 0; i < pts.length; i++) {
            float[] q0 = pts[i], q1 = pts[(i + 1) % pts.length];
            p.line(q0[0], q0[1], q1[0], q1[1], line, stroke);
        }
    }
}
