# FM-2000

Unofficial community firmware for the M-VAVE FM-1 that emulates the Korg MS2000.
Built on M-VAVE's fm1_open. Not affiliated with M-VAVE or Korg.

Flasher, bank uploader, patch export and help: https://fm2000.disorientator.workers.dev/

FM-2000 is the product name; the source uses the internal codename "MS1"
(app/ms1/, Make-MS1-Release.ps1, and the MS1 SysEx ID).

Licence: GPLv3 with the FM1 SDK linking exception (see LICENSE.md and THIRD_PARTY.md).

# FM-2000 (internal name MS-1) for the M-VAVE FM-1: device sources (first test build)

Status: **written and host-tested, never compiled for the FM-1.** The JieLi toolchain is not reachable
from the session that wrote this, so nothing here has run on a device. Expect a first-build fix or two.

## What it is
The MS-1 synth core (`app/ms1/ms1_synth.*`, the same C file the browser simulator runs) plus a thin
application layer, replacing the DX7/303/808/PSG/sampler/sequencer application of `fm1_open`.
The sealed `libfm1_engine.a` stays linked (it owns USB, BLE, MIDI transport and the update path) but its
instrument renderer is no longer called: `app/board/audio.c` calls `ms1_app_render()` instead.

## Install and build (Windows, as for the stock SDK)
1. Clone `https://github.com/m-vave/fm1_open` and make sure its own build works first.
2. `powershell -ExecutionPolicy Bypass -File Install-MS1.ps1 -Sdk C:\path\to\fm1_open`
   (moves the old application files to `app-groove-backup\`; nothing is deleted).
3. `build.bat --package`, then flash the `.fwsc` with the usual web updater.
   `app/version.h` carries a placeholder update identity (`FM-1_8051001`); change it if needed.
Please send me the full build log if it fails; link errors will name the missing symbol.

## Files
| file | role |
|---|---|
| `app/ms1/ms1_synth.c/.h`, `ms1_math.h`, `ms1_config.h` | synth core (libm-free, audio code in SRAM via `FM1_AUDIO_CODE`) |
| `app/ms1/ms1_app.c/.h` | audio hook, MIDI input, SysEx, program handling, stubs for the hooks the sealed library expects |
| `app/ms1/ms1_store.c/.h` | 128 programs in user Flash, CRC-protected, written 400 ms after the last change |
| `app/ms1/ms1_ui.c`, `ms1_font.h` | 240x240 text UI, encoders, buttons, keys |
| `app/board/audio.c` | stock file with one change: `ms1_app_render(rendered)` replaces `fm1_engine_render(...)` |
| `tests/host_app_test.c` | host test against a fake SDK (flash, MIDI, SysEx, screen, controls) |

## Controls (provisional: the button numbering is my guess from the SDK headers)
Encoder 1: program 1-128. Encoders 2-7: the six parameters on screen. Button 1: page A/B. Button 2: timbre 1/2.
Button 3: store (press twice). Buttons 4/5: octave. Button 6: all notes off. MASTER knob: level. Keys F3..G5.
The screen's third line from the bottom shows **DSP peak %** of the 2.9 ms block deadline and the overrun
count. **Please report these numbers** with a note-heavy patch (e.g. a 4-note chord on a Layer program).

## Getting programs onto the device
There is no factory content in the firmware. Programs reach it through SysEx (USB, DIN or BLE MIDI), one
program at a time because the SDK hook accepts at most 1024 bytes:
1. MS2000 "current program data dump" `F0 42 3g 58 40 <data> F7` loads the edit buffer.
2. `F0 7D 4D 53 31 01 <slot> F7` stores the edit buffer in slot 0-127; the device answers `... 41 <slot> F7`.
3. `F0 7D 4D 53 31 02 <slot> F7` selects a slot (`... 42 <slot> F7`). MIDI Program Change 0-127 also selects.
4. `F0 7D 4D 53 31 06 <n> F7` reads the edit buffer out for the export page: n = 0..126 returns
   `F0 7D 4D 53 31 47 <n> <b0 low7> <b1 low7> <msb bits> F7` (program bytes 2n and 2n+1; bit 0/1 of the last byte are their bit 7);
   n = 127 returns `... 48 00 <3 x 7-bit checksum> F7` (same checksum as command 5). Replies are 11 bytes.
The release site's `export.html` uses this to make a `.syx`, a QR code and a share link (`#z=` raw-deflate, `#p=` raw, base64url).

## Known gaps
No effects (delay, mod FX, EQ), arpeggiator, motion sequencer, pitch bend / mod wheel, or MIDI1/MIDI2 modulation
sources. Vocoder programs are refused. Filter-envelope accuracy is being refitted (see the chat). Sample rate
is taken as the real 44118 Hz I2S rate. Flash writes are sector read-modify-write: a power cut during a write
can lose the other 15 programs in that sector.

## Licence note
The stock files here (`audio.c`, `version.h`) carry M-VAVE's GPL-3.0 + linking exception. The new files were
written for this project; the firmware binary as a whole is distributed under the terms of the SDK's app code.

## Flashing safely
Run `.\Preflight-MS1.ps1` after every build and read `docs\MS1-SAFE-FLASHING.md` before flashing; it explains the routine, safe mode (`Set-MS1-Features.ps1`) and how to recover a unit that will not boot.
