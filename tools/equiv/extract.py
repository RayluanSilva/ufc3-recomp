# Writes <out_dir>/<name>.inc: generated functions (generated/default) for an offline equivalence check.
# usage: python -I tools/equiv/extract.py <out_dir> <name> sub_A[=new_name] [sub_B ...]
import glob, sys

out_dir, name, specs = sys.argv[1], sys.argv[2], sys.argv[3:]
want = dict(s.split("=", 1) if "=" in s else (s, s) for s in specs)
found = {}
for f in sorted(glob.glob("generated/default/ufc3_recomp.*.cpp")):
    t = open(f, encoding="utf-8").read()
    for sub, new in want.items():
        if sub in found:
            continue
        i = t.find(f"DEFINE_REX_FUNC({sub}) {{")
        if i < 0:
            continue
        j = t.find("\nDEFINE_REX_FUNC(", i + 10)
        found[sub] = t[i:j if j > 0 else len(t)].replace(f"DEFINE_REX_FUNC({sub})", f"REX_FUNC({new})", 1)
    if len(found) == len(want):
        break
missing = set(want) - set(found)
if missing:
    sys.exit(f"not found: {sorted(missing)}")
decl = "".join(f"REX_FUNC({n});\n" for n in want.values())
open(f"{out_dir}/{name}.inc", "w", encoding="utf-8").write(decl + "\n".join(found[s] for s in want))
