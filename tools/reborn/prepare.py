# Undisputed Reborn 1.2: makes generated/reborn (a ReXGlue project of its own) from the mod's folder and patch files.
# usage: python -I tools/reborn/prepare.py <mod folder> <folder with the mod's *.patch.toml>
# Then: tools\android\build_game_android.ps1 -Reborn (runs the codegen), and build_apk.ps1.
import hashlib, os, shutil, struct, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GEN = os.path.join(ROOT, "generated", "reborn")
XEX_SHA256 = "6a8cdf67d72a81a1c8ff5548bf58e47841a8ec8a2f993187cbb6a3cfaeef22d4"  # also in ModFolder.java
MODULE_HASH = "2EC9C0A8427ACD01"
# Where the mod keeps its code: hooks jump here from the middle of a function and back. The codegen puts that code
# inside the hooked function (patch_regions, patches/rexglue-sdk.patch).
PATCH_REGIONS = [(0x8324CC44, 0x8324CE00), (0x8325CDB0, 0x83260000), (0x8363A000, 0x83680000), (0x837C3000, 0x837C7000),
                 (0x83D19800, 0x83D19870), (0x83DB0000, 0x83DC0000), (0x83DD0000, 0x83DE0000), (0x83DF0000, 0x83E00000),
                 # hooks inside stock functions the mod does not use any more
                 (0x82937D68, 0x82937D90), (0x82B12E80, 0x82B12E8C), (0x82D3D34C, 0x82D3D434), (0x82EFE0D4, 0x82EFE0E0),
                 (0x82EFE284, 0x82EFE28C), (0x8312C334, 0x8312C340)]

mod, patches = sys.argv[1], sys.argv[2]
xex = os.path.join(mod, "default.xex")
if hashlib.sha256(open(xex, "rb").read()).hexdigest() != XEX_SHA256:
    sys.exit("not the Reborn 1.2 default.xex this build knows")
os.makedirs(os.path.join(GEN, "game_data", "extracted"), exist_ok=True)
shutil.copytree(os.path.join(ROOT, "config"), os.path.join(GEN, "config"), dirs_exist_ok=True)
manifest = open(os.path.join(ROOT, "ufc3_manifest.toml"), encoding="utf-8").read()
manifest = manifest.replace('includes = ["config/hints_v013_001.toml"]',
                            'includes = ["config/hints_v013_001.toml", "config/hints_reborn.toml"]')
with open(os.path.join(GEN, "ufc3_manifest.toml"), "w", encoding="utf-8", newline="\n") as f:
    f.write(manifest)
# 540p: the port has its own render sizes (src/render_size.cpp).
subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "reborn", "make_xex.py"), xex, patches,
                os.path.join(GEN, "game_data", "extracted", "default.xex"), "--hash", MODULE_HASH, "--skip", "540p",
                "--delta", os.path.join(GEN, "reborn_delta.bin")], check=True)


def pointer_hints(path, out):
    """Functions the mod only reaches through a pointer (a word in its data, or lis + addi / ori in its code)."""
    raw = open(path, "rb").read()
    img = raw[struct.unpack(">I", raw[8:12])[0]:]
    words = struct.unpack(">%dI" % (len(img) // 4), img)
    nt = struct.unpack("<I", img[0x3C:0x40])[0]
    count, opt = struct.unpack("<H", img[nt + 6:nt + 8])[0], struct.unpack("<H", img[nt + 20:nt + 22])[0]
    code = []
    for i in range(count):
        o = nt + 24 + opt + i * 40
        size, va = struct.unpack("<2I", img[o + 8:o + 16])
        if struct.unpack("<I", img[o + 36:o + 40])[0] & 0x20000000 and va > 0x1240000:
            code.append((va, va + size))
    inside = lambda a: any(lo <= a < hi for lo, hi in code)
    found = set()
    for w in words:
        if 0x83240000 < w < 0x83E10000 and not w & 3 and inside(w - 0x82000000):
            found.add(w - 0x82000000)
    for lo, hi in [(0x220000, 0x124CC44)] + code:
        high = {}
        for a in range(lo, hi & ~3, 4):
            w = words[a // 4]
            op, d, s, imm = w >> 26, w >> 21 & 31, w >> 16 & 31, w & 0xFFFF
            if op == 15 and s == 0:
                high[d] = (imm << 16, a)
            elif op in (14, 24):  # addi rD,rA,imm / ori rA,rS,imm
                src = s if op == 14 else d
                if src in high and a - high[src][1] <= 64:
                    v = high[src][0] + (imm - 0x10000 if op == 14 and imm & 0x8000 else imm) & 0xFFFFFFFF
                    if not v & 3 and 0x83240000 < v < 0x83E10000 and inside(v - 0x82000000):
                        found.add(v - 0x82000000)
    ends = lambda w: w in (0, 0x4E800020, 0x4E800420, 0x60000000) or (w >> 26 == 18 and not w & 1)
    starts = sorted(a for a in found if a >= 0x125CDB0 and words[a // 4] >> 26 and ends(words[a // 4 - 1]))
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# made by tools/reborn/prepare.py: the mod's functions reached only through pointers\n")
        # the JPEG / PNG readers of D3DX leave through these on a bad picture
        f.write("setjmp_address = 0x82EFFDD0\nlongjmp_address = 0x82EFF780\n")
        f.write("patch_regions = [%s]\n\n[functions]\n" % ", ".join("[0x%08X, 0x%08X]" % r for r in PATCH_REGIONS))
        f.writelines("0x%08X = {}\n" % (a + 0x82000000) for a in starts)
    print(len(found), "code pointers,", len(starts), "function starts")


pointer_hints(os.path.join(GEN, "game_data", "extracted", "default.xex"), os.path.join(GEN, "config", "hints_reborn.toml"))
cmake = open(os.path.join(ROOT, "generated", "rexglue.cmake"), encoding="utf-8").read()
cmake = cmake.replace("${CMAKE_CURRENT_SOURCE_DIR}/generated/", "${CMAKE_CURRENT_SOURCE_DIR}/generated/reborn/generated/")
cmake = cmake.replace("include(generated/default/", "include(generated/reborn/generated/default/")
cmake = cmake.replace("${CMAKE_CURRENT_SOURCE_DIR}/ufc3_manifest.toml", "${CMAKE_CURRENT_SOURCE_DIR}/generated/reborn/ufc3_manifest.toml")
with open(os.path.join(GEN, "rexglue_reborn.cmake"), "w", encoding="utf-8", newline="\n") as f:
    f.write(cmake)
print("generated/reborn ready")
