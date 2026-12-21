#!/bin/bash
# Offline equivalence checks of the native functions (src/nf): each one runs the generated original and the native version side
# by side on random inputs, as a plain binary on the phone over adb (the game is not started).
# usage (from the repo root, Git Bash): tools/equiv/run.sh [euler|anim|blend|bone|slerp|cloth|ak_limiter|mat6_inv ...]   (default: all)
set -e
ROOT=$(cygpath -m "$(pwd)"); OUT="$ROOT/out/equiv"; mkdir -p "$OUT/nf"
NDK="$LOCALAPPDATA/Android/Sdk/ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64/bin"
ADB="$LOCALAPPDATA/Android/Sdk/platform-tools/adb.exe"
INC="$ROOT/../toolchain/rex-android-arm64/include"
export MSYS_NO_PATHCONV=1
cp src/nf/*.h "$OUT/nf/"; cp tools/equiv/native_fn.h tools/equiv/equiv_*.cpp "$OUT/"   # the shim native_fn.h, not src's
python -I tools/equiv/extract.py out/equiv orig_sub_82235F58 sub_82235F58=orig_sub_82235F58
python -I tools/equiv/extract.py out/equiv orig_anim sub_82236550=orig_sub_82236550 sub_82235F58 __savegprlr_21 __restgprlr_21 __savefpr_25 __restfpr_25
python -I tools/equiv/extract.py out/equiv orig_blend sub_822376C8=orig_sub_822376C8 sub_82235F58 sub_827A4488 sub_8238EAE8 __savegprlr_16 __restgprlr_16 __savefpr_20 __restfpr_20
python -I tools/equiv/extract.py out/equiv orig_bone sub_82D592C8=orig_sub_82D592C8 sub_8228DCF8 sub_82221EA8 __savegprlr_26 __restgprlr_26 __savefpr_14 __restfpr_14
python -I tools/equiv/extract.py out/equiv orig_slerp sub_8238EAE8=orig_sub_8238EAE8
python -I tools/equiv/extract.py out/equiv orig_cloth sub_8265CC30=orig_sub_8265CC30 sub_8265C980 sub_824BCC10 sub_824BCC50 __savegprlr_22 __restgprlr_22 __savefpr_28 __restfpr_28 __savegprlr_28 __restgprlr_28
python -I tools/equiv/extract.py out/equiv orig_ak_limiter sub_82FA6AE0=orig_sub_82FA6AE0 __savegprlr_14 __restgprlr_14 __savefpr_27 __restfpr_27
python -I tools/equiv/extract.py out/equiv orig_mat6_inv sub_8312E900=orig_sub_8312E900 sub_830D47F8 __savegprlr_14 __restgprlr_14 __savegprlr_28 __restgprlr_28
python -I tools/equiv/extract.py out/equiv orig_spring_grid sub_82DD72A0=orig_sub_82DD72A0 sub_82DD8228=orig_sub_82DD8228 __savegprlr_26 __restgprlr_26 __savegprlr_18 __restgprlr_18
python -I tools/equiv/extract.py out/equiv orig_cloth_solve sub_82660C18=orig_sub_82660C18 sub_826934C0=orig_sub_826934C0 __savegprlr_22 __restgprlr_22
for t in ${@:-euler anim blend bone slerp cloth ak_limiter mat6_inv spring_grid cloth_solve}; do
  "$NDK/clang++.exe" --target=aarch64-none-linux-android29 -O3 -march=armv8.2-a -ffp-contract=off -std=gnu++23 \
    -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -I"$OUT" -I"$ROOT/generated/default" -isystem "$INC" -static-libstdc++ \
    "$OUT/equiv_$t.cpp" -o "$OUT/equiv_$t"
  "$ADB" push "$OUT/equiv_$t" /data/local/tmp/ >/dev/null
  "$ADB" shell "chmod 755 /data/local/tmp/equiv_$t"
done
for t in ${@:-euler anim blend bone slerp cloth ak_limiter mat6_inv spring_grid cloth_solve}; do
  case $t in
    euler) "$ADB" shell "cd /data/local/tmp; timeout 300 ./equiv_euler 1000000 1 real | tail -3; timeout 300 ./equiv_euler 1000000 2 | tail -1" ;;
    anim)  "$ADB" shell "cd /data/local/tmp; timeout 300 ./equiv_anim 6000 1 | tail -3" ;;
    bone)  "$ADB" shell "cd /data/local/tmp; timeout 300 ./equiv_bone 20000 1 | tail -6; timeout 300 ./equiv_bone 20000 2 | tail -1" ;;
    slerp) "$ADB" shell "cd /data/local/tmp; timeout 300 ./equiv_slerp 200000 1 both | tail -5; timeout 300 ./equiv_slerp 200000 2 | tail -1" ;;
    cloth) "$ADB" shell "cd /data/local/tmp; timeout 300 ./equiv_cloth 25000 1 | tail -9; timeout 300 ./equiv_cloth 25000 2 | tail -1" ;;
    spring_grid) "$ADB" shell "cd /data/local/tmp; timeout 600 ./equiv_spring_grid 25000 1 | tail -5; timeout 600 ./equiv_spring_grid 25000 2 | tail -5" ;;
    cloth_solve) "$ADB" shell "cd /data/local/tmp; timeout 600 ./equiv_cloth_solve 25000 1 | tail -4; timeout 600 ./equiv_cloth_solve 25000 2 | tail -4" ;;
    ak_limiter) "$ADB" shell "cd /data/local/tmp; timeout 600 ./equiv_ak_limiter 25000 1 | tail -3; timeout 600 ./equiv_ak_limiter 25000 2 | tail -3; timeout 600 ./equiv_ak_limiter 25000 3 real | tail -3" ;;
    mat6_inv) "$ADB" shell "cd /data/local/tmp; timeout 300 ./equiv_mat6_inv 40000 1 | tail -4; timeout 300 ./equiv_mat6_inv 40000 2 | tail -4" ;;
    blend) "$ADB" shell "cd /data/local/tmp; timeout 300 ./equiv_blend 20000 1 | tail -6; timeout 300 ./equiv_blend 20000 2 | tail -1" ;;
  esac
done
