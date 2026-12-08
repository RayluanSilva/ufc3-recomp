// ufc3 (Android only): a custom Vulkan driver chosen in the launcher, loaded through libadrenotools (BSD-2-Clause,
// thirdparty/libadrenotools). Ported from wwe2k14-recomp's src/android_driver.h (Session 72), minus its own renderer.
//
// The launcher passes:
//   --ufc3_android_driver=<file.so>       the driver's file name ("" = the phone's driver)
//   --ufc3_android_driver_dir=<dir>/      where it is: a driver the player imported, in the app's internal storage
//   --ufc3_android_lib_dir=<dir>/         the app's native library folder (libadrenotools' hook libraries)
//   --ufc3_android_tmp_dir=<dir>/         a writable folder (Android 9 needs it for patched libraries)
// The SDK's Vulkan instance opens libvulkan through the override set here. The driver is test-started first (an
// instance and at least one GPU); if that fails the phone's driver is used and the log says why. A driver that crashes
// the game is caught by the launcher's trial file (frame_stats.cpp removes it after 600 presented frames).

#if defined(__ANDROID__)

#include <dlfcn.h>

#include <string>
#include <vector>

#include <adrenotools/driver.h>
#include <vulkan/vulkan.h>

#include <rex/cvar.h>
#include <rex/logging.h>

// From the SDK's rex/ui/vulkan/instance.h (wwe2k14 patch), declared here: that header pulls in RenderDoc's.
namespace rex::ui::vulkan {
using VulkanLoaderOverride = void* (*)();
void SetVulkanLoaderOverride(VulkanLoaderOverride override_fn);
}  // namespace rex::ui::vulkan

REXCVAR_DEFINE_STRING(ufc3_android_driver, "", "UFC3", "Android: custom Vulkan driver file name (empty = the phone's)");
REXCVAR_DEFINE_STRING(ufc3_android_driver_dir, "", "UFC3", "Android: folder of the custom driver");
REXCVAR_DEFINE_STRING(ufc3_android_lib_dir, "", "UFC3", "Android: the app's native library folder (adrenotools hooks)");
REXCVAR_DEFINE_STRING(ufc3_android_tmp_dir, "", "UFC3", "Android: writable folder for adrenotools");

namespace ufc3 {
namespace {

bool TestStart(void* handle, const std::string& name) {
  auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(handle, "vkGetInstanceProcAddr"));
  if (!gipa) {
    REXLOG_WARN("[driver] {}: no vkGetInstanceProcAddr", name);
    return false;
  }
  auto create = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
  if (!create) {
    REXLOG_WARN("[driver] {}: no vkCreateInstance", name);
    return false;
  }
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "ufc3 driver test";
  app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ci.pApplicationInfo = &app;
  VkInstance instance = VK_NULL_HANDLE;
  VkResult r = create(&ci, nullptr, &instance);
  if (r != VK_SUCCESS || !instance) {
    REXLOG_WARN("[driver] {}: vkCreateInstance failed ({})", name, int(r));
    return false;
  }
  auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance"));
  auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(instance, "vkEnumeratePhysicalDevices"));
  auto props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(gipa(instance, "vkGetPhysicalDeviceProperties"));
  uint32_t count = 0;
  bool ok = enumerate && props && enumerate(instance, &count, nullptr) == VK_SUCCESS && count > 0;
  if (ok) {
    std::vector<VkPhysicalDevice> devices(count);
    enumerate(instance, &count, devices.data());
    VkPhysicalDeviceProperties p{};
    props(devices[0], &p);
    REXLOG_INFO("[driver] {}: {} GPU(s); first: {}, Vulkan {}.{}.{}, driver 0x{:08X}", name, count, p.deviceName,
                VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion),
                VK_API_VERSION_PATCH(p.apiVersion), p.driverVersion);
  } else {
    REXLOG_WARN("[driver] {}: the driver reports no GPU", name);
  }
  if (destroy) destroy(instance, nullptr);
  return ok;
}

void* OpenDriverOnce() {
  const std::string name = REXCVAR_GET(ufc3_android_driver);
  const std::string lib_dir = REXCVAR_GET(ufc3_android_lib_dir);
  if (name.empty()) return nullptr;
  if (lib_dir.empty()) {
    REXLOG_WARN("[driver] {} chosen but no library folder given: the phone's driver is used", name);
    return nullptr;
  }
  const std::string tmp = REXCVAR_GET(ufc3_android_tmp_dir);
  std::string driver_dir = REXCVAR_GET(ufc3_android_driver_dir);
  if (driver_dir.empty()) driver_dir = lib_dir;
  else if (driver_dir.back() != '/') driver_dir += '/';  // libadrenotools joins folder + name as they are
  REXLOG_INFO("[driver] opening {} from {}", name, driver_dir);
  void* handle = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, tmp.empty() ? nullptr : tmp.c_str(),
                                            lib_dir.c_str(), driver_dir.c_str(), name.c_str(), nullptr, nullptr);
  if (!handle) {
    const char* err = dlerror();
    REXLOG_WARN("[driver] libadrenotools could not open {} ({}): the phone's driver is used", name, err ? err : "");
    return nullptr;
  }
  if (!TestStart(handle, name)) {
    REXLOG_WARN("[driver] {} did not start: the phone's driver is used", name);
    return nullptr;  // the handle stays open: unloading a half-started driver is not safe
  }
  REXLOG_INFO("[driver] using {} (custom driver)", name);
  return handle;
}

void* OpenDriver() {
  static void* const handle = OpenDriverOnce();  // opened and test-started once
  return handle;
}

}  // namespace

// OnPreSetup, before anything starts Vulkan.
void InstallAndroidDriver() { rex::ui::vulkan::SetVulkanLoaderOverride(&OpenDriver); }

}  // namespace ufc3

#endif  // __ANDROID__
