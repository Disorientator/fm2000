#!/usr/bin/env python3
"""Filter frequency response from a pitch glide (ms1_compare.py --refs-gl --tests porta --only ms2000).

A mono saw glides from note 48 to 72 (transposed -12), so every harmonic sweeps through the filter. The level of each harmonic against its own frequency is the filter's
response, read at many points. This script does it for the real MS-2000 recordings and for the FM-2000 host render of the same programs and prints / plots both.

  python3 glide_resp.py <ms1_compare output folder (with manifest.json and the cmp_*.flac/wav)> [--out folder] [--sdk-include <fm1_open>/sdk/include]

needs: python3, numpy, scipy, soundfile, matplotlib, gcc.  The renderer is built next to ab_compare's one (outside the repo)."""
import argparse, json, os, subprocess, sys, tempfile
import numpy as np, soundfile as sf
import matplotlib; matplotlib.use("Agg")
import matplotlib.pyplot as plt
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import ab_compare as ab

NH = 40
def mono(path):
    x, sr = sf.read(path, dtype="float64", always_2d=True); return x[:, 0], sr

def track(x, sr, t0, t1, win=0.15, hop=0.075):
    """returns list of (t, f0, [dB level of harmonic n for n=1..NH])"""
    N = 1 << 16; out = []; n = int(win * sr); w = np.hanning(n); df = sr / N
    grid = 60 * (2.0 ** (np.arange(0, 2.4 * 1200, 6) / 1200.0))   # 60 .. ~300 Hz in 6-cent steps
    t = t0
    while t + win <= t1:
        seg = x[int(t * sr):int(t * sr) + n] * w
        S = 20 * np.log10(np.abs(np.fft.rfft(seg, N)) + 1e-9)
        sc = np.zeros(len(grid))
        for k, g in enumerate(grid):
            s = 0.0
            for h in range(1, 13):
                fh = g * h
                if fh > 0.45 * sr: break
                s += S[int(fh * 0.985 / df):int(fh * 1.015 / df) + 1].max() / np.sqrt(h)
            sc[k] = s
        f0 = grid[int(np.argmax(sc))]
        L = []
        for h in range(1, NH + 1):
            fh = f0 * h
            if fh > 12000: L.append(np.nan); continue
            L.append(S[int(fh * 0.985 / df):int(fh * 1.015 / df) + 1].max())
        out.append((t + win / 2, f0, np.array(L))); t += hop
    return out

def response(tr):
    """(frequency, level + 20 log10 n) points; the 1/n of the saw is removed"""
    P = []
    for t, f0, L in tr:
        for h in range(1, NH + 1):
            if not np.isnan(L[h - 1]): P.append((f0 * h, L[h - 1] + 20 * np.log10(h)))
    return np.array(P)

EDGES = 60 * 2.0 ** (np.arange(0, 7.3 * 12) / 12.0)   # 12 bins per octave, 60 Hz .. ~10 kHz
CEN = np.sqrt(EDGES[:-1] * EDGES[1:])
def binned(P):
    y = np.full(len(CEN), np.nan)
    for i in range(len(CEN)):
        m = (P[:, 0] >= EDGES[i]) & (P[:, 0] < EDGES[i + 1])
        if m.sum() >= 2: y[i] = np.median(P[m, 1])
    return y

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder"); ap.add_argument("--out", default="glide_report"); ap.add_argument("--sdk-include")
    args = ap.parse_args(); os.makedirs(args.out, exist_ok=True)
    exe = ab.build_renderer(ab.find_sdk(args.sdk_include))
    M = json.load(open(os.path.join(args.folder, "manifest.json")))
    T = [t for t in M["tests"] if t["device"] == "ms2000" and t["test"] == "porta"]
    if not T: sys.exit("no ms2000 'porta' recordings in the manifest")
    # bank with all programs, for the renderer
    sys.path.insert(0, os.path.join(HERE, "..", "..", "calib"))
    try: from ms1_compare import enc7
    except Exception as e: sys.exit("needs ms1_compare.py (for enc7) in ../../calib or on the path: %s" % e)
    data = b"".join(bytes(t["program_bytes"]) for t in T); data += bytes(254 * (128 - len(T)))
    bank = os.path.join(args.out, "grid.syx"); open(bank, "wb").write(bytes([0xF0, 0x42, 0x30, 0x58, 0x4C]) + bytes(enc7(data)) + bytes([0xF7]))
    rows = []; curves = {}
    for i, t in enumerate(T):
        fn = os.path.join(args.folder, os.path.splitext(t["file"])[0])
        fn = fn + (".flac" if os.path.exists(fn + ".flac") else ".wav")
        hw, sr = mono(fn); n0, n1 = t["notes"][0], t["notes"][1]; on0 = n0["on_s"]; off = n0["off_s"]; stag = n1["on_s"] - n0["on_s"]
        out = os.path.join(args.out, "r%d.wav" % i)
        subprocess.run([exe, bank, str(i + 1), out, "--notes", "%d,%d" % (n0["midi"], n1["midi"]), "--hold", str(off - on0), "--tail", "1.5", "--lead", str(on0), "--stagger", str(stag), "--fx", "0"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
        fm, sr2 = mono(out); os.remove(out)
        t0, t1 = n0["on_s"] + 0.6, off - 0.2
        a = response(track(hw, sr, t0, t1)); b = response(track(fm, sr2, t0, t1))
        pb = bytes(t["program_bytes"]); name = ("t%d " % pb[38 + 19] if pb[38 + 19] else "") + "c%d r%d" % (pb[38 + 20], pb[38 + 21])
        f0s = [x[1] for x in track(hw, sr, t0, t1, hop=1.0)]
        curves[name] = (binned(a), binned(b), a, b)
    # level offset: the same amount for every program (recording gain vs render): median over the plain-passband bins of the cutoff-36 / resonance-0 program
    ref = [k for k in curves if k == "c36 r0"] or [k for k in curves if k == "t1 c64 r0"]
    sel = (CEN > 80) & (CEN < 200)
    off_db = float(np.nanmedian((curves[ref[0]][0] - curves[ref[0]][1])[sel])) if ref else 0.0
    lines = ["Filter response from the pitch glide: MS-2000 (hardware) vs FM-2000 (render), level offset %.1f dB removed" % off_db, "",
             "%-14s | %-26s | %-26s | rms difference 80 Hz-5 kHz" % ("program", "MS-2000 peak (Hz, dB re passband)", "FM-2000 peak")]
    n = len(curves); cols = 4; rws = (n + cols - 1) // cols; fig, axs = plt.subplots(rws, cols, figsize=(5 * cols, 3.2 * rws), squeeze=False)
    for ax, (name, (ha, fa, A, B)) in zip(axs.ravel(), curves.items()):
        fa2 = fa + off_db; ok = ~np.isnan(ha) & ~np.isnan(fa2); band = ok & (CEN > 80) & (CEN < 5000)
        def pk(y):
            m = ~np.isnan(y) & (CEN > 60) & (CEN < 5000)
            if not m.any(): return (0, 0, 0)
            i = int(np.nanargmax(np.where(m, y, -1e9))); base = np.nanmedian(y[m & (CEN < 90)]) if (m & (CEN < 90)).any() else np.nanmedian(y[m])
            return (CEN[i], y[i], y[i] - base)
        pa, pb = pk(ha), pk(fa2)
        rms = float(np.sqrt(np.nanmean((ha - fa2)[band] ** 2))) if band.any() else float("nan")
        lines.append("%-14s | %6.0f Hz  %+5.1f dB (%+5.1f) | %6.0f Hz  %+5.1f dB (%+5.1f) | %5.1f dB" % (name, pa[0], pa[1], pa[2], pb[0], pb[1], pb[2], rms))
        ax.semilogx(CEN, ha, "k", lw=1.6, label="MS-2000"); ax.semilogx(CEN, fa2, "r", lw=1.2, label="FM-2000")
        ax.set_title(name, fontsize=9); ax.set_xlim(60, 8000); ax.grid(alpha=.3)
    for ax in axs.ravel()[n:]: ax.axis("off")
    axs[0][0].legend(fontsize=7); fig.suptitle("Filter response read from a pitch glide (level of each harmonic vs its frequency, saw 1/n removed)"); fig.tight_layout()
    png = os.path.join(args.out, "glide_response.png"); fig.savefig(png, dpi=110); open(os.path.join(args.out, "glide_response.txt"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines)); print("\nplot:", png)
if __name__ == "__main__":
    main()
