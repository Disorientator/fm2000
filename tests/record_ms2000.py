#!/usr/bin/env python3
"""Plays programs on a real Korg MS-2000 (or an MS-2000 plug-in) over MIDI and records the sound, as WAV files that ab_compare.py can read.

SETUP (once)
  1. A virtual MIDI port.  Windows: install loopMIDI (tobias-erichsen.de/software/loopmidi.html) and create a port, for example "FM2000 VST".
     macOS: Audio MIDI Setup > MIDI Studio > IAC Driver > enable, add a port.   Linux: `sudo modprobe snd-virmidi`.
  2. In the DAW (or a standalone host): a track with the MS-2000 plug-in, MIDI input = that port, MIDI channel 1 (or omni), input monitoring on.
  3. Audio to record: the plug-in's output must reach an INPUT device the script can read: a loopback driver (VB-Cable, Voicemeeter, an interface's
     loopback channels), or simply a cable from the interface output to its input.  Keep the level so a loud note peaks about -12 dBFS.
     (No loopback? use --no-record: the script only sends the MIDI and you record the track in the DAW yourself, one note per program.)
  4. pip install mido python-rtmidi sounddevice soundfile numpy

USAGE
  python record_ms2000.py --list                                                              (names of the MIDI outputs and audio inputs)
  python record_ms2000.py --midi-out "FM2000 VST" --audio-in "CABLE Output" --programs A07 --out recordings
  (--audio-in also takes the device number shown by --list, which is the safest when names repeat)
  python record_ms2000.py ... --programs A01-A16 B07 21-30                                     (slot numbers 1..128 also work)
  python record_ms2000.py ... --programs A07 --dry --out recordings
        --dry: record the take with the plug-in's delay / mod FX / EQ switched off (saved as A07_dry.wav).  The script pauses so you can switch the effects
        off in the plug-in by hand; or give MIDI controllers that do it: --cc 94=0 --cc 93=0 (CC number=value, sent after the program change, before the note).
One held note: C3 = MIDI 60 (--note 60 or --notes 60,64,67), velocity 100, held 4 s, 2 s tail: the same as ab_compare.py renders.
With --bank MS2000Factory.syx every program is sent to the synth as a SysEx dump (the synth's SysEx must be enabled; its stored programs are not used and nothing is saved).
Otherwise programs are chosen with MIDI program change (A01 = 0 by default; --program-offset 0 if the plug-in's numbering is shifted).  If the first file is the wrong
program or silent, the script says so: change --program-offset, the MIDI channel (--channel 1..16) or the DAW's track routing.  Finished files are skipped on a
re-run (--redo records them again).  Stop with Ctrl+C at any time."""
import argparse, os, re, sys, time

def slot_list(spec):
    out = []
    for s in spec:
        m = re.fullmatch(r"([A-Ha-h])(\d\d)(?:-(?:([A-Ha-h])?)(\d\d))?", s)
        if m:
            a = "ABCDEFGH".index(m.group(1).upper()) * 16 + int(m.group(2)); b = a if not m.group(4) else "ABCDEFGH".index((m.group(3) or m.group(1)).upper()) * 16 + int(m.group(4))
        else:
            m = re.fullmatch(r"(\d+)(?:-(\d+))?", s)
            if not m: sys.exit("program %r not understood (use A07, A01-A16 or 1-128)" % s)
            a = int(m.group(1)); b = int(m.group(2) or a)
        if not (1 <= a <= b <= 128): sys.exit("program range %r is outside 1..128" % s)
        out += list(range(a, b + 1))
    return out

def enc7(data):
    out = bytearray()
    for i in range(0, len(data), 7):
        g = data[i:i + 7]; out.append(sum(((b >> 7) & 1) << k for k, b in enumerate(g))); out.extend(b & 0x7F for b in g)
    return bytes(out)

def parse_bank(path):
    """programs (254 bytes each) of an MS2000 bank dump (.syx: 128 programs) or of a file of single-program dumps"""
    d = open(path, "rb").read()
    if len(d) < 7 or d[0] != 0xF0 or d[1] != 0x42 or d[3] != 0x58: sys.exit("not an MS2000 SysEx dump: " + path)
    n = 1 if d[4] == 0x40 else 128 if d[4] == 0x4C else sys.exit("unsupported dump type")
    raw = bytearray(); body = d[5:-1]
    for i in range(0, len(body), 8):
        g = body[i:i + 8]
        for k, b in enumerate(g[1:]): raw.append(b | (((g[0] >> k) & 1) << 7))
    return [bytes(raw[i * 254:(i + 1) * 254]) for i in range(n) if len(raw) >= (i + 1) * 254]

def pname(slot): return "ABCDEFGH"[(slot - 1) // 16] + "%02d" % ((slot - 1) % 16 + 1)

def find(names, want, what):
    hits = [n for n in names if want.lower() in n.lower()]
    if len(hits) != 1: sys.exit("%s %r: %s.  Available:\n  %s" % (what, want, "no match" if not hits else "several match", "\n  ".join(names) or "(none)"))
    return hits[0]

def pick_input(sd, want):
    """--audio-in is a device number (from --list) or part of its name.  The same device is listed once per driver type (MME, DirectSound, WASAPI, ASIO...): if only those
    copies match, one is chosen (MME first: it accepts any sample rate), otherwise the matches are shown."""
    devs = sd.query_devices(); H = sd.query_hostapis(); ins = [i for i, d in enumerate(devs) if d["max_input_channels"] > 0]
    if want.isdigit():
        if int(want) not in ins: sys.exit("device number %s is not an audio input (see --list)" % want)
        return int(want)
    hits = [i for i in ins if want.lower() in devs[i]["name"].lower()]
    if not hits: sys.exit("audio input %r: no match.  Run --list." % want)
    if len({devs[i]["name"] for i in hits}) > 1: sys.exit("audio input %r matches several different devices; use the number:\n%s" % (want, "\n".join("  %d  %s [%s]" % (i, devs[i]["name"], H[devs[i]["hostapi"]]["name"]) for i in hits)))
    order = ["MME", "Windows DirectSound", "Windows WASAPI", "Core Audio", "ALSA", "JACK Audio Connection Kit", "ASIO", "Windows WDM-KS"]
    hits.sort(key=lambda i: order.index(H[devs[i]["hostapi"]]["name"]) if H[devs[i]["hostapi"]]["name"] in order else 99)
    print("audio input: %d  %s [%s]" % (hits[0], devs[hits[0]]["name"], H[devs[hits[0]]["hostapi"]]["name"])); return hits[0]

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--list", action="store_true"); ap.add_argument("--midi-out"); ap.add_argument("--audio-in"); ap.add_argument("--programs", nargs="*", default=[]); ap.add_argument("--out", default="recordings")
    ap.add_argument("--channels", nargs="+", type=int, default=[1, 2], help="audio input channels to record (default 1 2)")
    ap.add_argument("--note", type=int, default=60); ap.add_argument("--notes"); ap.add_argument("--vel", type=int, default=100)
    ap.add_argument("--hold", type=float, default=4.0); ap.add_argument("--tail", type=float, default=2.0); ap.add_argument("--lead", type=float, default=1.0); ap.add_argument("--settle", type=float, default=0.8, help="seconds to wait after the program change")
    ap.add_argument("--sr", type=int, default=48000); ap.add_argument("--channel", type=int, default=1, help="MIDI channel 1..16"); ap.add_argument("--program-offset", type=int, default=-1, help="program change = slot + offset (A01 -> 0)")
    ap.add_argument("--bank", help="MS2000Factory.syx: send each program to the synth as a SysEx dump (edit buffer) instead of a program change, so the sound is exactly the file's program whatever is stored in the unit")
    ap.add_argument("--twice", action="store_true", help="send the program dump twice (for the FM-1, whose SysEx input may drop the first)")
    ap.add_argument("--dry", action="store_true"); ap.add_argument("--cc", action="append", default=[], help="N=V, sent after the program change (for the --dry take)"); ap.add_argument("--no-prompt", action="store_true")
    ap.add_argument("--no-record", action="store_true", help="only send MIDI (record the DAW track yourself)"); ap.add_argument("--redo", action="store_true")
    a = ap.parse_args()
    import mido
    if a.list:
        print("MIDI outputs:"); [print("  ", n) for n in mido.get_output_names()]
        try:
            import sounddevice as sd; H = sd.query_hostapis(); print("Audio inputs (number, name, driver type, channels; the same device shows once per driver type, any of them works):")
            [print("  %3d  %s  [%s, %d ch]" % (i, d["name"], H[d["hostapi"]]["name"], d["max_input_channels"])) for i, d in enumerate(sd.query_devices()) if d["max_input_channels"] > 0]
        except Exception as e: print("(sounddevice not available: %s)" % e)
        return
    if not a.midi_out or not a.programs: sys.exit("give --midi-out and --programs (see --list)")
    if not a.no_record and not a.audio_in: sys.exit("give --audio-in (or --no-record)")
    out = mido.open_output(find(mido.get_output_names(), a.midi_out, "MIDI output")); ch = a.channel - 1; notes = [int(x) for x in a.notes.split(",")] if a.notes else [a.note]
    cc = [tuple(int(v) for v in s.split("=")) for s in a.cc]
    if not a.no_record:
        import sounddevice as sd, soundfile as sf, numpy as np
        dev = pick_input(sd, a.audio_in)
    os.makedirs(a.out, exist_ok=True); suffix = "_dry" if a.dry else ""
    if a.dry and not a.cc and not a.no_prompt: input("Switch the plug-in's delay, mod FX and EQ OFF now, then press Enter... ")
    def panic(): [out.send(mido.Message("control_change", control=c, value=0, channel=ch)) for c in (123, 120)]
    bank = parse_bank(a.bank) if a.bank else None
    if bank and len(bank) < 128 and max(slot_list(a.programs)) > len(bank): sys.exit("the bank file holds only %d programs" % len(bank))
    first = True
    for slot in slot_list(a.programs):
        path = os.path.join(a.out, pname(slot) + suffix + ".wav")
        if os.path.exists(path) and not a.redo: print(pname(slot), "exists, skipped"); continue
        total = a.lead + a.hold + a.tail + 0.5; rec = None
        panic(); time.sleep(0.2)
        if not a.no_record:
            rec = sd.rec(int(total * a.sr + a.settle * a.sr), samplerate=a.sr, channels=max(a.channels), device=dev, dtype="float32"); t0 = time.time()
        if bank:
            dump = mido.Message("sysex", data=[0x42, 0x30 | ch, 0x58, 0x40] + list(enc7(bank[slot - 1]))); out.send(dump); time.sleep(a.settle * 0.5)
            if a.twice: out.send(dump); time.sleep(a.settle * 0.5)
        else: out.send(mido.Message("program_change", program=max(0, min(127, slot + a.program_offset)), channel=ch)); time.sleep(a.settle * 0.5)
        for n, v in cc: out.send(mido.Message("control_change", control=n, value=v, channel=ch))
        time.sleep(a.settle * 0.5 + a.lead)
        for n in notes: out.send(mido.Message("note_on", note=n, velocity=a.vel, channel=ch))
        time.sleep(a.hold)
        for n in notes: out.send(mido.Message("note_off", note=n, velocity=0, channel=ch))
        time.sleep(a.tail + 0.5)
        if a.no_record: print(pname(slot), "sent"); continue
        sd.wait(); x = rec[:, [c - 1 for c in a.channels]]; pk = float(np.abs(x).max()); pdb = 20 * np.log10(max(pk, 1e-9))
        sf.write(path, x, a.sr, subtype="PCM_24"); msg = "%s  peak %.1f dBFS" % (path, pdb)
        if pdb < -60: msg += "   SILENT: wrong MIDI port / channel / program change, or the plug-in's audio is not reaching this input"
        elif pdb > -1: msg += "   CLIPPING: lower the level"
        print(msg)
        if first and pdb > -60: print("   (listen to this first file: is it the right program?  If not, adjust --program-offset.)")
        first = False
    panic(); out.close()
if __name__ == "__main__":
    main()
