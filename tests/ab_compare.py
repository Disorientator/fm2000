#!/usr/bin/env python3
"""A/B comparison of the FM-2000 against recordings of a reference (the MS-2000 VST or the real MS2000).

For every recording it renders the same program through the real device synth (tests/render_wav.c, effects included), lines the two up and writes
a report: level, attack/decay/release, long-term spectrum in 1/3-octave bands, brightness over time, stereo width, and a plain-language list of the
largest differences.  Nothing in the firmware is touched.

RECORDING RULES (so the two sides play the same thing)
  - one held note: C3 = MIDI 60 (the MS2000 convention; --notes 60,64,67 for a chord), velocity 100, held --hold seconds (default 4), then released,
    keep recording for the tail (default 2 s).  Arp, sequencer, vocoder off.  Same output level for every recording.
  - name the files after the program: A07.wav (as the patch normally sounds, effects on) and A07_dry.wav (delay, mod FX and EQ switched off in the VST).
    Also accepted: 007.wav (slot number).

USAGE   (to compare the REAL FM-1 with the real MS-2000: record both at once with ms1_compare.py, then
  python ab_compare.py --cmp <the ms1_compare.py output folder> --out report          (programs are read from its manifest.json)
  or with two folders of WAV files of the same names:  --bank MS2000Factory.syx --rec ms2000 --fm fm1 --out report )
  python ab_compare.py --bank MS2000Factory.syx --rec recordings/A07.wav recordings/A07_dry.wav --out report
  python ab_compare.py --bank MS2000Factory.syx --rec recordings/        (every .wav in the folder)
  options: --notes 60  --hold 4  --tail 2  --vel 100  --sdk-include <fm1_open>/sdk/include  --lead-vst auto
needs: python3, numpy, scipy, matplotlib, gcc (to build the renderer once).   Needs the SDK headers only to compile: they are found in ../sdk/include or ../../sdk/include.
"""
import argparse, os, re, subprocess, sys, struct, glob, math
import numpy as np
from scipy import signal
import matplotlib; matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__)); DEV = os.path.dirname(HERE)

def find_sdk(arg):
    for c in ([arg] if arg else []) + [os.path.join(DEV, "sdk", "include"), os.path.join(DEV, "..", "sdk", "include"), os.path.join(DEV, "..", "..", "sdk", "include"), "/tmp/shots2/sdk/include"]:
        if c and os.path.isfile(os.path.join(c, "..", "include", "fm1_sdk.h")) or (c and os.path.isdir(c)): return os.path.abspath(c)
    sys.exit("SDK headers not found: pass --sdk-include <fm1_open>/sdk/include")

def build_renderer(sdk):
    import tempfile; bd = os.path.join(tempfile.gettempdir(), "fm2000_ab"); os.makedirs(bd, exist_ok=True); exe = os.path.join(bd, "render_wav" + (".exe" if os.name == "nt" else ""))   # built outside the repo
    srcs = [os.path.join(HERE, "render_wav.c"), os.path.join(DEV, "app", "ms1", "ms1_synth.c"), os.path.join(DEV, "app", "ms1", "ms1_fx.c")]
    if os.path.exists(exe) and all(os.path.getmtime(exe) >= os.path.getmtime(s) for s in srcs): return exe
    cmd = ["gcc", "-O2", "-w", "-DFM1_HOST_TEST", "-I", os.path.join(DEV, "app", "ms1"), "-I", sdk] + srcs + ["-lm", "-o", exe]
    print("building renderer:", " ".join(cmd)); subprocess.check_call(cmd); return exe

def read_wav(path):
    d = open(path, "rb").read()
    if d[:4] == b"fLaC":   # FLAC (pack_recordings.py makes these)
        import soundfile as sf; x, sr = sf.read(path, dtype="float64", always_2d=True); return x, sr
    if d[:4] != b"RIFF": sys.exit("not a WAV or FLAC file: " + path)
    pos = 12; fmt = None; data = None
    while pos + 8 <= len(d):
        cid = d[pos:pos + 4]; sz = struct.unpack("<I", d[pos + 4:pos + 8])[0]; body = d[pos + 8:pos + 8 + sz]
        if cid == b"fmt ": fmt = struct.unpack("<HHIIHH", body[:16]) + ((struct.unpack("<H", body[24:26])[0] if len(body) >= 26 else 0),)
        elif cid == b"data": data = body
        pos += 8 + sz + (sz & 1)
    tag, ch, sr, _, _, bits, ext = fmt
    if tag == 0xFFFE: tag = ext
    if tag == 3 and bits == 32: x = np.frombuffer(data[:len(data) // 4 * 4], "<f4").astype(np.float64)
    elif tag == 3 and bits == 64: x = np.frombuffer(data[:len(data) // 8 * 8], "<f8")
    elif tag == 1 and bits == 16: x = np.frombuffer(data[:len(data) // 2 * 2], "<i2") / 32768.0
    elif tag == 1 and bits == 24:
        b = np.frombuffer(data[:len(data) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32); v = b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16; v = np.where(v >= 1 << 23, v - (1 << 24), v); x = v / 8388608.0
    elif tag == 1 and bits == 32: x = np.frombuffer(data[:len(data) // 4 * 4], "<i4") / 2147483648.0
    else: sys.exit("unsupported WAV format %s/%s bits in %s" % (tag, bits, path))
    return x.reshape(-1, ch), sr

def to_sr(x, sr, want):
    if sr == want: return x
    g = math.gcd(int(sr), int(want)); return signal.resample_poly(x, want // g, sr // g, axis=0)

def db(x): return 20 * np.log10(np.maximum(x, 1e-9))

def envelope(m, sr, win=0.02):
    n = int(win * sr); k = len(m) // n; r = np.sqrt(np.mean(m[:k * n].reshape(k, n) ** 2, axis=1)); return r, win

def onset(m, sr):
    r, w = envelope(m, sr, 0.005); pk = r.max(); i = np.argmax(r > pk * 10 ** (-40 / 20)); return int(i * w * sr)

def third_octave(m, sr, f0=None):
    f, p = signal.welch(m, sr, nperseg=min(16384, len(m)), noverlap=None); centers = 1000 * 2 ** (np.arange(-13, 14) / 3.0); centers = centers[(centers >= 50) & (centers <= 16000)]
    out = []
    for c in centers:
        lo, hi = c / 2 ** (1 / 6), c * 2 ** (1 / 6); s = (f >= lo) & (f < hi); out.append(10 * np.log10(max(p[s].sum() * (f[1] - f[0]), 1e-18)) if s.any() else -180)
    return centers, np.array(out)

def centroid_track(m, sr, step=0.25, win=0.5):
    out = []; t = 0
    while (t + win) * sr <= len(m):
        seg = m[int(t * sr):int((t + win) * sr)] * np.hanning(int(win * sr)); sp = np.abs(np.fft.rfft(seg)); fr = np.fft.rfftfreq(len(seg), 1 / sr)
        out.append((t, (sp * fr).sum() / max(sp.sum(), 1e-12))); t += step
    return np.array(out)

def analyse(x, sr, hold, lead_mark=None):
    m = x.mean(axis=1); o = onset(m, sr); m2 = m[o:]; xs = x[o:]
    r, w = envelope(m2, sr, 0.02); rd = db(r)
    ref = rd[:int(hold / w)]; pk = ref.max()
    sus_a, sus_b = int(min(hold * 0.5, 1.0) / w), int(hold / w)
    sus = rd[sus_a:sus_b].mean() if sus_b > sus_a else pk
    lin = r[:int(hold / w)]; top = lin.max(); t10 = np.argmax(lin >= 0.1 * top) * w; t90 = np.argmax(lin >= 0.9 * top) * w
    out = dict(m=m2, x=xs, sr=sr, env=rd, w=w, peak_db=db(np.abs(xs).max()), rms_db=db(np.sqrt(np.mean(m2[:int(hold * sr)] ** 2))), sus_db=sus, att=t90 - t10, tpk=np.argmax(lin) * w)
    out["level_at"] = {t: (rd[int(t / w)] - pk if int(t / w) < len(rd) else None) for t in (0.5, 1.0, 2.0, 3.0) if t < hold}
    after = rd[int(hold / w):]; ref_lvl = rd[max(int(hold / w) - 3, 0):int(hold / w)].mean()
    idx = np.argmax(after < ref_lvl - 40) if (after < ref_lvl - 40).any() else len(after); out["rel40"] = idx * w
    mid, side = xs.mean(axis=1), (xs[:, 0] - xs[:, -1]) / 2 if xs.shape[1] > 1 else np.zeros(len(xs))
    out["width_db"] = db(np.sqrt(np.mean(side[:int(hold * sr)] ** 2))) - db(np.sqrt(np.mean(mid[:int(hold * sr)] ** 2)))
    out["corr"] = float(np.corrcoef(xs[:int(hold * sr), 0], xs[:int(hold * sr), -1])[0, 1]) if xs.shape[1] > 1 else 1.0
    a, b = int(0.2 * sr), int(max(hold, 0.6) * sr); out["bands"] = third_octave(m2[a:b], sr); out["cent"] = centroid_track(m2[:int(hold * sr)], sr)
    return out

def render(exe, bank, slot, wav, notes, hold, tail, vel, fx, sr):
    subprocess.check_call([exe, bank, str(slot), wav, "--notes", notes, "--hold", str(hold), "--tail", str(tail), "--vel", str(vel), "--fx", str(fx), "--sr", str(sr)], stderr=subprocess.DEVNULL)

def slot_of(name):
    m = re.match(r"^([A-Ha-h])(\d\d)", name)
    if m: return "ABCDEFGH".index(m.group(1).upper()) * 16 + int(m.group(2))
    m = re.match(r"^(\d{1,3})(?!\d)", name); return int(m.group(1)) if m else None

def single_dump(prog, path):
    """one program (254 bytes) as an MS2000 Current Program Data Dump file, for the renderer"""
    out = bytearray()
    for i in range(0, len(prog), 7):
        g = prog[i:i + 7]; out.append(sum(((b >> 7) & 1) << k for k, b in enumerate(g))); out.extend(b & 0x7F for b in g)
    open(path, "wb").write(bytes([0xF0, 0x42, 0x30, 0x58, 0x40]) + bytes(out) + bytes([0xF7]))

def compare(rec, args, exe, outdir, job=None):
    if job:   # a pair of recordings from ms1_compare.py (--cmp): the program bytes come from its manifest.json
        base = job["base"]; slot = 1; fx = 1; bank_file = os.path.join(outdir, base + "_program.syx"); single_dump(job["prog"], bank_file); args = argparse.Namespace(**vars(args)); args.hold, args.tail, args.notes = job["hold"], job["tail"], job["notes"]; args.fm = None
    else:
        base = os.path.splitext(os.path.basename(rec))[0]; slot = slot_of(base); bank_file = args.bank
        if slot is None or not 1 <= slot <= 128: print("skip (cannot read the program from the name):", rec); return None
        fx = 0 if re.search(r"dry|nofx|fx0", base, re.I) else 1   # (a program with the effects already switched off inside it is also fine)
    wav = os.path.join(outdir, base + "_fm2000.wav"); render(exe, bank_file, slot, wav, args.notes, args.hold, args.tail, args.vel, fx, 48000)
    a, sa = read_wav(wav); b, sb = read_wav(rec); a = to_sr(a, sa, 48000); b = to_sr(b, sb, 48000)
    H = analyse(a, 48000, args.hold); B = analyse(b, 48000, args.hold); A = H; src = "FM-2000"   # H = host render, B = reference
    if job and job.get("fm") and os.path.exists(job["fm"]): fa, fsr = read_wav(job["fm"]); A = analyse(to_sr(fa, fsr, 48000), 48000, args.hold); src = "real FM-1"
    elif args.fm:
        fp = os.path.join(args.fm, base + ".wav")
        if os.path.exists(fp): fa, fsr = read_wav(fp); A = analyse(to_sr(fa, fsr, 48000), 48000, args.hold); src = "real FM-1"
        else: print("no FM-1 recording for", base, "in", args.fm, "- using the host render")
    if job: lab = job["label"]
    else:
        try: import json; lab = json.load(open(os.path.join(os.path.dirname(rec), "manifest.json"))).get(base)
        except Exception: lab = None
    name = "%s%s (%s)" % (base, " - " + lab if lab else "", "slot %d, %s" % (slot, "effects off" if (not fx or (lab and "no effects" in lab)) else "as played") if not job else job["test"])
    # ---- findings
    F = []; c, la = A["bands"]; _, lb = B["bands"]; off = A["sus_db"] - B["sus_db"]
    d = (la - lb) - np.median(la - lb)   # spectrum shape difference after removing the overall level offset
    ROWS.append((name, float(np.sqrt(np.mean(d ** 2))), float(off), float(A["cent"][:, 1].mean() / max(B["cent"][:, 1].mean(), 1.0)), float(A["att"]), float(B["att"])))
    F.append("Level: the FM-2000 is %+.1f dB against the reference (sustain RMS %.1f vs %.1f dBFS); recordings may differ in gain, so the shape comparison below ignores it." % (off, A["sus_db"], B["sus_db"]))
    runs = []; i = 0
    while i < len(c):
        if abs(d[i]) >= 3: j = i
        else: i += 1; continue
        while j + 1 < len(c) and abs(d[j + 1]) >= 3 and np.sign(d[j + 1]) == np.sign(d[i]): j += 1
        runs.append((c[i], c[j], float(d[i:j + 1].mean()))); i = j + 1
    for lo, hi, v in sorted(runs, key=lambda r: -abs(r[2]))[:5]: F.append("Spectrum: %.0f-%.0f Hz is %.1f dB %s on the FM-2000." % (lo, hi, abs(v), "louder" if v > 0 else "quieter"))
    if not runs: F.append("Spectrum: all 1/3-octave bands within 3 dB of the reference once the level is matched.")
    ca, cb = A["cent"][:, 1].mean(), B["cent"][:, 1].mean(); F.append("Brightness (spectral centroid over the held note): %.0f Hz vs %.0f Hz on the reference (%+.0f%%)." % (ca, cb, 100 * (ca / cb - 1)))
    if abs(A["att"] - B["att"]) > 0.03 or abs(A["att"] / max(B["att"], 1e-3) - 1) > 0.4: F.append("Attack (10-90%%): %.0f ms vs %.0f ms on the reference." % (A["att"] * 1000, B["att"] * 1000))
    for t in A["level_at"]:
        la_, lb_ = A["level_at"][t], B["level_at"].get(t)
        if lb_ is not None and la_ is not None and abs(la_ - lb_) > 3: F.append("Envelope: %.1f s after the start the FM-2000 is %.1f dB below its peak, the reference %.1f dB." % (t, -la_, -lb_))
    if abs(A["rel40"] - B["rel40"]) > 0.25 and abs(A["rel40"] / max(B["rel40"], 1e-3) - 1) > 0.3: F.append("Release (time to -40 dB after the key goes up): %.2f s vs %.2f s on the reference." % (A["rel40"], B["rel40"]))
    if abs(A["width_db"] - B["width_db"]) > 3 and max(A["width_db"], B["width_db"]) > -60: F.append("Stereo: side-to-mid ratio %.1f dB vs %.1f dB on the reference (correlation %.2f vs %.2f)." % (A["width_db"], B["width_db"], A["corr"], B["corr"]))
    if len(F) == 1 + (1 if not runs else 0) + 1: F.append("No other difference above the thresholds.")
    if src == "real FM-1":
        dd = H["bands"][1] - A["bands"][1]; dd = dd - np.median(dd)
        F.append("Host render against the real FM-1: shape distance %.1f dB (level %+.1f dB, brightness %.0f Hz vs %.0f Hz). Small = the PC render can be trusted as a stand-in for the unit." % (np.sqrt(np.mean(dd ** 2)), H["sus_db"] - A["sus_db"], H["cent"][:, 1].mean(), A["cent"][:, 1].mean()))
    F = [x.replace("the FM-2000", "the " + src) for x in F]
    # ---- plot
    fig, ax = plt.subplots(2, 3, figsize=(17, 9)); fig.suptitle(name + "   (blue = %s, orange = reference%s)" % (src, ", green dashed = host render" if src != "FM-2000" else ""))
    for X, col in ((A, "tab:blue"), (B, "tab:orange")):
        t = np.arange(len(X["env"])) * X["w"]; ax[0, 0].plot(t, X["env"], col); ax[0, 1].semilogx(c, X["bands"][1] - np.median(X["bands"][1]) if False else X["bands"][1], col); ax[0, 2].plot(X["cent"][:, 0], X["cent"][:, 1], col)
    if src != "FM-2000":
        ax[0, 0].plot(np.arange(len(H["env"])) * H["w"], H["env"], "tab:green", ls="--", lw=0.8); ax[0, 1].semilogx(c, H["bands"][1], "tab:green", ls="--"); ax[0, 2].plot(H["cent"][:, 0], H["cent"][:, 1], "tab:green", ls="--")
    ax[0, 0].set_title("Level over time (dB, 20 ms RMS)"); ax[0, 0].axvline(args.hold, color="gray", ls=":"); ax[0, 0].set_ylim(max(A["env"].max(), B["env"].max()) - 80, max(A["env"].max(), B["env"].max()) + 3); ax[0, 0].set_xlabel("s")
    ax[0, 1].set_title("Average spectrum, 1/3-octave bands (dB)"); ax[0, 1].set_xlabel("Hz"); ax[0, 2].set_title("Spectral centroid (Hz)"); ax[0, 2].set_xlabel("s")
    for k, (X, ttl) in enumerate(((A, src), (B, "reference"))):
        n = min(len(X["m"]), int(args.hold * 48000 * 1.6)); f, tt, S = signal.spectrogram(X["m"][:n], 48000, nperseg=2048, noverlap=1536); ax[1, k].pcolormesh(tt, f, 10 * np.log10(S + 1e-14), vmin=-120, vmax=-30, shading="auto"); ax[1, k].set_ylim(0, 12000); ax[1, k].set_title("Spectrogram: " + ttl)
    ax[1, 2].axis("off"); ax[1, 2].text(0, 1, "\n\n".join(re.sub(r"(.{60}\S*)\s", r"\1\n", s) for s in F), va="top", fontsize=8.5, family="monospace")
    fig.tight_layout(); png = os.path.join(outdir, base + "_compare.png"); fig.savefig(png, dpi=90); plt.close(fig)
    return name, F, png

ROWS = []   # one row per comparison: name, shape distance (dB), level offset (dB), brightness ratio, attack FM-2000, attack reference

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bank"); ap.add_argument("--rec", nargs="*", default=[]); ap.add_argument("--cmp", help="output folder of ms1_compare.py: every pair of recordings (MS-2000 and FM-1) in its manifest.json is compared, with the program bytes taken from the manifest"); ap.add_argument("--out", default="ab_report")
    ap.add_argument("--fm", help="folder with recordings of the REAL FM-1 (same file names as the reference). The FM-1 recording is then compared with the reference, and the host render is drawn as a third line and compared with the real FM-1")
    ap.add_argument("--notes", default="60"); ap.add_argument("--hold", type=float, default=4.0); ap.add_argument("--tail", type=float, default=2.0); ap.add_argument("--vel", type=int, default=100); ap.add_argument("--sdk-include")
    args = ap.parse_args(); os.makedirs(args.out, exist_ok=True); exe = build_renderer(find_sdk(args.sdk_include))
    files = []
    for r in args.rec: files += sorted(glob.glob(os.path.join(r, "*.wav"))) if os.path.isdir(r) else [r]
    if not args.cmp and (not args.bank or not files): sys.exit("give --bank and --rec (or --cmp <ms1_compare output folder>)")
    res = []
    if args.cmp:
        import json; man = json.load(open(os.path.join(args.cmp, "manifest.json"))); by = {}
        for t in man["tests"]: by.setdefault((t["slot"], t["test"]), {})[t["device"]] = t
        for (slot, test), d in sorted(by.items(), key=lambda kv: (kv[0][0] < 1000, kv[0][0] if kv[0][0] < 1000 else 0, kv[0][0])):
            def here(t):   # the manifest names .wav files; pack_recordings.py turns them into .flac
                if not t: return None
                for ext in (".wav", ".flac"):
                    p = os.path.join(args.cmp, os.path.splitext(t["file"])[0] + ext)
                    if os.path.exists(p): return dict(t, file=os.path.basename(p))
                return None
            ref = here(d.get("ms2000")); fmt = here(d.get("fm1"))
            if not ref or not os.path.exists(os.path.join(args.cmp, ref["file"])): print("no MS-2000 recording for slot", slot, test); continue
            n = ref["notes"]; job = dict(base="%04d_%s" % (slot, test), label="%s %s" % (ref["label"] if ref["label"] != "REF" else "", ref["patch"]), test=test, prog=bytes(ref["program_bytes"]),
                                         hold=n[0]["off_s"] - n[0]["on_s"], tail=ref["length_s"] - n[0]["off_s"], notes=",".join(str(x["midi"]) for x in n), fm=os.path.join(args.cmp, fmt["file"]) if fmt else None)
            x = compare(os.path.join(args.cmp, ref["file"]), args, exe, args.out, job)
            if x: res.append(x)
    res += [x for x in (compare(f, args, exe, args.out) for f in files) if x]
    with open(os.path.join(args.out, "summary.csv"), "w") as o:
        o.write("name,shape_distance_db,level_offset_db,brightness_ratio,attack_fm2000_s,attack_reference_s\n")
        for r in sorted(ROWS, key=lambda r: -r[1]): o.write('"%s",%.2f,%.2f,%.3f,%.3f,%.3f\n' % r)
    with open(os.path.join(args.out, "report.md"), "w") as o:
        o.write("# FM-2000 vs reference\n\nnotes %s, hold %.1f s, velocity %d. Positive dB = louder on the FM-2000 / real FM-1 side.\n\n" % (args.notes, args.hold, args.vel))
        if ROWS:
            o.write("## Ranking (worst first): shape distance = rms difference of the 1/3-octave spectrum after matching the level\n\n| program | shape dB | level dB | brightness x | attack ms (FM-2000 / ref) |\n|---|---|---|---|---|\n")
            for r in sorted(ROWS, key=lambda r: -r[1]): o.write("| %s | %.1f | %+.1f | %.2f | %.0f / %.0f |\n" % (r[0], r[1], r[2], r[3], r[4] * 1000, r[5] * 1000))
            o.write("\n")
        for name, F, png in res: o.write("## %s\n\n![](%s)\n\n" % (name, os.path.basename(png)) + "\n".join("- " + s for s in F) + "\n\n")
    for name, F, png in res: print("\n== " + name); [print(" -", s) for s in F]
    print("\nreport:", os.path.join(args.out, "report.md"))
if __name__ == "__main__":
    main()
