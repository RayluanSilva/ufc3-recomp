#!/bin/bash
# Offline equivalence checks of the native functions (src/nf): each one runs the generated original and the native version side
# by side on random inputs, as a plain binary on the phone over adb (the game is not started).
# Extraction and builds run in parallel, then up to four runs at a time on the phone (its speed lines are approximate); exit code 1 if any fails (logs: out/equiv/<name>.log).
# usage (from the repo root, Git Bash): tools/equiv/run.sh [euler|anim|blend|bone|slerp|cloth|ak_limiter|mat6_inv ...]   (default: all)
set -e
ROOT=$(cygpath -m "$(pwd)"); OUT="$ROOT/out/equiv"; mkdir -p "$OUT/nf"
NDK="$LOCALAPPDATA/Android/Sdk/ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64/bin"
ADB="$LOCALAPPDATA/Android/Sdk/platform-tools/adb.exe"
INC="$ROOT/../toolchain/rex-android-arm64/include"
export MSYS_NO_PATHCONV=1
cp src/nf/*.h "$OUT/nf/"; cp tools/equiv/native_fn.h tools/equiv/equiv_*.cpp "$OUT/"   # the shim native_fn.h, not src's
EX=(); ex() { python -I "$@" & EX+=($!); }
ex tools/equiv/extract.py out/equiv orig_sub_82235F58 sub_82235F58=orig_sub_82235F58
ex tools/equiv/extract.py out/equiv orig_anim sub_82236550=orig_sub_82236550 sub_82235F58 __savegprlr_21 __restgprlr_21 __savefpr_25 __restfpr_25
ex tools/equiv/extract.py out/equiv orig_blend sub_822376C8=orig_sub_822376C8 sub_82235F58 sub_827A4488 sub_8238EAE8 __savegprlr_16 __restgprlr_16 __savefpr_20 __restfpr_20
ex tools/equiv/extract.py out/equiv orig_bone sub_82D592C8=orig_sub_82D592C8 sub_8228DCF8 sub_82221EA8 __savegprlr_26 __restgprlr_26 __savefpr_14 __restfpr_14
ex tools/equiv/extract.py out/equiv orig_slerp sub_8238EAE8=orig_sub_8238EAE8
ex tools/equiv/extract.py out/equiv orig_cloth sub_8265CC30=orig_sub_8265CC30 sub_8265C980 sub_824BCC10 sub_824BCC50 __savegprlr_22 __restgprlr_22 __savefpr_28 __restfpr_28 __savegprlr_28 __restgprlr_28
ex tools/equiv/extract.py out/equiv orig_ak_limiter sub_82FA6AE0=orig_sub_82FA6AE0 __savegprlr_14 __restgprlr_14 __savefpr_27 __restfpr_27
ex tools/equiv/extract.py out/equiv orig_mat6_inv sub_8312E900=orig_sub_8312E900 sub_830D47F8 __savegprlr_14 __restgprlr_14 __savegprlr_28 __restgprlr_28
ex tools/equiv/extract.py out/equiv orig_spring_grid sub_82DD72A0=orig_sub_82DD72A0 sub_82DD8228=orig_sub_82DD8228 __savegprlr_26 __restgprlr_26 __savegprlr_18 __restgprlr_18
ex tools/equiv/extract.py out/equiv orig_cloth_solve sub_82660C18=orig_sub_82660C18 sub_826934C0=orig_sub_826934C0 __savegprlr_22 __restgprlr_22
ex tools/equiv/extract.py out/equiv orig_cloth_step sub_826595F8=orig_sub_826595F8 sub_826600B8=orig_sub_826600B8 sub_82EFD428 sub_82EFD268 sub_824D8320 __savegprlr_22 __restgprlr_22 __savefpr_20 __restfpr_20 __savevmx_124 __restvmx_124
ex tools/equiv/extract.py out/equiv orig_cloth_mesh sub_82663618=orig_sub_82663618 sub_8265D388=orig_sub_8265D388 sub_8265CC30=orig_sub_8265CC30 sub_8265C980 sub_824BCC10 sub_824BCC50 __savegprlr_17 __restgprlr_17 __savegprlr_23 __restgprlr_23 __savegprlr_22 __restgprlr_22 __savefpr_28 __restfpr_28 __savegprlr_28 __restgprlr_28
ex tools/equiv/extract.py out/equiv orig_spring_step sub_82DD6BA0=orig_sub_82DD6BA0 sub_82CFCE78=orig_sub_82CFCE78 sub_82EA6B30 __savegprlr_23 __restgprlr_23
ex tools/equiv/extract.py out/equiv orig_small_vmx sub_8273FC90=orig_sub_8273FC90 sub_82371440=orig_sub_82371440 __savegprlr_25 __restgprlr_25
ex tools/equiv/extract.py out/equiv orig_ak_dsp sub_82F9EFB8=orig_sub_82F9EFB8 sub_82F73420=orig_sub_82F73420 __savegprlr_19 __restgprlr_19 __savegprlr_20 __restgprlr_20
ex tools/equiv/extract.py out/equiv orig_phys_solve_a sub_830C33D0=orig_sub_830C33D0 sub_824B4398 sub_824BCDA0 __savegprlr_14 __restgprlr_14
ex tools/equiv/extract.py out/equiv orig_phys_solve_b sub_830CD1A8=orig_sub_830CD1A8 sub_830CA388 sub_824BF028 sub_830D1BE0 sub_830D1D10 __savegprlr_14 __restgprlr_14 __savefpr_14 __restfpr_14 __savevmx_120 __restvmx_120 __savegprlr_16 __restgprlr_16 __savegprlr_21 __restgprlr_21 __savegprlr_27 __restgprlr_27
ex tools/equiv/extract.py out/equiv orig_aabb_batch sub_825C5C70=orig_sub_825C5C70 sub_825C6AA8 __savegprlr_14 __restgprlr_14 __savegprlr_28 __restgprlr_28 __savevmx_120 __restvmx_120
ex tools/equiv/extract.py out/equiv orig_sweep_cast sub_830B8C38=orig_sub_830B8C38
ex tools/equiv/extract.py out/equiv orig_sweep_cast_sv __savegprlr_14 __restgprlr_14 __savefpr_26 __restfpr_26
ex tools/equiv/extract.py out/equiv orig_draw_item_build sub_8276E778=orig_sub_8276E778 sub_8275D860 sub_823C30B8 sub_82A785B8 sub_82D403C8 sub_829F93F0 sub_82CABF20 sub_823D6B20 sub_82961F88 sub_82A78590 sub_8294BFD0 sub_823D43D8 sub_82768A08 sub_82768CE0 sub_82768CE8 sub_82768D00 sub_8274BFC0
ex tools/equiv/extract.py out/equiv orig_render_cmd sub_82767DE0=orig_sub_82767DE0 sub_8278B588=orig_sub_8278B588 __savegprlr_14 __restgprlr_14 __savegprlr_24 __restgprlr_24
for p in "${EX[@]}"; do wait "$p"; done

# name) its runs, one per line: arguments, then the lines of output to show. Each run is a job of its own.
runs() {
  case $1 in
    euler) printf "%s\n" "3:1000000 1 real" "1:1000000 2" ;;
    anim) printf "%s\n" "3:6000 1" ;;
    bone) printf "%s\n" "6:20000 1" "1:20000 2" ;;
    slerp) printf "%s\n" "5:200000 1 both" "1:200000 2" ;;
    cloth) printf "%s\n" "9:25000 1" "1:25000 2" ;;
    spring_grid) printf "%s\n" "5:25000 1" "5:25000 2" ;;
    cloth_solve) printf "%s\n" "4:25000 1" "4:25000 2" ;;
    ak_limiter) printf "%s\n" "3:25000 1" "3:25000 2" "3:25000 3 real" ;;
    mat6_inv) printf "%s\n" "4:40000 1" "4:40000 2" ;;
    blend) printf "%s\n" "6:20000 1" "1:20000 2" ;;
    cloth_step) printf "%s\n" "4:25000 101" "7:25000 202 speed" ;;
    cloth_mesh) printf "%s\n" "6:60000 1" "6:60000 2" ;;
    spring_step) printf "%s\n" "4:50000 1" "4:50000 2" "4:1 1 speed" ;;
    small_vmx) printf "%s\n" "6:40000 1" "6:40000 2" ;;
    ak_dsp) printf "%s\n" "3:25000 1" "3:25000 2" "9:time" ;;
    phys_solve_a) printf "%s\n" "4:60000 11" "4:60000 12" ;;
    phys_solve_b) printf "%s\n" "3:150000 1" "3:150000 2" "4:1 1 speed" ;;
    aabb_batch) printf "%s\n" "3:50000 1" "3:50000 2" "3:1 1 speed" ;;
    sweep_cast) printf "%s\n" "4:60000 1" "4:60000 2" "9:1 1 speed" ;;
    draw_item_build) printf "%s\n" "4:25000 1" "4:25000 2" "2:1 1 speed" ;;
    render_cmd) printf "%s\n" "3:20000 1" "3:30000 2" "6:1 1 speed" ;;
    *) echo "unknown checker: $1" >&2; return 1 ;;
  esac
}
build() {
  "$NDK/clang++.exe" --target=aarch64-none-linux-android29 -O3 -march=armv8.2-a -ffp-contract=off -std=gnu++23 -w \
    -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -I"$OUT" -I"$ROOT/generated/default" -isystem "$INC" -static-libstdc++ \
    "$OUT/equiv_$1.cpp" -o "$OUT/equiv_$1" &&
  "$ADB" push "$OUT/equiv_$1" /data/local/tmp/ >/dev/null && "$ADB" shell "chmod 755 /data/local/tmp/equiv_$1"
}
check() {  # check <name>#<n>: the n-th run of a checker; the exit code is the checker's own, not tail's
  local t=${1%#*} r rc=0 start=$SECONDS
  r=$(runs "$t" | sed -n "${1#*#}p")
  "$ADB" shell "cd /data/local/tmp; timeout 600 ./equiv_$t ${r#*:}" </dev/null >"$OUT/$1.part" 2>&1 || rc=$?
  tail -n "${r%%:*}" "$OUT/$1.part"; echo "($((SECONDS - start)) s, exit $rc)"
  return $rc
}
each() {  # each <jobs> <function> <names...>: at most <jobs> at once; prints each log in order; returns 1 if any failed
  local jobs=$1 fn=$2 t bad=0; shift 2
  for t in "$@"; do
    while (( $(jobs -rp | wc -l) >= jobs )); do sleep 0.1; done
    { if "$fn" "$t" >"$OUT/$t.log" 2>&1; then echo ok; else echo FAILED; fi >"$OUT/$t.status"; } &
  done
  wait
  for t in "$@"; do
    echo "== $fn $t: $(cat "$OUT/$t.status")"; cat "$OUT/$t.log"
    [ "$(cat "$OUT/$t.status")" = ok ] || bad=1
  done
  return $bad
}
ALL="euler anim bone slerp cloth spring_grid cloth_solve ak_limiter mat6_inv blend cloth_step cloth_mesh spring_step small_vmx ak_dsp phys_solve_a phys_solve_b aabb_batch sweep_cast draw_item_build render_cmd"
for t in ${@:-$ALL}; do runs "$t" >/dev/null; done
each 4 build ${@:-$ALL}
JOBS=(); for t in ${@:-$ALL}; do n=$(runs "$t" | wc -l); for ((i = 1; i <= n; i++)); do JOBS+=("$t#$i"); done; done
each 4 check "${JOBS[@]}"
