// ufc3: the on-screen touch controls' pad (Android only). Port of wwe2k14-recomp's src/android_touch.h / .hooks.cpp
// (BSD-3-Clause, Jarrodfeng; LICENSE-wwe2k14-recomp.txt). TouchOverlay.java draws the buttons over the game and reports
// the whole pad state on every change through nativeUpdate; the state goes into an SDL virtual gamepad, so the SDK's SDL
// input driver sees an ordinary pad (marked synthetic by the SDK: a real controller keeps player 1).
// Button bits = SDL_GamepadButton numbers; sticks -1..1 (y down positive, as SDL), triggers 0..1.

#if defined(__ANDROID__)

#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <jni.h>

#include <algorithm>
#include <cstdint>
#include <mutex>

#include <rex/logging.h>

namespace ufc3::android_touch {

std::mutex g_mutex;
SDL_JoystickID g_id = 0;
SDL_Joystick* g_joy = nullptr;
// Every button up to the highest one used must be declared: SDL numbers a virtual pad's buttons in declaration order,
// so a gap would shift every later button. With 0-14 all declared, button number = SDL_GamepadButton.
constexpr uint32_t kButtons =
    (1u << SDL_GAMEPAD_BUTTON_SOUTH) | (1u << SDL_GAMEPAD_BUTTON_EAST) | (1u << SDL_GAMEPAD_BUTTON_WEST) |
    (1u << SDL_GAMEPAD_BUTTON_NORTH) | (1u << SDL_GAMEPAD_BUTTON_BACK) | (1u << SDL_GAMEPAD_BUTTON_GUIDE) |
    (1u << SDL_GAMEPAD_BUTTON_START) | (1u << SDL_GAMEPAD_BUTTON_LEFT_STICK) |
    (1u << SDL_GAMEPAD_BUTTON_RIGHT_STICK) | (1u << SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) |
    (1u << SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) | (1u << SDL_GAMEPAD_BUTTON_DPAD_UP) |
    (1u << SDL_GAMEPAD_BUTTON_DPAD_DOWN) | (1u << SDL_GAMEPAD_BUTTON_DPAD_LEFT) |
    (1u << SDL_GAMEPAD_BUTTON_DPAD_RIGHT);

// False while SDL's joysticks are not up yet (the overlay tries again a second later).
bool SetActiveLocked(bool on) {
  if (on == (g_joy != nullptr)) return true;
  if (on) {
    if (!SDL_WasInit(SDL_INIT_JOYSTICK)) return false;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask = kButtons;
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    desc.name = "UFC 3 touch controls";
    g_id = SDL_AttachVirtualJoystick(&desc);
    g_joy = g_id ? SDL_OpenJoystick(g_id) : nullptr;
    if (!g_joy) {
      REXLOG_WARN("[ufc3][touch] virtual pad failed: {}", SDL_GetError());
      if (g_id) SDL_DetachVirtualJoystick(g_id), g_id = 0;
      return false;
    }
    REXLOG_INFO("[ufc3][touch] touch controls on (virtual pad {})", g_id);
  } else {
    SDL_CloseJoystick(g_joy);
    SDL_DetachVirtualJoystick(g_id);
    g_joy = nullptr, g_id = 0;
    REXLOG_INFO("[ufc3][touch] touch controls off");
  }
  return true;
}

Sint16 Axis(float v) { return Sint16(std::clamp(v, -1.f, 1.f) * 32767.f); }

}  // namespace ufc3::android_touch

#define UFC3_JNI(cls, fn) Java_com_recomp_ufc3_##cls##_##fn

// How many real pads the SDK's SDL input driver has OPENED (-1 = not known yet). The overlay hides only when > 0.
extern "C" JNIEXPORT jint JNICALL UFC3_JNI(TouchOverlay, nativeRealPads)(JNIEnv*, jclass) {
  using Fn = int (*)();
  static Fn fn = reinterpret_cast<Fn>(dlsym(RTLD_DEFAULT, "rex_input_real_pad_count"));
  return fn ? jint(fn()) : jint(-1);
}

extern "C" JNIEXPORT jboolean JNICALL UFC3_JNI(TouchOverlay, nativeSetActive)(JNIEnv*, jclass, jboolean on) {
  std::lock_guard lock(ufc3::android_touch::g_mutex);
  return ufc3::android_touch::SetActiveLocked(on) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL UFC3_JNI(TouchOverlay, nativeUpdate)(JNIEnv*, jclass, jint buttons, jfloat lx,
                                                                       jfloat ly, jfloat rx, jfloat ry, jfloat lt,
                                                                       jfloat rt) {
  using namespace ufc3::android_touch;
  std::lock_guard lock(g_mutex);
  if (!g_joy) return;
  for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
    if (kButtons & (1u << b)) SDL_SetJoystickVirtualButton(g_joy, b, (uint32_t(buttons) >> b) & 1);
  SDL_SetJoystickVirtualAxis(g_joy, SDL_GAMEPAD_AXIS_LEFTX, Axis(lx));
  SDL_SetJoystickVirtualAxis(g_joy, SDL_GAMEPAD_AXIS_LEFTY, Axis(ly));
  SDL_SetJoystickVirtualAxis(g_joy, SDL_GAMEPAD_AXIS_RIGHTX, Axis(rx));
  SDL_SetJoystickVirtualAxis(g_joy, SDL_GAMEPAD_AXIS_RIGHTY, Axis(ry));
  // A virtual trigger reads -32768 released .. 32767 fully pressed (0 would be half pressed).
  auto trigger = [](float t) { return Sint16(-32768 + int(std::clamp(t, 0.f, 1.f) * 65535.f)); };
  SDL_SetJoystickVirtualAxis(g_joy, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, trigger(lt));
  SDL_SetJoystickVirtualAxis(g_joy, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, trigger(rt));
}

// WWE 2K14 only (its music picker and its menu-touch icon): UFC 3 has neither, so: never open, controls always shown.
extern "C" JNIEXPORT jboolean JNICALL UFC3_JNI(TouchOverlay, nativePickerOpen)(JNIEnv*, jclass) { return JNI_FALSE; }
extern "C" JNIEXPORT jboolean JNICALL UFC3_JNI(TouchOverlay, nativePickerPossible)(JNIEnv*, jclass) { return JNI_FALSE; }
extern "C" JNIEXPORT jint JNICALL UFC3_JNI(PadToggle, nativePadVis)(JNIEnv*, jclass, jboolean) { return 1; /* PAD */ }
extern "C" JNIEXPORT void JNICALL UFC3_JNI(PadToggle, nativePadOnScreen)(JNIEnv*, jclass, jboolean) {}

#endif  // __ANDROID__
