# Undisputed Reborn: writes the mod's enabled Xenia patches into its default.xex, so the recompiled code has them built in.
# The mod's XEX is stored unencrypted and uncompressed: image offset = file offset - PE offset, load address 0x82000000.
# usage: python -I tools/reborn/make_xex.py <mod default.xex> <folder with *.patch.toml> <out default.xex> --hash 2EC9C0A8427ACD01 [--skip text]...
# --hash: only patch files made for this executable. Xenia applies a file only when its hash matches the loaded image
# (XXH3 of the code pages, imports resolved); 2EC9C0A8427ACD01 is Reborn 1.2's default.xex (SHA-256 6A8CDF67...EEF22D4).
import argparse, glob, os, struct, sys, tomllib

BASE = 0x82000000
CODE_IN_DATA = [(0x837C3000, 0x837C7000), (0x83D19800, 0x83D19870)]
FMT = {"be8": ">B", "be16": ">H", "be32": ">I", "be64": ">Q", "f32": ">f", "f64": ">d"}


def encode(kind, value):
    if kind == "array":
        return bytes.fromhex(value[2:] if value.lower().startswith("0x") else value)
    if kind == "string":
        return value.encode("utf-8")
    if kind == "u16string":
        return value.encode("utf-16-be")
    if kind not in FMT:
        raise SystemExit(f"unknown patch type {kind}")
    if kind[0] == "f":
        return struct.pack(FMT[kind], float(value))
    size = struct.calcsize(FMT[kind])
    return (int(value) & ((1 << (8 * size)) - 1)).to_bytes(size, "big")


def fix_sections(data, pe):
    """The codegen's view of the sections. The mod left the disc's .reloc (0x835D0200 + 0x132AD0) over its own .uvcode at
    0x83640000, and put code in the padding between the end of .text / BINK and the next page boundary."""
    nt = pe + struct.unpack("<I", data[pe + 0x3C:pe + 0x40])[0]
    count, opt = struct.unpack("<H", data[nt + 6:nt + 8])[0], struct.unpack("<H", data[nt + 20:nt + 22])[0]
    table = [nt + 24 + opt + i * 40 for i in range(count)]
    name = lambda o: data[o:o + 8].rstrip(b"\0").decode("latin1")
    get = lambda o: struct.unpack("<2I", data[o + 8:o + 16])  # virtual size, virtual address
    by = {name(o): o for o in table}
    starts = sorted(get(o)[1] for o in table)
    # Its patches also use the last pages of the old .reloc (from 0x8363A000) as code: they go to .uvcode.
    code = 0x8363A000 - BASE
    data[by[".reloc"] + 8:by[".reloc"] + 12] = struct.pack("<I", code - get(by[".reloc"])[1])
    size, va = get(by[".uvcode"])
    data[by[".uvcode"] + 8:by[".uvcode"] + 16] = struct.pack("<2I", va + size - code, code)
    # Code inside .uvdata: split it, on four section headers the codegen has no use for.
    data_end = sum(get(by[".uvdata"]))
    data[by[".uvdata"] + 8:by[".uvdata"] + 12] = struct.pack("<I", CODE_IN_DATA[0][0] - BASE - get(by[".uvdata"])[1])
    parts = []
    for i, (lo, hi) in enumerate(CODE_IN_DATA):
        after = CODE_IN_DATA[i + 1][0] - BASE if i + 1 < len(CODE_IN_DATA) else data_end
        parts += [(b".modc%d" % i, lo - BASE, hi - lo, 0x60000020), (b".modd%d" % i, hi - BASE, after - (hi - BASE), 0xC0000040)]
    for old, (new, start, length, flags) in zip((".XBMOVIE", ".tls", ".XEXID", ".XBLD"), parts):
        o = by[old]
        data[o:o + 16] = new.ljust(8, b"\0") + struct.pack("<2I", length, start)
        data[o + 36:o + 40] = struct.pack("<I", flags)
    text_size, text_va = get(by[".text"])
    _, bink = get(by["BINK"])
    end, first = min(s for s in starts if s > bink), text_va + text_size
    data[by["BINK"] + 8:by["BINK"] + 16] = struct.pack("<2I", end - first, first)


# Helpers the mod calls with bl that can go on somewhere else in the caller: helper -> the places in the caller.
SKIPPING = {
    0x8325CEB0: {0x82C476F4}, 0x8325DE5C: {0x82786738}, 0x8325F5C0: {0x82AF50D0, 0x82AF50D4}, 0x8325F6D4: {0x827868CC},
    0x8325F700: {0x82AF50D4}, 0x8366CFE8: {0x83256EDC}, 0x83DD0504: {0x82C453E4}, 0x83DFD840: {0x8224979C},
    0x83DFD854: {0x82C170F8}, 0x83DFD864: {0x82C177DC},
}
CLONES = (0x83DB2000, 0x83DB3000)  # unused, in a patch region


def clone_skipping_helpers(data, pe):
    """Each bl of a SKIPPING helper becomes a jump to a copy of the helper made for that place."""
    base = pe - 0x82000000
    word = lambda va: struct.unpack_from(">I", data, base + va)[0]
    jump = lambda w: ((w & 0x3FFFFFC) ^ 0x2000000) - 0x2000000
    cond = lambda w: ((w & 0xFFFC) ^ 0x8000) - 0x8000
    assert not any(data[base + CLONES[0]:base + CLONES[1]])
    sites = [(va, va + jump(word(va))) for va in range(0x82220000, 0x8325CDB0, 4)
             if word(va) >> 26 == 18 and word(va) & 3 == 1 and va + jump(word(va)) in SKIPPING]
    assert {helper for _, helper in sites} == set(SKIPPING)
    out = CLONES[0]
    for site, helper in sites:
        code, where, fixups, todo = [], {}, [], [helper]  # fixups: (index, helper address) of branches inside the copy

        def go(target, link=0):  # an unconditional branch out of the copy
            code.append(0x48000000 | (target - (out + 4 * len(code))) & 0x3FFFFFC | link)

        while todo:
            va = todo.pop()
            if va in where:
                continue
            while True:
                if va in where:
                    fixups.append((len(code), va))
                    code.append(0x48000000)
                    break
                where[va] = len(code)
                w = word(va)
                assert w
                op = w >> 26
                if w == 0x4E800020:  # blr
                    go(site + 4)
                    break
                if op == 18 and not w & 1:
                    target = va + jump(w)
                    if target in SKIPPING[helper]:
                        go(target)
                    elif helper <= target < helper + 0x200:
                        fixups.append((len(code), target))
                        todo.append(target)
                        code.append(0x48000000)
                    else:  # a tail call
                        go(target, 1)
                        go(site + 4)
                    break
                if op == 18:
                    go(va + jump(w), 1)
                elif op == 16:
                    assert not w & 3
                    fixups.append((len(code), va + cond(w)))
                    todo.append(va + cond(w))
                    code.append(w & 0xFFFF0000)
                else:
                    assert op != 19 or w == 0x4E800421  # bctrl
                    code.append(w)
                va += 4
        for i, target in fixups:
            d = 4 * (where[target] - i)
            code[i] |= d & (0xFFFC if code[i] >> 26 == 16 else 0x3FFFFFC)
        assert out + 4 * len(code) <= CLONES[1]
        struct.pack_into(">%dI" % len(code), data, base + out, *code)
        struct.pack_into(">I", data, base + site, 0x48000000 | (out - site) & 0x3FFFFFC)
        out += (4 * len(code) + 31) & ~15  # (zeros between the copies)
    print(f"{len(sites)} calls of helpers that skip in their caller")


def fix_returns(data, pe):
    """For the codegen only (the game's memory keeps the mod's code): the C++ code returns to its caller whatever LR and
    CTR hold, so the four places where the mod plays with return addresses are written as plain calls and returns.
    Two of them are helpers called with bl that do not return when r3 is null: they go on in the caller."""
    def branch(site, target, link=0):
        return 0x48000000 | (target - site) & 0x3FFFFFC | link

    def put(va, words):
        struct.pack_into(">%dI" % len(words), data, pe + va - 0x82000000, *words)

    # (call, helper, where it goes on when null), helper: if (r3) return sub_8236C5B8(...)
    stub = 0x83DFFF80  # unused, in a patch region
    assert not any(data[pe + stub - 0x82000000:pe + stub - 0x82000000 + 64])
    for call, helper, null in ((0x82769DC0, 0x82769E34, 0x82769E4C), (0x82788F9C, 0x82769E40, 0x8278900C)):
        assert struct.unpack_from(">I", data, pe + call - 0x82000000)[0] == branch(call, helper, 1)
        # cmplwi cr6,r3,0 / bne cr6,+8 / b null / bl sub_8236C5B8 / b call+4
        put(stub, [0x2B030000, 0x409A0008, branch(stub + 8, null), branch(stub + 12, 0x8236C5B8, 1),
                   branch(stub + 16, call + 4)])
        put(call, [branch(call, stub)])
        stub += 32
    clone_skipping_helpers(data, pe)
    # sub_8325F1F0 (a save helper) returns with mtctr + bctr
    assert struct.unpack_from(">I", data, pe + 0x8325F200 - 0x82000000)[0] == 0x4E800420
    put(0x8325F200, [0x4E800020])
    # mfspr r6,268 is mftb r6, the only form the codegen knows
    assert struct.unpack_from(">I", data, pe + 0x837C5F38 - 0x82000000)[0] == 0x7CCC42A6
    put(0x837C5F38, [0x7CCC42E6])
    # hook of 0x82A3E844: mtlr 0x82A3E848 / b sub_828FA780
    assert struct.unpack_from(">3I", data, pe + 0x8363AACC - 0x82000000) == (0x7D8803A6, branch(0x8363AAD0, 0x828FA780), 0)
    put(0x8363AACC, [branch(0x8363AACC, 0x828FA780, 1), branch(0x8363AAD0, 0x82A3E848)])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("xex"); ap.add_argument("patches"); ap.add_argument("out")
    ap.add_argument("--skip", action="append", default=[], help="leave out patches whose name contains this text")
    ap.add_argument("--hash", required=True, help="module hash the patch files must name")
    ap.add_argument("--delta", help="also write what the patches change, for src/mod_image.cpp")
    a = ap.parse_args()
    data = bytearray(open(a.xex, "rb").read())
    if data[:4] != b"XEX2":
        raise SystemExit("not an XEX2 file")
    original = bytes(data)
    pe, _, _, count = struct.unpack(">4I", data[8:24])
    for i in range(count):
        key, off = struct.unpack(">2I", data[24 + i * 8:32 + i * 8])
        if key == 0x3FF and struct.unpack(">2H", data[off + 4:off + 8]) != (0, 0):
            raise SystemExit("encrypted or compressed XEX: not the mod's file")
    if data[pe:pe + 2] != b"MZ":
        raise SystemExit("no PE image at the XEX's image offset")

    owner, conflicts, applied, skipped, writes = {}, {}, 0, [], 0
    for path in sorted(glob.glob(os.path.join(glob.escape(a.patches), "*.patch.toml"))):
        with open(path, "rb") as f:
            doc = tomllib.load(f)
        hashes = doc.get("hash", [])
        hashes = [hashes] if isinstance(hashes, str) else hashes
        if a.hash.upper() not in (h.upper() for h in hashes):
            print("other executable, ignored:", os.path.basename(path))
            continue
        for patch in doc.get("patch", []):
            name = patch.get("name", "?")
            if not patch.get("is_enabled"):
                continue
            if any(s.lower() in name.lower() for s in a.skip):
                skipped.append(name)
                continue
            applied += 1
            for kind, items in patch.items():
                if not isinstance(items, list):
                    continue
                for it in items:
                    raw, off = encode(kind, it["value"]), it["address"] - BASE + pe
                    if off < pe or off + len(raw) > len(data):
                        raise SystemExit(f"{name}: {it['address']:08X} is outside the image")
                    for j, b in enumerate(raw):
                        at = off + j
                        if at in owner and owner[at] != name and data[at] != b:
                            conflicts.setdefault((owner[at], name), it["address"] + j)
                        owner[at] = name
                    data[off:off + len(raw)] = raw
                    writes += 1
    patched = bytes(data)  # (the delta has the mod's patches only)
    fix_sections(data, pe)
    fix_returns(data, pe)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, "wb") as f:
        f.write(data)
    if a.delta:
        # "RBD1", count, then per run: address, length, the original bytes, the patched bytes (big endian).
        data = patched
        runs, i, n = [], pe, len(data)
        while i < n:
            if data[i:i + 4096] == original[i:i + 4096]:
                i += 4096
                continue
            for w in range(i, min(i + 4096, n), 4):
                if data[w:w + 4] != original[w:w + 4]:
                    if runs and runs[-1][1] == w:
                        runs[-1][1] = w + 4
                    else:
                        runs.append([w, w + 4])
            i += 4096
        with open(a.delta, "wb") as f:
            f.write(b"RBD1" + struct.pack(">I", len(runs)))
            for lo, hi in runs:
                f.write(struct.pack(">2I", lo - pe + BASE, hi - lo) + original[lo:hi] + data[lo:hi])
        print(f"delta: {len(runs)} runs, {os.path.getsize(a.delta)} bytes")
    print(f"{applied} patches, {writes} writes, {len(owner)} bytes; skipped: {skipped or 'none'}")
    for (first, second), at in conflicts.items():
        print(f"conflict at {at:08X}: '{first}' overwritten by '{second}'")


if __name__ == "__main__":
    sys.exit(main())
