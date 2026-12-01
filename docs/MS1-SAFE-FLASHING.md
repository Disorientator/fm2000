# FM-2000: flashing safely, and what to do when it goes wrong

Written after the first boot-loop incidents (late November 2026). Everything here was learned on a real FM-1.

## The routine (every flash)

From `fm1_open\sdk`:

1. `.\Build.ps1 -FirmwareOnly -Toolchain 'C:\JL\pi32'` - must end with "SRAM/BLE/USB checks passed".

From `fm1_open`:

2. `.\Make-MS1-Workbench.ps1`, then (re)start the server: `cd build\ms1-workbench ; python -m http.server 8000`.
3. `.\Preflight-MS1.ps1` - must end with **PREFLIGHT OK**. It refuses a stale build, any call from FM-2000's SRAM code into flash, too little heap, and a workbench page older than the firmware.
4. Edge, `http://localhost:8000`, Ctrl+F5, **Device update** tab, Connect. From FM-2000 the page recognises the unit (identity `FM-1_8051001`) and offers **Start update**. From stock V15 it shows `FM-1_015` and needs **Force flash**.
5. Tick the backup box, flash, and touch nothing until the page finishes. Direct USB, no other MIDI software or updater tabs, PC awake, FM-1 charged.
6. Ignore the page's "sample initialization is incomplete" notice: FM-2000 does not use samples. Do not write the built-in sample bank.

## Why Preflight exists

The audio interrupt (SRAM code) must never call code that lives in flash. Flash is unreadable while it is being erased or written; an interrupt that jumps into it hangs, the watchdog resets the unit, and it boot-loops. The compiler can hide such calls (a struct copy becomes `memcpy`, a zero-fill becomes `memset`, a helper function is simply not marked `MS1_AUDIO_CODE`). The build's own checks do not catch this; `Preflight-MS1.ps1` does, by reading the disassembly. Rules for new audio code: mark every helper `MS1_AUDIO_CODE`, copy and clear with the volatile loops (`copy_bytes`, `zero_bytes`), keep tables in `MS1_AUDIO_DATA`, no libc or libm.

## Safe mode (features off at boot)

If a build misbehaves at start-up, make a build whose new features start switched off:

```
.\Set-MS1-Features.ps1 -Default 0      # then rebuild, Preflight, flash
```

Then enable them one at a time from `ms1_bank_sender.html` section 4 (effects, motion sequencer, controllers, arpeggiator). The setting is never saved, so a power cycle always returns to the build's default. Put it back with `-Default 15`. Custom SysEx: `F0 7D 'M' 'S' '1' 03 <mask> F7` sets the mask (reply cmd 0x43), `04` reads it (reply 0x44).

## If the FM-1 stops booting

| What you see | What it is | What to do |
|---|---|---|
| Page says "Update incomplete" or "Timed out waiting for reconnection"; screen flashes black about every half second; PC sees no USB device | The image was written completely, and the new firmware crashes at start-up (boot loop). The update loader is not engaged because the image is complete. | Do not power-cycle repeatedly. Recover with the RP2040 (below), then fix the firmware. |
| Page stops part-way; unit shows nothing or the loader | Interrupted write. The page can resume. | Reload the **same** page version, Connect; if it offers to continue, run the update again. |
| Unit plays but something sounds wrong | Not a boot problem | Flash `ms1_device_baseline_v1.zip` or `ms1_device_v2_working_featuresOn.zip` sources. |

A hub does not matter; it was not the cause.

### RP2040 recovery (worked on 26 Nov 2026)

Guide: https://github.com/GoodPerson42/FM1-Unbricking-For-Dummies (uses the "MvaveFM1Unbricker" archive by Quixotic7; read its scripts before running them).

- Hardware: an RP2040 board (Seeed XIAO RP2040 worked; pins D6 = GPIO0 and D7 = GPIO1 replace the guide's `0` and `1`), a USB-C cable with exposed wires: black to GND, green to the TX pin, white to the RX pin, red unconnected.
- Firmware to restore: the official V15 package already in the repo, `sdk\firmware\FM-1_015.fwsc` (SHA-256 `db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a`; the guide calls it `FM-1v15.fwsc`).
- Then go back to V15 and flash FM-2000 again from there if you prefer (FM-2000 to FM-2000 also works).

### Not possible from our side

- A button-at-power-on recovery gesture: the SDK gives the application no way to reach the update loader, and the bootloader is sealed.
- A fix for the pop when switching the unit off: no power-off notification and no codec control exist. The power-on pop was reduced by a short silent hold and fade-in in `ms1_app.c`.

## Files

| File | Purpose |
|---|---|
| `Preflight-MS1.ps1` | pre-flash gate (read-only) |
| `Check-MS1-Calls.ps1` | the call check alone, with a function listing |
| `Set-MS1-Features.ps1` | choose what starts on at power-up |
| `Make-MS1-Workbench.ps1` | builds the flashing page around the firmware |
| `ms1_device_baseline_v1.zip` | first working firmware (no effects, no sequencer, no arpeggiator) |
| `ms1_device_v2_working_featuresOn.zip` | first working firmware with everything on |
