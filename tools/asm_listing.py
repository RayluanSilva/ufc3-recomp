# PPC listing from the generated code: every DEFINE_REX_FUNC becomes "sub_X:", its "// instr" comments the body.
# usage: python -I tools/asm_listing.py generated/default out.txt
import glob, os, sys

src, dst = sys.argv[1], sys.argv[2]
n = 0
with open(dst, "w") as out:
    for f in sorted(glob.glob(os.path.join(src, "ufc3_recomp.*.cpp"))):
        for line in open(f, encoding="utf-8", errors="replace"):
            if line.startswith("DEFINE_REX_FUNC("):
                out.write("\n" + line[16:line.index(")")] + ":\n"); n += 1
            elif line.startswith("loc_"):
                out.write(line)
            else:
                s = line.lstrip()
                if s.startswith("// "): out.write("  " + s[3:])
print(n, "functions")
