"""Lists the app's texts that Lang.java does not have in English, and entries nothing uses.

Reads the string constants of the compiled classes (out/android/apk-obj/classes, made by build_apk.ps1), so texts written in
pieces are seen whole. Usage: python -I tools/android/check_lang.py
"""
import glob
import re
import struct
import sys

ROOT = "out/android/apk-obj/classes/com/recomp/ufc3/"
PORTUGUESE = re.compile(r"[À-ÿ]|^[A-Z][A-Z ().:%-]{3,}$|^[A-Z][a-z]+( [a-zA-Z(]+)*(\.\.\.)?$|\b(o|a|os|as|de|do|da|para|com|em|que|nao|sem)\b")
# Not texts of the screen: log lines, layout file words, XML-ish and game names.
IGNORE = re.compile(r"^(sem |nao |trial|falhou|extracao|jogar: |o jogador|touch|HIDE|SHOW|SIZE|LSTICK|RSTICK|DPAD|BACK|START|GRAPPLE|MENUS|SAVES|MODS|"
                    r"UPSCALING|TRUE NATIVE|Upscaling SGSR|LIVE|PIRS|US-ASCII|English$|com\.recomp|argumentos do jogo|taxa da |(CPU|GPU|RAM|SET) $|FPS --|UFC Undisputed 3|Undisputed Reborn|Android/|bigger|/|--|[a-z_./]+$)")


def constants(path):
    """The strings a class uses as values, in order."""
    b = open(path, "rb").read()
    n, at, utf, refs, i = struct.unpack_from(">H", b, 8)[0], 10, {}, [], 1
    while i < n:
        tag = b[at]
        if tag == 1:
            size = struct.unpack_from(">H", b, at + 1)[0]
            utf[i] = b[at + 3:at + 3 + size].replace(b"\xc0\x80", b"\0").decode("utf-8", "replace")
            at += 3 + size
        else:
            if tag == 8:
                refs.append(struct.unpack_from(">H", b, at + 1)[0])
            at += {3: 5, 4: 5, 5: 9, 6: 9, 7: 3, 8: 3, 9: 5, 10: 5, 11: 5, 12: 5, 15: 4, 16: 3, 17: 5, 18: 5, 19: 3, 20: 3}[tag]
            i += tag in (5, 6)
        i += 1
    return [utf[r] for r in refs]


source = open("android/java/com/recomp/ufc3/Lang.java", encoding="utf-8").read()
body = source[source.index("    static {\n"):]
piece = r'"(?:[^"\\]|\\.)*"'
text = rf"{piece}(?:\s*\+\s*{piece})*"
unescape = {"n": "\n"}
join = lambda e: "".join(re.sub(r"\\(.)", lambda m: unescape.get(m[1], m[1]), p[1:-1]) for p in re.findall(piece, e))
table = {}
twice = []
for pt, en in re.findall(rf"\bp\(({text}),\s*({text})\);", body):
    if join(pt) in table:
        twice.append(join(pt))
    table[join(pt)] = join(en)

used = set()
for path in glob.glob(ROOT + "*.class"):
    if not path.replace("\\", "/").endswith("/Lang.class"):
        used.update(constants(path))
missing = sorted(s for s in used if s not in table and PORTUGUESE.search(s) and not IGNORE.search(s))
unused = sorted(k for k in table if k not in used)
formats = [k for k, v in table.items() if re.findall(r"%[.\d]*[a-z%]", k) != re.findall(r"%[.\d]*[a-z%]", v) and "%s" in k]
for title, items in (("sem inglês", missing), ("sem uso", unused), ("repetido", twice), ("%s diferente", formats)):
    for s in items:
        print(f"{title}: {s!r}")
print(len(table), "textos;", len(missing), "sem inglês")
sys.exit(1 if missing or twice or formats or not table or not used else 0)
