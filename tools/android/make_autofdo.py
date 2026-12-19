"""AutoFDO profile for libmain.so (the recompiled game code) from a fight on the phone.

    python -I tools/android/make_autofdo.py [--seconds 150] [--freq 4000] [--data local.perf.data]

Start a fight first (CPU vs CPU is fine): the script samples the running game with simpleperf, keeps the samples that
land in libmain.so, and hands them to llvm-profgen as one-instruction ranges (the phone's cores record no branch
stacks, so this is the "leading IP" form of AutoFDO). The result, profiles/ufc3.afdo, is picked up by
tools/android/build_game_android.ps1 -Reconfigure.

The profile only matches the libmain.so that ran: the local out/android/game-arm64/libmain.so must be the build that
is installed.
"""
import argparse
import collections
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TC = os.path.join(os.path.dirname(ROOT), 'toolchain')
ADB = os.path.join(os.environ.get('LOCALAPPDATA', ''), 'Android', 'Sdk', 'platform-tools', 'adb.exe')
PROFGEN = os.path.join(TC, 'llvm', 'bin', 'llvm-profgen.exe')
LIB = os.path.join(ROOT, 'out', 'android', 'game-arm64', 'libmain.so')
OUT_DIR = os.path.join(ROOT, 'profiles')
PKG = 'com.recomp.ufc3'
DEV_DATA = '/data/local/tmp/ufc3_afdo.data'
DEV_REPORT = '/data/local/tmp/ufc3_afdo.txt'


def adb(*args, check=True):
    r = subprocess.run([ADB, 'shell', *args], capture_output=True, text=True, errors='replace')
    if check and r.returncode != 0:
        sys.exit(f'adb shell {" ".join(args)} failed: {r.stderr.strip() or r.stdout.strip()}')
    return r.stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--seconds', type=int, default=150)
    ap.add_argument('--freq', type=int, default=4000)
    ap.add_argument('--report', help='use an already pulled simpleperf report (dso,vaddr_in_file) instead of recording')
    args = ap.parse_args()
    os.makedirs(OUT_DIR, exist_ok=True)
    report = args.report or os.path.join(OUT_DIR, 'ufc3_afdo_report.txt')

    if not args.report:
        if not adb('pidof', PKG, check=False).strip():
            sys.exit('the game is not running: start a fight, then run this again')
        print(f'recording {args.seconds} s at {args.freq} Hz...', flush=True)
        adb('simpleperf', 'record', '--app', PKG, '-e', 'cpu-cycles:u', '-f', str(args.freq), '--duration',
            str(args.seconds), '-o', DEV_DATA)
        adb('simpleperf', 'report', '-i', DEV_DATA, '--sort', 'dso,vaddr_in_file', '-n', '-o', DEV_REPORT)
        subprocess.run([ADB, 'pull', DEV_REPORT, report], check=True, capture_output=True)

    counts = collections.Counter()
    total = 0
    line_re = re.compile(r'^\s*[\d.]+%\s+(\d+)\s+(\S+)\s+0x([0-9a-f]+)\s*$')
    with open(report, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = line_re.match(line)
            if not m:
                continue
            n = int(m.group(1))
            total += n
            if m.group(2).endswith('/libmain.so') or m.group(2).endswith('!/lib/arm64-v8a/libmain.so'):
                counts[int(m.group(3), 16)] += n
    lib_samples = sum(counts.values())
    if not lib_samples:
        sys.exit(f'no libmain.so samples in {report}')
    print(f'samples: {total}, in libmain.so: {lib_samples} ({100.0 * lib_samples / max(total, 1):.1f}%), '
          f'{len(counts)} distinct addresses')

    unsym = os.path.join(OUT_DIR, 'ufc3_afdo.unsym')
    with open(unsym, 'w', newline='\n') as f:
        f.write(f'{len(counts)}\n')
        for addr in sorted(counts):
            f.write(f'{addr:x}-{addr:x}:{counts[addr]}\n')
        f.write('0\n')
    out = os.path.join(OUT_DIR, 'ufc3.afdo')
    r = subprocess.run([PROFGEN, f'--binary={LIB}', f'--unsymbolized-profile={unsym}', f'--output={out}',
                        '--format=extbinary'], capture_output=True, text=True)
    sys.stdout.write(r.stderr[-2000:])
    if r.returncode != 0:
        sys.exit(f'llvm-profgen failed ({r.returncode})')
    print(f'profile: {out} ({os.path.getsize(out) / 1e6:.1f} MB)')


if __name__ == '__main__':
    main()
