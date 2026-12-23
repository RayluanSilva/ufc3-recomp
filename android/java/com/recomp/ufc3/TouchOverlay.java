// wwe2k14 Android port (Session 71, ANDROID_PLAN F1): the touch controls drawn over the game. TouchPad does the layout,
// drawing and touch logic; this view hands it a Canvas and the touches, and sends the pad state to the game library
// (src/android_touch.h: an SDL virtual pad). Shown always, never, or (automatic) only while no controller is
// connected - the launcher's choice; size, opacity and vibrate-on-press come from there too.
//
// Session 74: the controls' places come from touch_layout.txt in the app's files folder (TouchPad.layoutText), and
// startEdit() lets the player drag them (in a game: Back -> MOVE TOUCH CONTROLS; from the launcher: TouchEditActivity,
// where the view is standalone: always shown, no game to send the pad to). DONE writes the file, CANCEL leaves it.
package com.recomp.ufc3;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.hardware.input.InputManager;
import android.os.Handler;
import android.os.Looper;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public class TouchOverlay extends View implements InputManager.InputDeviceListener {
    private static final String TAG = "wwe2k14";
    public static final int MODE_AUTO = 0, MODE_ALWAYS = 1, MODE_OFF = 2;

    // libmain.so (src/android_touch.h). nativeSetActive is false until the game's input system has started SDL's
    // joysticks; the view tries again until it takes.
    static native boolean nativeSetActive(boolean on);
    // Session 95 (LADDER): real pads the game's input driver opened (-1 = not known yet).
    static native int nativeRealPads();
    static native void nativeUpdate(int buttons, float lx, float ly, float rx, float ry, float lt, float rt);
    // Lane 292 (the music picker, src/music_picker_ui.cpp): true while the game's own list is on the screen. The on-screen buttons hide
    // then so the touches reach the picker (rows, play buttons, CANCEL, drag to scroll); they come back when it closes.
    static native boolean nativePickerOpen();
    // Lane 297b: true only when the game was started with custom music on (the picker can exist at all); one flag lookup per pass.
    static native boolean nativePickerPossible();
    // ufc3 (2026-12-07): the touch set for the screen the game is on (src/screen_navi.cpp; TouchPad.SET_*).
    static native long nativeContext();

    private static int screenSet() {
        try {
            return (int) nativeContext();
        } catch (UnsatisfiedLinkError e) {
            return TouchPad.SET_FULL;
        }
    }

    private static boolean pickerPossible() {
        try {
            return nativePickerPossible();
        } catch (UnsatisfiedLinkError e) {
            return false;
        }
    }

    private static boolean pickerOpen() {
        try {
            return nativePickerOpen();
        } catch (UnsatisfiedLinkError e) {
            return false;  // a library without the picker (and the standalone editor): never hides
        }
    }

    /** Told when the edit mode ends (saved = DONE, else CANCEL / Back). */
    public interface EditListener { void onEditEnded(boolean saved); }

    private final TouchPad pad = new TouchPad();
    private final int mode, size, opacity;
    private final boolean vibrate, standalone;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final CanvasPainter painter;
    // ufc3: per-screen buttons (the launcher's "Botões por tela"; off = always the full set). lastSet for the log.
    private final boolean perScreen;
    private int lastSet = -1;
    // The LUTA | MENU switch at the top centre: forced = the scheme picked by hand (-1 = the game's screen decides). It lasts until
    // the game's own scheme changes (the next screen), so a wrong guess can be fixed and the automatic choice comes back by itself.
    private int forced = -1, autoScheme = -1, switchPointer = -1;
    private final RectF switchRect = new RectF();
    private final Paint switchPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private boolean shown, active, hold;  // hold: hidden only for the music picker or the menu touch (S114 PADVIS), the virtual pad stays attached (neutral)
    private EditListener editListener;
    // S114 PADVIS: the corner icon (src/touch_padvis.h decides what shows); null in the standalone editor. GameActivity adds it above this view.
    private final PadToggle toggle;

    private final boolean reborn;  // whose places are read and saved

    public TouchOverlay(Context context, int mode, int size, int opacity, boolean vibrate) {
        this(context, mode, size, opacity, vibrate, false);
    }

    /** standalone: the launcher's editor (always shown, never talks to the game library). */
    public TouchOverlay(Context context, int mode, int size, int opacity, boolean vibrate, boolean standalone) {
        super(context);
        this.mode = mode;
        this.size = size;
        this.opacity = opacity;
        this.vibrate = vibrate;
        this.standalone = standalone;
        toggle = standalone ? null : new PadToggle(context, this::onToggleTap);
        painter = new CanvasPainter(context);
        perScreen = !standalone && context.getSharedPreferences("opcoes", Context.MODE_PRIVATE).getBoolean("touch_context", true);
        // 2026-12-19: the launcher's "Gestos na luta" (strike drag down / up = TÉCNICO / ALTURA, one DEFESA button). Before the layout is
        // read: the fight's layout key depends on it.
        TouchPad.setFightGestures(context.getSharedPreferences("opcoes", Context.MODE_PRIVATE).getBoolean("touch_fight_gestures", true));
        reborn = ModFolder.rebornOn(context.getSharedPreferences("opcoes", Context.MODE_PRIVATE));
        pad.setGold(reborn);
        pad.setDefaultText(readDefaultLayout(context));
        pad.setLayoutText(readLayout(context, reborn));
        setFocusable(false);
        setVisibility(GONE);  // updateShown shows it when wanted
        if (!standalone) {
            InputManager im = (InputManager) context.getSystemService(Context.INPUT_SERVICE);
            if (im != null) im.registerInputDeviceListener(this, handler);
        }
        updateShown();
    }

    public void release() {
        if (!standalone) {
            InputManager im = (InputManager) getContext().getSystemService(Context.INPUT_SERVICE);
            if (im != null) im.unregisterInputDeviceListener(this);
        }
        handler.removeCallbacksAndMessages(null);
    }

    // ------------------------------------------------------------------ the saved layout and the edit mode

    // Undisputed Reborn has its own places (touch_layout_reborn.txt). Until the player saves them it uses the original game's,
    // so its default places need a file that says so (DEFAULT_PLACES).
    private static final String DEFAULT_PLACES = "default\n";
    /** The saved places of the original game or of Undisputed Reborn. */
    static File layoutFile(Context c, boolean reborn) {
        File files = c.getExternalFilesDir(null);
        return new File(files != null ? files : c.getFilesDir(), reborn ? "touch_layout_reborn.txt" : "touch_layout.txt");
    }
    /** The launcher's reset: the default places for one of the two games. False = the file could not be changed. */
    static boolean resetLayout(Context c, boolean reborn) {
        File f = layoutFile(c, reborn);
        return reborn ? writeFile(f, DEFAULT_PLACES) : !f.isFile() || f.delete();
    }
    private static String readLayout(Context c, boolean reborn) {
        File f = layoutFile(c, reborn);
        if (reborn && !f.isFile()) f = layoutFile(c, false);
        if (!f.isFile()) return null;
        try {
            String text = new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8);
            return text.equals(DEFAULT_PLACES) ? null : text;
        } catch (Exception e) {
            Log.w(TAG, "touch controls: cannot read " + f, e);
            return null;
        }
    }
    // The app's default places (null = TouchPad's built-in ones).
    private static String readDefaultLayout(Context c) {
        try (java.io.InputStream in = c.getAssets().open("touch_layout_default.txt")) {
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();  // readAllBytes needs API 33
            byte[] buf = new byte[4096];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            return new String(out.toByteArray(), StandardCharsets.UTF_8);
        } catch (Exception e) {
            Log.w(TAG, "touch controls: no default layout in the app", e);
            return null;
        }
    }
    // The file replaced whole (a .part then a rename); no file when every control is at its default place.
    private void writeLayout() {
        if (!pad.moved()) {
            if (!resetLayout(getContext(), reborn)) Log.w(TAG, "touch controls: cannot reset the layout");
            Log.i(TAG, "touch controls: default places");
            return;
        }
        if (writeFile(layoutFile(getContext(), reborn), pad.layoutText())) Log.i(TAG, "touch controls: layout saved\n" + pad.layoutText());
    }
    private static boolean writeFile(File f, String text) {
        File part = new File(f.getPath() + ".part");
        try (FileOutputStream out = new FileOutputStream(part)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.w(TAG, "touch controls: cannot write " + part, e);
            return false;
        }
        try {
            Files.move(part.toPath(), f.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
            return true;
        } catch (Exception e) {
            Log.w(TAG, "touch controls: cannot rename " + part, e);
            return false;
        }
    }

    /** True while the controls are on the screen (the game's Back menu offers moving them only then). */
    public boolean controlsShown() { return shown && !portrait; }

    /** S114 PADVIS: the corner icon's view (GameActivity adds it over this one); null in the standalone editor. */
    public View toggle() { return toggle; }

    // The icon was tapped: the game library flips the pad for the menus / the pause, then the pass shows or holds it.
    private void onToggleTap() {
        PadToggle.poll(true);
        if (vibrate) buzz();
        updateShown();
    }
    public boolean editing() { return pad.editing(); }

    /** The edit mode: drags move the controls; nothing reaches the game until it ends. */
    public void startEdit(EditListener listener) {
        if (pad.editing()) return;
        editListener = listener;
        pad.startEdit();
        sendPad();
        Log.i(TAG, "touch controls: edit mode");
        invalidate();
    }
    /** Ends the edit mode without keeping the changes (Back while editing). */
    public void cancelEdit() { endEdit(false); }

    private void endEdit(boolean save) {
        if (!pad.editing()) return;
        pad.endEdit(save);
        if (save) writeLayout();
        Log.i(TAG, "touch controls: edit mode " + (save ? "done" : "cancelled"));
        invalidate();
        updateShown();
        EditListener l = editListener;
        editListener = null;
        if (l != null) l.onEditEnded(save);
    }

    private void sendPad() {
        if (standalone) return;
        try {
            if (gestures()) {
                // Gesture mode: no drawn controls; only the pulse being pressed (G_LT / G_RT are the triggers).
                int g = gestureDown;
                nativeUpdate(g & 0xFFFF, 0, 0, 0, 0, (g & G_LT) != 0 ? 1f : 0f, (g & G_RT) != 0 ? 1f : 0f);
                return;
            }
            nativeUpdate(pad.buttons(), pad.lx(), pad.ly(), pad.rx(), pad.ry(), pad.lt(), pad.rt());
        } catch (UnsatisfiedLinkError ignored) {
        }
    }

    /**
     * Session 95 (LADDER): hide the touch controls only when the game's input driver really opened a pad. Android lists devices the
     * game cannot use (an unmapped pad, a keyboard with gamepad buttons); the old check hid the touch controls for them and left no
     * controls at all. Before the game's input is up (-1), or without the native library (the standalone editor), Android's list decides
     * only for the editor; in the game the controls stay shown until the driver says a pad opened.
     */
    private boolean padOpened() {
        try {
            return nativeRealPads() > 0;
        } catch (UnsatisfiedLinkError e) {
            return controllerConnected();
        }
    }

    /** A real controller (not the phone's own buttons, not a virtual device). */
    static boolean controllerConnected() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if ((s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private final Runnable recheck = this::updateShown;  // Session 95 (LADDER): 1 Hz in automatic mode

    private void updateShown() {
        // (Kept on the screen while editing, even if a controller connects meanwhile.)
        boolean want = standalone || pad.editing() || mode == MODE_ALWAYS || (mode == MODE_AUTO && !(controllerConnected() && padOpened()));
        // S114 PADVIS: the menu touch (src/touch_padvis.h) hides the controls on the menus until the corner icon brings them back, keeps them
        // in a match and in the pause (the icon hides them there). Hidden that way the virtual pad stays attached and neutral, as for the
        // music picker below (a touch-only phone's only pad).
        final boolean base = want;
        final int vis = standalone || pad.editing() ? PadToggle.PAD : PadToggle.poll(false);
        boolean menuHide = false;
        if (want && (vis & PadToggle.PAD) == 0) {
            want = false;
            menuHide = true;
        }
        // Lane 292: the music picker takes the touches. Lane 297b: the virtual pad stays attached meanwhile (on a touch-only phone it is the
        // only pad: detaching it reads as "controller disconnected"); the picker's PadGate zeroes what the guest sees, we send neutral.
        final boolean possible = !standalone && pickerPossible();
        final boolean pickerUp = possible && !pad.editing() && pickerOpen();
        boolean pickerHide = false;
        if (want && pickerUp) {
            want = false;
            pickerHide = true;
        }
        if (!standalone && mode != MODE_OFF) {
            // Automatic mode: the native pad count changes without any Android event. Lane 297b: the picker opens / closes without one.
            // S114 PADVIS: the game's menus / match / pause change without one too: look again every 200 ms.
            handler.removeCallbacks(recheck);
            handler.postDelayed(recheck, 200);
        }
        if (want != shown) {
            shown = want;
            setVisibility(shown ? VISIBLE : GONE);
            Log.i(TAG, "touch controls " + (shown ? "shown" : "hidden") + " (mode " + mode + ")");
            if (!shown) pad.cancel();
            updateExclusion();  // Session 100: Back from the edges whenever the controls are not on the screen
        }
        final boolean holdNow = pickerHide || menuHide;
        if (holdNow != hold) {
            hold = holdNow;
            if (hold) pad.cancel();
        }
        syncActive();
        if (hold) sendPad();  // a neutral state
        // S114 PADVIS: the corner icon (only where the controls could show at all: not with a real controller, not over the music picker, not
        // while editing), clear of the controls while they are drawn; and the game library told whether they are on the screen.
        if (toggle != null)
            toggle.update(base && !pad.editing() && !pickerUp && (vis & PadToggle.ICON) != 0, shown && !portrait ? pad.boxes() : null);
        if (!standalone) PadToggle.padOnScreen(shown && !portrait);
        updateSet();
    }

    // ufc3: the buttons for the screen the game is on (looked at with the 200 ms pass above).
    private void updateSet() {
        int s = perScreen ? screenSet() : TouchPad.SET_FULL;
        int scheme = s == TouchPad.SET_FIGHT || s == TouchPad.SET_FULL ? s : TouchPad.SET_MENU;  // as TouchPad.setSet maps it
        if (scheme != autoScheme) {
            autoScheme = scheme;
            forced = -1;
        }
        if (forced >= 0) s = forced;
        if (s != lastSet) {
            lastSet = s;
            Log.i(TAG, "touch controls: set " + (s >= 0 && s < TouchPad.kSetNames.length ? TouchPad.kSetNames[s] : "?"));
        }
        final boolean g = gestures();
        if (g != lastGestures) {
            lastGestures = g;
            Log.i(TAG, "touch controls: " + (g ? "gestures (no buttons)" : "buttons"));
            pad.cancel();
            gestureReset();
            if (shown && !hold) sendPad();
            updateExclusion();
            invalidate();
        }
        if (pad.setSet(s)) {
            if (shown && !hold) sendPad();
            invalidate();
        }
    }

    // ------------------------------------------------------------------ gesture mode (every screen but the fight)
    // ufc3 (2026-12-19): the buttons show only while fighting. Everywhere else (menus, fighter select, the creator, the pause, the
    // cinematics) the screen itself is the control: the game has no cursor, so each gesture becomes a short press on the virtual pad.
    //   tap = A (confirm)       2-finger tap = B (back)       3-finger tap = Y       long press = START       2-finger long press = X
    //   swipe = d-pad in that direction (keep dragging: one more step per stretch)
    //   2-finger swipe left/right = LB/RB (tabs), up/down = LT/RT (pages)
    // The LUTA | MENU switch stays at the top centre: on a menu it brings the menu buttons back (and takes them away again).
    private static final int G_A = 1, G_B = 1 << 1, G_X = 1 << 2, G_Y = 1 << 3, G_START = 1 << 6, G_LB = 1 << 9, G_RB = 1 << 10,
            G_UP = 1 << 11, G_DOWN = 1 << 12, G_LEFT = 1 << 13, G_RIGHT = 1 << 14, G_LT = 1 << 16, G_RT = 1 << 17;
    private static final long PRESS_MS = 90, GAP_MS = 60, LONG_MS = 500, TAP_MS = 350;
    private boolean lastGestures;
    private int gestureDown;                                   // the pulse held on the pad right now
    private final java.util.ArrayDeque<Integer> pulses = new java.util.ArrayDeque<>();
    private boolean pulsing;
    private int gPointers;                                     // most fingers down at once in this gesture
    private boolean gFired, gCancelled;
    private long gStart;
    private float gBaseX, gBaseY;

    /** True when touches are gestures instead of drawn buttons. */
    private boolean gestures() {
        if (standalone || !perScreen || pad.editing() || forced >= 0) return false;
        return autoScheme != TouchPad.SET_FIGHT && autoScheme != TouchPad.SET_FULL && autoScheme >= 0;
    }

    private void pulse(int bits) {
        if (pulses.size() >= 4) return;  // a fast drag must not queue up a long tail
        pulses.add(bits);
        if (vibrate) buzz();
        if (!pulsing) nextPulse();
    }

    private final Runnable releasePulse = () -> {
        gestureDown = 0;
        sendPad();
        handler.postDelayed(this::nextPulse, GAP_MS);
    };

    private void nextPulse() {
        Integer b = pulses.poll();
        if (b == null || !gestures() || !shown) {
            pulsing = false;
            pulses.clear();
            return;
        }
        pulsing = true;
        if (!active) syncActive();
        gestureDown = b;
        sendPad();
        handler.postDelayed(releasePulse, PRESS_MS);
    }

    private void gestureReset() {
        handler.removeCallbacks(longPress);
        handler.removeCallbacks(releasePulse);
        pulses.clear();
        pulsing = false;
        gestureDown = 0;
        gPointers = 0;
        gFired = gCancelled = false;
    }

    private final Runnable longPress = () -> {
        if (gFired || gCancelled || gPointers == 0) return;
        gFired = true;
        pulse(gPointers >= 2 ? G_X : G_START);
    };

    private void centroid(MotionEvent e, int skip, float[] out) {
        float x = 0, y = 0;
        int n = 0;
        for (int i = 0; i < e.getPointerCount(); i++) {
            if (i == skip || e.getPointerId(i) == switchPointer) continue;
            x += e.getX(i);
            y += e.getY(i);
            n++;
        }
        out[0] = n > 0 ? x / n : 0;
        out[1] = n > 0 ? y / n : 0;
    }
    private final float[] gc = new float[2];

    private boolean onGestureTouch(MotionEvent e) {
        final int action = e.getActionMasked();
        final float step = 0.08f * Math.min(getWidth(), getHeight());  // ~86 px on a 1080p screen
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int i = e.getActionIndex();
                if (switchPointer < 0 && onSwitch(e.getX(i), e.getY(i))) {
                    switchPointer = e.getPointerId(i);
                    invalidate();
                    break;
                }
                if (action == MotionEvent.ACTION_DOWN || gPointers == 0) {
                    gPointers = 0;
                    gFired = gCancelled = false;
                    gStart = e.getEventTime();
                }
                int fingers = e.getPointerCount() - (switchPointer >= 0 ? 1 : 0);
                gPointers = Math.max(gPointers, fingers);
                centroid(e, -1, gc);
                gBaseX = gc[0];
                gBaseY = gc[1];
                handler.removeCallbacks(longPress);
                if (!gFired) handler.postDelayed(longPress, LONG_MS);
                break;
            }
            case MotionEvent.ACTION_MOVE: {
                if (gPointers == 0 || gCancelled) break;
                centroid(e, -1, gc);
                float dx = gc[0] - gBaseX, dy = gc[1] - gBaseY;
                if (Math.abs(dx) < step && Math.abs(dy) < step) break;
                handler.removeCallbacks(longPress);
                boolean horiz = Math.abs(dx) >= Math.abs(dy);
                int bits;
                if (gPointers >= 2) {
                    if (gFired) break;  // one tab / page per two-finger swipe
                    bits = horiz ? (dx > 0 ? G_RB : G_LB) : (dy > 0 ? G_RT : G_LT);
                } else {
                    bits = horiz ? (dx > 0 ? G_RIGHT : G_LEFT) : (dy > 0 ? G_DOWN : G_UP);
                }
                gFired = true;
                gBaseX = gc[0];
                gBaseY = gc[1];
                pulse(bits);
                break;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int i = e.getActionIndex();
                if (e.getPointerId(i) == switchPointer) {
                    switchPointer = -1;
                    if (onSwitch(e.getX(i), e.getY(i))) flipScheme();
                    else invalidate();
                    break;
                }
                if (action == MotionEvent.ACTION_UP || e.getPointerCount() - 1 - (switchPointer >= 0 ? 1 : 0) <= 0) {
                    handler.removeCallbacks(longPress);
                    if (!gFired && !gCancelled && gPointers > 0 && e.getEventTime() - gStart <= TAP_MS)
                        pulse(gPointers >= 3 ? G_Y : gPointers == 2 ? G_B : G_A);
                    gPointers = 0;
                } else {
                    // a finger lifted while others stay: the base moves to the remaining fingers' centre
                    centroid(e, i, gc);
                    gBaseX = gc[0];
                    gBaseY = gc[1];
                }
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                handler.removeCallbacks(longPress);
                if (switchPointer >= 0) { switchPointer = -1; invalidate(); }
                gCancelled = true;
                gPointers = 0;
                break;
            default:
                break;
        }
        return true;
    }

    // Attach / remove the game's virtual pad to match; retried every second until the game's input is up.
    private final Runnable retry = this::syncActive;
    private void syncActive() {
        handler.removeCallbacks(retry);
        final boolean target = shown || hold;
        if (standalone || target == active) return;
        try {
            if (nativeSetActive(target) || !target) active = target;
        } catch (UnsatisfiedLinkError e) {
            Log.w(TAG, "touch controls: the game library is not loaded yet");
        }
        if (target != active) handler.postDelayed(retry, 1000);
    }

    @Override public void onInputDeviceAdded(int id) { updateShown(); }
    @Override public void onInputDeviceRemoved(int id) { updateShown(); }
    @Override public void onInputDeviceChanged(int id) { updateShown(); }

    // The layout is for a landscape screen only; while the view is taller than wide (a moment during rotation) it draws
    // nothing and lets touches through.
    private boolean portrait;

    // Session 95 (LADDER, plan item 13): the edge swipe that means Back (gesture navigation) must not fire from a thumb on the left or
    // right controls. Session 100 (Jarrod, 2026-11-11: "something we lost in the 0.3.0 version: the ability to escape back to the
    // launcher with a back input, aka swiping the left side of the screen"): the full-height strips took Back away from the whole edge,
    // controls shown or not. Now only while the controls are on the screen, and only the lower part of each edge where the stick and the
    // buttons sit: the upper part of either edge is Back again.
    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        super.onLayout(changed, l, t, r, b);
        if (changed) updateExclusion();
    }

    private void updateExclusion() {
        if (android.os.Build.VERSION.SDK_INT < 29) return;
        java.util.ArrayList<android.graphics.Rect> rects = new java.util.ArrayList<>();
        int w = getWidth(), h = getHeight();
        if (shown && !portrait && !gestures() && w > 0 && h > 0) {
            int edge = Math.round(48 * getResources().getDisplayMetrics().density);
            int top = h - Math.round(h * 0.4f);
            rects.add(new android.graphics.Rect(0, top, edge, h));
            rects.add(new android.graphics.Rect(w - edge, top, w, h));
        }
        setSystemGestureExclusionRects(rects);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        portrait = h > w;
        if (portrait) pad.cancel();
        else pad.layout(w, h, size, opacity);
        updateExclusion();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (portrait) return;
        painter.canvas = canvas;
        if (!gestures()) pad.draw(painter);
        if (!standalone && !pad.editing()) drawSwitch(canvas);
    }

    // ------------------------------------------------------------------ the fight / menu switch
    // A round button at the top centre (between START and BACK) with a swap icon (two opposite arrows); its fill tells the scheme on
    // the screen (red = LUTA, blue = MENU). A tap flips to the other scheme.
    private boolean placeSwitch() {
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0 || h > w) return false;
        float unit = Math.min(h, w / TouchPad.kMinAspect), r = 0.03f * unit, cy = 0.06f * unit;  // 2026-12-19: smaller (was 0.045 / 0.075)
        switchRect.set(w / 2f - r, cy - r, w / 2f + r, cy + r);
        return true;
    }

    private boolean onSwitch(float x, float y) {
        if (standalone || pad.editing() || !placeSwitch()) return false;
        float dx = x - switchRect.centerX(), dy = y - switchRect.centerY(), reach = switchRect.width() * 0.5f * 2.1f;  // the touch area as before the smaller drawing
        return dx * dx + dy * dy <= reach * reach;
    }

    private void flipScheme() {
        // Off the fight: gestures <-> the menu buttons. In the fight: as before (fight <-> menu buttons).
        if (gestures()) forced = TouchPad.SET_MENU;
        else if (forced >= 0 && perScreen && autoScheme != TouchPad.SET_FIGHT && autoScheme != TouchPad.SET_FULL) forced = -1;
        else forced = pad.set() == TouchPad.SET_FIGHT ? TouchPad.SET_MENU : TouchPad.SET_FIGHT;
        if (forced < 0) {
            Log.i(TAG, "touch controls: switch -> gestures");
            updateSet();
            invalidate();
            return;
        }
        Log.i(TAG, "touch controls: switch -> " + TouchPad.kSetNames[forced]);
        updateSet();
        invalidate();
    }

    private void drawSwitch(Canvas canvas) {
        if (!placeSwitch()) return;
        float cx = switchRect.centerX(), cy = switchRect.centerY(), r = switchRect.width() / 2f;
        boolean fight = pad.set() == TouchPad.SET_FIGHT, pressed = switchPointer >= 0;
        // 2026-12-19: faint when idle (fill ~25%, outline and icon ~40% of the pad's opacity); full only while pressed.
        int full = Math.max(0x50, Math.min(0xFF, opacity * 255 / 100));
        int alpha = pressed ? full : full * 0x66 / 0xFF;
        switchPaint.setStyle(Paint.Style.FILL);
        switchPaint.setColor((pressed ? full * 0xA0 / 0xFF : full * 0x40 / 0xFF) << 24 | (fight ? 0xE5533D : 0x3B8EDE));
        canvas.drawCircle(cx, cy, r, switchPaint);
        switchPaint.setStyle(Paint.Style.STROKE);
        switchPaint.setStrokeCap(Paint.Cap.ROUND);
        switchPaint.setStrokeJoin(Paint.Join.ROUND);
        switchPaint.setStrokeWidth(r * 0.08f);
        switchPaint.setColor(alpha << 24 | 0xFFFFFF);
        canvas.drawCircle(cx, cy, r, switchPaint);
        // The swap icon: an arrow to the right above, an arrow to the left below.
        float aw = r * 0.48f, gap = r * 0.22f, head = r * 0.2f;
        switchPaint.setStrokeWidth(r * 0.11f);
        float y1 = cy - gap, y2 = cy + gap;
        canvas.drawLine(cx - aw, y1, cx + aw, y1, switchPaint);
        canvas.drawLine(cx + aw, y1, cx + aw - head, y1 - head, switchPaint);
        canvas.drawLine(cx + aw, y1, cx + aw - head, y1 + head, switchPaint);
        canvas.drawLine(cx + aw, y2, cx - aw, y2, switchPaint);
        canvas.drawLine(cx - aw, y2, cx - aw + head, y2 - head, switchPaint);
        canvas.drawLine(cx - aw, y2, cx - aw + head, y2 + head, switchPaint);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (!shown || portrait) return false;
        if (pad.editing()) return onEditTouch(e);
        if (gestures()) return onGestureTouch(e);
        int before = pad.buttons(), mods = pad.modEvents();
        boolean changed = false;
        int action = e.getActionMasked();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int i = e.getActionIndex();
                if (switchPointer < 0 && onSwitch(e.getX(i), e.getY(i))) {
                    switchPointer = e.getPointerId(i);  // the switch's finger: never a control's
                    invalidate();
                    break;
                }
                changed = pad.down(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    if (e.getPointerId(i) == switchPointer) continue;
                    changed |= pad.move(e.getPointerId(i), e.getX(i), e.getY(i));
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int i = e.getActionIndex();
                if (e.getPointerId(i) == switchPointer) {
                    switchPointer = -1;
                    if (onSwitch(e.getX(i), e.getY(i))) flipScheme();  // a tap: lifted on the switch
                    else invalidate();
                    break;
                }
                changed = pad.up(e.getPointerId(i));
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                if (switchPointer >= 0) { switchPointer = -1; invalidate(); }
                changed = pad.cancel();
                break;
            default:
                break;
        }
        if (changed) {
            if (!active) syncActive();
            sendPad();
            if (vibrate && pad.modEvents() != mods) buzz(30);  // a gesture's modifier: a longer pulse than a press
            else if (vibrate && (pad.buttons() & ~before) != 0) buzz();
            invalidate();
        }
        scheduleTick();
        return true;
    }

    // Fight gestures: a strike is sent only once its gesture is known (~55 ms, or at once on a drag), a modifier leads its strike and a
    // short tap is held for 80 ms by itself, so the pad is read again every frame while the pad says time can change it.
    private boolean tickScheduled;
    private final Runnable ticker = new Runnable() {
        @Override public void run() {
            tickScheduled = false;
            if (!shown) return;
            int before = pad.buttons(), mods = pad.modEvents();
            if (pad.tick()) {
                if (!active) syncActive();
                sendPad();
                if (vibrate && pad.modEvents() != mods) buzz(30);
                else if (vibrate && (pad.buttons() & ~before) != 0) buzz();
                invalidate();
            }
            scheduleTick();
        }
    };
    private void scheduleTick() {
        if (tickScheduled || !pad.needsTick()) return;
        tickScheduled = true;
        handler.postDelayed(ticker, 8);
    }

    private boolean onEditTouch(MotionEvent e) {
        boolean redraw = false;
        int done = TouchPad.EDIT_NONE;
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int i = e.getActionIndex();
                redraw = pad.editDown(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) redraw |= pad.editMove(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int i = e.getActionIndex();
                done = pad.editUp(e.getPointerId(i), e.getX(i), e.getY(i));
                redraw = true;
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < e.getPointerCount(); i++) pad.editUp(e.getPointerId(i), -1, -1);
                redraw = true;
                break;
            default:
                break;
        }
        if (done == TouchPad.EDIT_DONE) endEdit(true);
        else if (done == TouchPad.EDIT_CANCEL) endEdit(false);
        else if (redraw) invalidate();
        return true;
    }

    private void buzz() { buzz(12); }
    private void buzz(int ms) {
        Vibrator v = (Vibrator) getContext().getSystemService(Context.VIBRATOR_SERVICE);
        if (v != null && v.hasVibrator()) v.vibrate(VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE));
    }

    /** TouchPad's drawing on an Android Canvas. */
    private static final class CanvasPainter implements TouchPad.Painter {
        Canvas canvas;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        private final RectF rect = new RectF();
        private final android.graphics.Rect src = new android.graphics.Rect();
        private final Context context;
        private android.graphics.Bitmap atlas;
        private boolean triedAtlas;
        CanvasPainter(Context context) {
            this.context = context;
            paint.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
            paint.setTextAlign(Paint.Align.CENTER);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
        }
        private void set(int argb, boolean fill, float stroke) {
            paint.setColor(argb);
            paint.setStyle(fill ? Paint.Style.FILL : Paint.Style.STROKE);
            paint.setStrokeWidth(stroke);
        }
        @Override public void circle(float cx, float cy, float r, int argb, boolean fill, float stroke) {
            set(argb, fill, stroke);
            canvas.drawCircle(cx, cy, r, paint);
        }
        @Override public void roundRect(float l, float t, float r, float b, float radius, int argb, boolean fill, float stroke) {
            set(argb, fill, stroke);
            rect.set(l, t, r, b);
            canvas.drawRoundRect(rect, radius, radius, paint);
        }
        @Override public void line(float x0, float y0, float x1, float y1, int argb, float stroke) {
            set(argb, false, stroke);
            canvas.drawLine(x0, y0, x1, y1, paint);
        }
        // The launcher's "Skin dos botões" (touch_skin). Every skin is one 1280 x 2560 picture: 4 columns of 320 x 320 cells
        // (TouchPad's C_ numbers). "minha" = the player's own file, skin.png beside touch_layout.txt; one that is missing or
        // of another size falls back to the classic art.
        private android.graphics.Bitmap loadSkin() throws java.io.IOException {
            String skin = context.getSharedPreferences("opcoes", Context.MODE_PRIVATE).getString("touch_skin", "octogono");
            if (skin.equals("minha")) {
                String f = new File(layoutFile(context, false).getParentFile(), "skin.png").getPath();
                android.graphics.BitmapFactory.Options o = new android.graphics.BitmapFactory.Options();
                o.inJustDecodeBounds = true;
                android.graphics.BitmapFactory.decodeFile(f, o);
                if (o.outWidth == 1280 && o.outHeight == 2560) {
                    android.graphics.Bitmap b = android.graphics.BitmapFactory.decodeFile(f);
                    if (b != null) return b;
                }
                Log.w(TAG, "touch controls: " + f + " is " + o.outWidth + "x" + o.outHeight + ", not a 1280x2560 picture: classic skin");
            }
            try (java.io.InputStream in = context.getAssets().open(!skin.equals("octogono") ? "ufc_skin.png"
                    : ModFolder.rebornOn(context.getSharedPreferences("opcoes", Context.MODE_PRIVATE)) ? "ufc_skin_reborn.png" : "ufc_skin_octogono.png")) {
                return android.graphics.BitmapFactory.decodeStream(in);
            }
        }
        // Decoded on first use.
        @Override public boolean image(int cell, float cx, float cy, float ax, float ay, float k, float alpha) {
            if (!triedAtlas) {
                triedAtlas = true;
                try {
                    atlas = loadSkin();
                } catch (Exception e) {
                    Log.w(TAG, "touch controls: no art (" + e + "), drawing them plain");
                }
            }
            if (atlas == null) return false;
            int col = cell % 4, row = cell / 4;
            src.set(col * 320, row * 320, col * 320 + 320, row * 320 + 320);
            rect.set(cx - ax * k, cy - ay * k, cx + (320 - ax) * k, cy + (320 - ay) * k);
            bitmapPaint.setAlpha(Math.round(Math.max(0f, Math.min(1f, alpha)) * 255));
            canvas.drawBitmap(atlas, src, rect, bitmapPaint);
            return true;
        }
        @Override public void text(String name, float cx, float cy, float size, int argb) {
            final String s = Lang.t(name);
            set(argb, true, 0);
            paint.setTextSize(size);
            Paint.FontMetrics m = paint.getFontMetrics();
            canvas.drawText(s, cx, cy - (m.ascent + m.descent) / 2, paint);
        }
    }
}
