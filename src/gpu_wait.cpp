// ufc3: the D3D library's GPU wait no longer spins a whole core.
//
// 0x82374768 is the body of the library's wait loops (the fence wait 0x8236F328 calls it until the GPU reaches the
// fence; it has 7 callers in all). On the 360 it pauses with db16cyc under cctpl, which hands the core to the other
// hardware thread; recompiled, those are no-ops, so the loop spins at full speed. Profiled 2026-12-14 in a fight
// (simpleperf, the game's main thread at 97% of a core): 0x82374768 + 0x8236F328 + their save/restore helpers were
// ~87% of that thread, i.e. the thread mostly waited for the GPU while keeping a core at full clock (heat).
//
// It returns 1 while the caller should keep waiting (0 = stop: the GPU-hang path). The hook spins as before for the
// first ufc3_gpu_wait_spin_us of a wait (short waits keep their latency), then sleeps ufc3_gpu_wait_sleep_us between
// polls. A wait is one run of back-to-back calls: a call that comes more than kGapUs after the previous one returned
// starts a new wait, so a lone poll is never slowed. ufc3_gpu_wait_sleep_us = 0 restores the original spin.

#include <chrono>
#include <cstdint>
#include <thread>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_INT32(ufc3_gpu_wait_spin_us, 100, "UFC3",
                     "D3D GPU wait: microseconds a wait spins before it starts sleeping between polls")
    .range(0, 100000);
REXCVAR_DEFINE_INT32(ufc3_gpu_wait_sleep_us, 200, "UFC3",
                     "D3D GPU wait: microseconds slept between polls once the spin time is over (0 = spin like the 360)")
    .range(0, 5000);

REX_EXTERN(__imp__sub_82374768);

namespace {
using Clock = std::chrono::steady_clock;
constexpr auto kGapUs = std::chrono::microseconds(50);
thread_local Clock::time_point t_wait_start{};
thread_local Clock::time_point t_last_return{};
}  // namespace

REX_HOOK_RAW(sub_82374768) {
  __imp__sub_82374768(ctx, base);
  const int32_t sleep_us = REXCVAR_GET(ufc3_gpu_wait_sleep_us);
  if (sleep_us <= 0) return;
  const auto now = Clock::now();
  if (ctx.r3.u32 != 1) {  // the wait ends (hang path)
    t_last_return = now;
    return;
  }
  if (now - t_last_return > kGapUs) t_wait_start = now;  // a new wait
  if (now - t_wait_start >= std::chrono::microseconds(REXCVAR_GET(ufc3_gpu_wait_spin_us))) {
    std::this_thread::sleep_for(std::chrono::microseconds(sleep_us));
  }
  t_last_return = Clock::now();
}
