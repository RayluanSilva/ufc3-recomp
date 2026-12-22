#!/usr/bin/env python3
"""ufc3 render below 720p: point the render device's GPU-size readers at the real back buffer.

src/render_size.cpp gives the game a smaller back buffer (--ufc3_render_height) and, once the device is created,
puts 1280x720 back in the device's +164 / +168: the game's size reference for its UI, 2D, video and screen code,
which was only ever made for 720p. The code that sizes GPU things from it (render targets, viewports, scissors,
resolves, screen-space pixel sizes) must keep the real size, which the device also holds at +16 / +20 (the
D3DPRESENT_PARAMETERS it was created with). tools/render_size_redirects.json lists those reads; this script edits
the generated C++ so they load +16 / +20 instead of +164 / +168.

    python tools/patch_render_size.py            # apply (idempotent; run after codegen, before the build)
    python tools/patch_render_size.py --check    # only report
    python tools/patch_render_size.py --revert   # undo every patched line (before changing the list)

Each entry: "sub_XXXXXXXX": [[n, "lwz r7,164(r11)"], ...] where n is the n-th (0-based) device-size-looking load
(`lwz rX,164(rY)` / `lwz rX,168(rY)`) in the function, in instruction order, and the text must match the
generated code's instruction comment exactly (else the script stops: the generated code changed).
An item can also be {"insn": "li r23,480", "n": 0, "code": "<C++>"}: the statement after the n-th such
instruction comment is replaced by the given code (DEV_W / DEV_H in it = the real back buffer width / height);
with "skip": k, the (k+1)-th statement after the comment is replaced instead (for lfs: the double(temp) line, skip 1 or 2).
Or {"store": "stw r4,100(r1)", "n": 0, "value": "w" | "h"}: where one read feeds both a layout
size and a GPU size, the n-th such store writes the real back buffer width / height (device +16 / +20) instead.
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.join(ROOT, *(['generated', 'reborn'] if '--reborn' in sys.argv else []), 'generated', 'default')  # --reborn: the mod's code
LIST = os.path.join(ROOT, 'tools', 'render_size_redirects.json')
TAG = '  // ufc3 patch_render_size'
LOAD = re.compile(r'^\t// (lwz r\d+,(164|168)\(r\d+\))\s*$')
NEW_OFF = {'164': '16', '168': '20'}


def revert():
    n = 0
    for f in sorted(os.listdir(GEN)):
        if not (f.startswith('ufc3_recomp.') and f.endswith('.cpp')):
            continue
        path = os.path.join(GEN, f)
        lines = open(path, encoding='utf-8').read().split('\n')
        hit = False
        for i, l in enumerate(lines):
            if not l.endswith(TAG):
                continue
            insn = lines[i - 1].strip()[3:]
            m = re.match(r'^(lwz|stw) (r\d+),(\d+)\((r\d+)\)$', insn)
            mi = re.match(r'^li (r\d+),(-?\d+)$', insn)
            ma = re.match(r'^add (r\d+),(r\d+),(r\d+)$', insn)
            insn_i = i - 1
            while not lines[insn_i].strip().startswith('// '):
                insn_i -= 1
            mf = re.match(r'^lfs (f\d+),', lines[insn_i].strip()[3:])
            if mf and insn_i != i - 1:
                lines[i] = f'\tctx.{mf.group(1)}.f64 = double(temp.f32);'
                hit = True
                n += 1
                continue
            if mi or ma:
                lines[i] = (f'\tctx.{mi.group(1)}.s64 = {mi.group(2)};' if mi else
                            f'\tctx.{ma.group(1)}.u64 = ctx.{ma.group(2)}.u64 + ctx.{ma.group(3)}.u64;')
                hit = True
                n += 1
                continue
            if not m:
                sys.exit(f'patch_render_size --revert: {f}:{i + 1}: cannot rebuild from "{insn}"')
            op, rd, off, rb = m.groups()
            if op == 'lwz':
                lines[i] = f'\tctx.{rd}.u64 = REX_LOAD_U32(ctx.{rb}.u32 + {off});'
            else:
                lines[i] = f'\tREX_STORE_U32(ctx.{rb}.u32 + {off}, ctx.{rd}.u32);'
            hit = True
            n += 1
        if hit:
            with open(path, 'w', encoding='utf-8', newline='\n') as fh:
                fh.write('\n'.join(lines))
    print(f'patch_render_size: {n} lines reverted')


def main():
    if '--revert' in sys.argv:
        return revert()
    check = '--check' in sys.argv
    redirects = json.load(open(LIST, encoding='utf-8'))
    redirects = {k: v for k, v in redirects.items() if not k.startswith('_')}
    files = [os.path.join(GEN, f) for f in sorted(os.listdir(GEN)) if f.startswith('ufc3_recomp.') and f.endswith('.cpp')]
    where = {}
    for path in files:
        with open(path, encoding='utf-8') as fh:
            for m in re.finditer(r'^DEFINE_REX_FUNC\((sub_[0-9A-F]{8})\)', fh.read(), re.M):
                if m.group(1) in redirects:
                    where[m.group(1)] = path
    missing = sorted(set(redirects) - set(where))
    if missing:
        sys.exit('patch_render_size: functions not found in generated code: ' + ', '.join(missing))
    done = already = 0
    for path in sorted(set(where.values())):
        lines = open(path, encoding='utf-8').read().split('\n')
        changed = False
        func, loads, fstart = None, [], 0
        def flush(fend):
            nonlocal done, already, changed
            if func not in redirects:
                return
            for item in redirects[func]:
                if isinstance(item, dict) and 'code' in item:
                    hits = [i for i, l in enumerate(lines[fstart:fend], fstart) if l == '\t// ' + item['insn']]
                    if item['n'] >= len(hits):
                        sys.exit(f'patch_render_size: {func}: "{item["insn"]}" #{item["n"]} not found')
                    i = hits[item['n']] + 1 + item.get('skip', 0)
                    if lines[i].endswith(TAG):
                        already += 1
                        continue
                    if 'skip' not in item and lines[i + 1].startswith('\t') and not lines[i + 1].startswith('\t//') and not lines[i + 1].rstrip().endswith(':'):
                        sys.exit(f'patch_render_size: {func}: "{item["insn"]}" is not a single statement')
                    code = (item['code'].replace('DEV_W', 'REX_LOAD_U32(REX_LOAD_U32(0x833B98B8) + 16)')
                            .replace('DEV_H', 'REX_LOAD_U32(REX_LOAD_U32(0x833B98B8) + 20)'))
                    if not check:
                        lines[i] = '\t' + code + TAG
                        changed = True
                    done += 1
                    continue
                if isinstance(item, dict):
                    hits = [i for i, l in enumerate(lines[fstart:fend], fstart) if l == '\t// ' + item['store']]
                    if item['n'] >= len(hits):
                        sys.exit(f'patch_render_size: {func}: store "{item["store"]}" #{item["n"]} not found')
                    i = hits[item['n']] + 1
                    if lines[i].endswith(TAG):
                        already += 1
                        continue
                    m = re.match(r'^\tREX_STORE_U32\((ctx\.r\d+\.u32 \+ \d+), ctx\.r\d+\.u32\);$', lines[i])
                    if not m:
                        sys.exit(f'patch_render_size: {func}: unexpected code: {lines[i].strip()}')
                    off = 16 if item['value'] == 'w' else 20
                    if not check:
                        lines[i] = (f'\tREX_STORE_U32({m.group(1)}, REX_LOAD_U32(REX_LOAD_U32(0x833B98B8) + {off}));' + TAG)
                        changed = True
                    done += 1
                    continue
                n, text = item
                if n >= len(loads) or loads[n][1] != text:
                    sys.exit(f'patch_render_size: {func} load #{n} is not "{text}" '
                             f'(found {loads[n][1] if n < len(loads) else "none"}): regenerate the list')
                i, _, off = loads[n]
                code = lines[i + 1]
                if code.endswith(TAG):
                    already += 1
                    continue
                want = f' + {off});'
                if want not in code:
                    sys.exit(f'patch_render_size: {func} load #{n}: unexpected code: {code.strip()}')
                if not check:
                    lines[i + 1] = code.replace(want, f' + {NEW_OFF[off]});') + TAG
                    changed = True
                done += 1
        for i, line in enumerate(lines):
            m = re.match(r'^DEFINE_REX_FUNC\((sub_[0-9A-F]{8})\)', line)
            if m:
                flush(i)
                func, loads, fstart = m.group(1), [], i
                continue
            m = LOAD.match(line)
            if m and func:
                loads.append((i, m.group(1), m.group(2)))
        flush(len(lines))
        if changed:
            with open(path, 'w', encoding='utf-8', newline='\n') as fh:
                fh.write('\n'.join(lines))
    print(f'patch_render_size: {done} {"to patch" if check else "patched"}, {already} already patched, '
          f'{len(redirects)} functions')


if __name__ == '__main__':
    main()
