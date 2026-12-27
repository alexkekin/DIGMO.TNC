# digmo — console utility for the DIGMO.TNC modem

`digmo` reads and changes the modem's settings, shows its statistics, runs the set-up helpers
(level meter, automatic input gain, twist measurement, test tones) and prints the KISS / AX.25
traffic the modem hears. It talks to the modem over its USB CDC port using the protocol in
[CUSTOM_KISS.md](../../CUSTOM_KISS.md).

One self-contained executable per platform, no runtime dependencies:

- Linux x86_64 (static): `bin/linux/digmo`
- Windows x86_64: `bin/windows/digmo.exe`
- macOS (universal, Apple Silicon and Intel, macOS 11+): no ready-made binary; build it on the Mac
  from source, see [macOS](#macos-build-from-source).

While `digmo` runs, no other program can use the modem's port, and the other way round.

The examples below are the output of the program itself (the unit tests run it against a simulated
modem); the values are illustrative, not captured from a board.

## Usage

```
digmo [-p PORT] [-t SECONDS] [-v] COMMAND [ARGS]

  ports                       list candidate ports and which answer as DIGMO.TNC
  info                        hardware/firmware version, serial number, API, capabilities
  get                         all settings, in human units
  set NAME=VALUE ...          change settings in RAM, then read them back
  save                        write settings to flash
  stats [--watch N] [--raw]   all counters; --watch redraws every N s with deltas
  stats --reset               reset counters
  reset-rx                    re-initialise the receiver
  level [--stream]            input level once, or every 100 ms until Ctrl+C
  meter [on|off]              RX level setup mode (LED scale on DCD/RX/ERROR)
  adjust                      automatic input gain
  twist                       measure input twist (5 s)
  tone mark|space|both [--time S]
  tone stop
  loopback [--mode internal|pins] [--count N]  send N test frames without PTT and check them
  monitor [-o FILE] [--hex] [--all]
  flash FILE.bin               write new firmware through the bootloader
```

Global options:

- `-p PORT`: `COM5` (also `\\.\COM12`; any COM number works) on Windows, `/dev/ttyACM0` on Linux.
  Without it `digmo` looks for the modem itself (see "Port discovery").
- `-t SECONDS`: reply timeout, decimals allowed. Default 1 s; `save` 10 s, `adjust` 20 s,
  `twist` 8 s. `-t` overrides all of them.
- `-v`: print every KISS frame sent and received, in hex, on stderr.
- `--version`, `--help`.

Ctrl+C is safe everywhere: a level stream is stopped, a test tone is switched off (PTT released),
the port and the log file are closed. During `adjust`, `twist` and `save` the modem finishes the
work on its own; `digmo` does not wait. The same clean-up runs on SIGTERM and SIGHUP (Linux) and
when the console window is closed or the session ends (Windows). On Windows the process is
killed soon after the close event, so the clean-up has about 1.5 s.

Failures are reported on stderr: `digmo: no reply from the modem (timeout)` (exit 3),
`digmo: lost the port (I/O error)` (exit 2), or a message that is specific to the command.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | success |
| 1 | usage error |
| 2 | port not found, cannot be opened, or lost during the command (for example USB unplugged) |
| 3 | no reply (timeout), or the modem ignored the request |
| 4 | the device on the port is not a DIGMO.TNC |
| 5 | file error (the `monitor -o` log; `flash`: the firmware file cannot be read or is not a valid application image) |
| 6 | unsupported firmware (statistics format) |
| 7 | `loopback` failed: some frames not received intact, receiver overruns, or the modem refused the test |
| 8 | `flash` failed: the bootloader did not appear, refused a request, did not answer, or the written image did not verify |

If the modem's firmware version differs from the one `digmo` was built for, a one-line warning
goes to stderr and the command continues.

## Port discovery

Candidates are ports with USB VID `0483` / PID `5740` (ST's generic ids, so other STM32 boards
match too): on Linux `/dev/ttyACM*` through sysfs, on Windows ports-class devices through
SetupAPI, on macOS serial devices through IOKit (callout devices `/dev/cu.*`). Without `-p`, `digmo` asks each candidate for its hardware version and uses the one
that answers `DIGMO.TNC...`. None found, or more than one: error (exit 2); several are listed and `-p`
is required. When none is found, candidate ports that could not be opened (for example because
Dire Wolf or another program holds them) are listed with the reason.

The probe writes one SetHardware frame (get hardware version) to every `0483:5740` port. On
Linux, ModemManager may probe `ttyACM*` devices with these ST ids at the same time; add a udev
rule with `ID_MM_DEVICE_IGNORE=1` for the modem if that gets in the way.

```
$ digmo ports
COM7  USB Serial Device (COM7)  DIGMO.TNC 1.0.0
COM8  USB Serial Device (COM8)  DIGMO.TNC bootloader 1.0.0
COM9  USB Serial Device (COM9)  not answering
```

Every candidate is first asked for the bootloader (one HELLO frame, 300 ms; the modem's firmware
ignores it), then for the KISS hardware version. A module waiting in the bootloader shows up as
`DIGMO.TNC bootloader <version>`; other commands than `flash` do not talk to it.

## Commands

### info

```
$ digmo info
Hardware       DIGMO.TNC.V.1.0
Firmware       2.2.0
Serial         0123456789ABCDEF01234567
API            2.1
Capabilities   0x0806 (eeprom-save, input-auto-adjust, firmware-version)
Modem          AFSK 1200
Supported      AFSK 1200, AFSK 300, FSK 9600, M17 Packet
PTT            simplex
Digipeater     none
input-gain min   0
input-gain max   4
input-twist min  -3
input-twist max  9
```

`PTT` is the PTT style (`simplex` or `multiplex`), `Digipeater` the callsign stored in the modem
(`none` when unset). When the digipeater jumper (PB11) is closed but no callsign is saved, `info` adds
`Digipeater jumper closed, no callsign saved - running as a normal TNC`. The callsign `info` shows is the one in the modem's RAM:
the digipeater starts after a reset only if it was written to flash with `digmo save`.

If the modem is in safe mode (start-up failed three times in a row; audio, transmit and saving are
off, only KISS and the statistics work), `info` starts with a report:

```
SAFE MODE: start-up failed 3 times in a row; audio, transmit and saving are off.
Last failed start: watchdog (reset by iwdg), reached: clocks periph scheduler usb
  pc 0x00000000  lr 0x00000000  cfsr 0x00000000  addr 0x00000000  watchdog mask 0x2 (checked in: io; missing: modem)
Safe-mode resets: 0
Power off to leave safe mode; this record is lost then.
```

It names the fault, the reset cause, the start-up stages reached and the registers saved at the
fault. A crash after a successful start is reported the same way (`Last crash: ...`). `save`,
`level`, `adjust`, `twist` and `tone` that time out in safe mode print
`not available in safe mode (see digmo info)` and exit with code 3. Older firmware without these
statistics: `info` skips the report.

### get

Modem speed, audio settings (with the PTT style), KISS parameters (port 0), then the digipeater callsign.

```
$ digmo get
Modem
  modem        1200 (AFSK 1200)
  m17-can      0
  m17-tx-invert off

Audio
  input-gain   2 (x-7)
  input-twist  +0 dB
  output-gain  255 (0.0 dB)
  output-twist 50 (mark 100 %, space 100 %)
  passall      off
  ptt          simplex

KISS parameters (port 0)
  txdelay      500 ms
  persist      63 (25.0 %)
  slottime     100 ms
  txtail       0 ms
  duplex       half

Digipeater
  digi-call    none
```

### set

`set NAME=VALUE ...` validates every argument first (an error sends nothing), applies them in
order and reads everything back, marking values that differ from what was asked.

| Name | Value |
|---|---|
| `modem` | `1200` (AFSK 1200, Bell 202 VHF) / `300` (AFSK 300, HF SSB) / `9600` (FSK 9600 G3RUH) / `m17` (M17 Packet 4FSK) |
| `m17-can` | `0..15` (M17 Channel Access Number, default `0`) |
| `m17-tx-invert` | `off` / `on` (invert M17 4FSK TX symbol polarity; RX auto-detects polarity) |
| `input-gain` | `0..4` |
| `input-twist` | `-3..9` (dB) |
| `output-gain` | `0..255` |
| `output-twist` | `0..100` |
| `passall` | `on` / `off` |
| `ptt` | `simplex` / `multiplex` |
| `digi-call` | `CALL[-SSID]` (1..6 letters or digits, SSID 0..15) or `none` |
| `txdelay` | ms (multiple of 10), or `Nu` for N units of 10 ms |
| `persist` | `0..255` |
| `slottime` | ms |
| `txtail` | ms |
| `duplex` | `full` / `half` |

All KISS parameters apply to port 0 (ports 1–15 are ignored; `.0`/`.1` port suffixes are not used).
`modem=1200|300|9600|m17` switches the active mode live in RAM as soon as the modem is idle; run `digmo save` to persist it across power cycles.

`ptt=multiplex` selects the multiplexed PTT output style, `ptt=simplex` (default) the plain one.
`digi-call` sets the callsign of the WIDE1-1 fill-in digipeater (case is folded; `none` clears it).
Path aliases (`WIDE` followed by a digit, `TRACE` with an optional digit, `RELAY`) are refused as a callsign.
The text is checked locally (an error sends nothing); a callsign the modem rejects exits with 1.
Like the other settings it lives in RAM until `digmo save`; the digipeater starts only if the
jumper is closed at power-up and a callsign is saved. (`digi-call` alone is not enough: run `digmo save`.) In digipeater mode the modem drops every byte
from the host, so `digmo` cannot talk to it then: remove the jumper and reset to change settings.

```
$ digmo set modem=1200 input-gain=2 txdelay=300
...
Changed in RAM only; run 'digmo save' to keep.
```

### save

Writes the settings and the KISS parameters to flash. The modem waits until it is idle (PTT off,
no signal on the active speed, empty transmit queue), then answers.

```
$ digmo save
saved
```

On timeout: exit 3, with a pointer to counter 52 (`save_errors`).

### stats

```
$ digmo stats
...
uptime_s                       3725  1:02:05
load_cycles_avg               16800  (10.0 % CPU)
peak                          16384  (50.0 % FS)
```

`--raw` prints `id name value` lines for scripts. `--watch N` redraws every N seconds and shows
the increase of counters since the previous sample (`+N`); gauges show the current value.
`--reset` zeroes the counters. Ids unknown to `digmo` are shown as `id_NN`. The digipeater counters are `digi_repeated`, `digi_dupes`, `digi_drop_full` and
`host_bytes_ignored` (bytes from the host dropped in digipeater mode).
The safe-mode record is `safe_mode`, `safe_refused` (counter), `boot_fails`, `safe_resets` and the
`normal_*` and `safe_*` register snapshots (`info`, `stages`, `pc`, `lr`, `cfsr`, `addr`; ids 58-73);
the load probe of the normal-mode record is `normal_blocks`, `normal_cycles_max`, `normal_cycles_last` and
`normal_uptime_ms` (ids 74-77). `digmo info` decodes the `info` word and prints the probe as a `modem load:` line.
The receiver profile `stage_bpf`, `stage_1200`, `stage_300` (ids 78-80), `stage_9600` (id 83), and `stage_m17` (id 86) is the live average CPU cycles per
block of each receiver path (one block = 168000 cycles); `rx_good_9600`/`rx_bad_9600` are ids 81-82 and `rx_good_m17`/`rx_bad_m17` are ids 84-85.

### reset-rx

Re-initialises the receiver (statistics are kept): `receiver re-initialised`.

### level, adjust, twist

```
$ digmo level
Vpp 50.0 % FS (-6.0 dBFS)  avg 32768  min 16384  max 49144
$ digmo level --stream        # every 100 ms until Ctrl+C
$ digmo adjust
input gain 1 -> 2
saved
$ digmo twist
mark 1.5 dB, space -0.5 dB -> set input-twist=2
```

Set the radio's volume and open the squelch (or wait for traffic) before `adjust`. With a silent
input the step is unchanged. `twist` needs a 1200 baud signal; without one it says
`no 1200 baud signal heard`.

### meter

```
$ digmo meter on
meter on
$ digmo meter
meter on
$ digmo meter off
meter off
```

Enters, queries, or exits the board's RX level setup mode (`0xC8`): the onboard `PA8` LED blinks at
5 Hz (50 ms pulse), TX/PTT and digipeater repeating are paused, and `DCD` (yellow) / `RX` (green) /
`ERROR` (red) show the live in-band receive level and clipping. The mode stays active after `digmo`
exits and automatically turns off after 5 minutes (or when toggled off with `digmo meter off` or by
holding the `KEY` button on `PC13` for > 2 s). If the modem is busy (transmitting, loopback, or
`adjust`), `digmo meter on` prints `digmo: modem is busy` on stderr and exits 3; in safe mode it
prints `not available in safe mode (see digmo info)` and exits 3.

### tone

```
$ digmo tone mark --time 5
$ digmo tone both
$ digmo tone stop
```

Keys the transmitter at once (no CSMA) with a mark, space or alternating tone in the configured
modem mode (1200/2200 Hz for 1200 baud, 1600/1800 Hz for 300 baud, constant ±amplitude / 4800 Hz alternating for 9600 baud, or constant ±3 / 2400 Hz alternating ±3 preamble for M17), for 1..15 s
(default 15, the firmware's limit; `digmo` does not re-key). Use it with RV1 to set the TX level.
If frames are being sent the tone is ignored: `tone ignored: frames are being sent`, exit 3.

### loopback

```
$ digmo loopback
$ digmo loopback --count 20
$ digmo loopback --mode pins --count 10
loopback 1200 internal: sent 10, ok 10, bad 0, lost 0, overruns 0
```

Sends `--count` (1..255, default 1) stored test frames through the whole transmit chain at the
currently configured modem mode without keying PTT and checks that the receiver decodes each one
intact. To test 300, 9600, or M17, run `digmo set modem=300`, `digmo set modem=9600`, or `digmo set modem=m17` first. `--mode internal` (default) routes the
audio inside the microcontroller; `--mode pins` uses the real pins and needs a wire from PA2 (TX audio) to PA0
(1200/300 ADC input) or PA1 (9600/M17 RX input) with the radio disconnected. On a built board the receiver input is also connected to
the radio, so in pins mode real traffic is counted as bad frames. Ctrl+C stops the test and prints
the partial result with `(stopped)`. The reply wait is computed from the configured speed and frame
count (a long frame at 300 baud takes about 11 s, plus up to 2.55 s each of TXDELAY and TXtail); `-t` overrides it. Exit 0 if every frame was received (`ok == sent`)
and `overruns` is 0, otherwise exit 7; `loopback rejected: modem busy` (frames are being sent or
another test runs) and `loopback rejected: bad arguments` also exit 7. In safe mode the modem does
not answer: `not available in safe mode (see digmo info)`, exit 3. A status the utility does not know gives `unknown loopback status N`, exit 6.

### monitor

```
$ digmo monitor -o rx.log
18:42:07.315 [rx] R3ABC-9>APDR16,WIDE1-1*,WIDE2-1 UI pid=F0 len=58
             !5545.12N/03737.45E>073/031/A=000512 test
```

One block per data frame received on port 0: local time, addresses (`*` marks a digipeater that has
repeated the frame), control field, PID, length and the info field (non-printable bytes as
`<0xNN>`). `--hex` adds a hex dump, `--all` also prints
SetHardware replies as hex. `-o FILE` appends the same lines to a text file (with a header line
and a flush after every frame). Frames with a bad FCS (pass-all on) cannot be told apart from
good ones. Ctrl+C prints `frames: N, undecodable K`.

### flash

```
$ digmo flash digmo_tnc.bin
flashing digmo_tnc.bin (81156 bytes) on COM7
modem: firmware 1.2.0, entering the bootloader
bootloader 1.0.0
erasing
writing 100 % (81156 / 81156)
verify ok (CRC 0x1A2B3C4D)
starting the new firmware

Hardware       DIGMO.TNC.V.1.0
Firmware       1.2.0
...
```

Writes a new application through the USB bootloader (the module's own USB-C, no ST-LINK, no
BOOT0). `FILE.bin` is the application image `build/<preset>/digmo_tnc.bin` (linked for
`0x08004000`, with the image descriptor); the combined image (bootloader + application, for the
first flashing with STM32CubeProgrammer) and builds without the bootloader are refused before any
port is opened, as are empty files, files over 110592 bytes and files whose descriptor or CRC does
not match (exit 5). Whenever the file's reset vector (offset 4) points into the bootloader's 16 KB,
whatever the first check failed on (usually `no image descriptor at offset 0x200`), a second line
says `... is linked for 0x08000000: a build without the bootloader or the combined image ...`.

Steps: if the module already sits in the bootloader it is used as is; otherwise `digmo` checks the
modem (`DIGMO.TNC`), sends `06 C7 01` (enter the bootloader; the reply may be lost in the reset) and
waits up to 10 s for the bootloader on the same port (on Windows the COM name stays the same:
same USB ids and serial number). Then erase, write in 1 KB blocks (the first 2 KB with the vector
table and the descriptor last, offset 1024 then 0: the block holding the descriptor at 0x200 is the very
last write, so an interrupted update never looks like a valid image), verify
(length and CRC-32 against the file's descriptor), start, wait up to 10 s for the modem and print
`info`. On a terminal the progress line is redrawn in place; when the output is redirected only the
start and the final line are printed. Settings (flash pages 62/63) are not touched.

Without `-p` there must be exactly one candidate port (VID `0483` / PID `5740`); with several,
`-p` is required (exit 2). Any refusal, missing reply or verify mismatch exits 8 with the reason;
`digmo` does not retry inside one run. Ctrl+C prints
`interrupted: the module waits in the bootloader; run digmo flash again` (exit 3).

Hints on failure: if the modem answered but no bootloader appeared after `C7` (exit 8), a second line
gives the modem's reported firmware version: firmware older than 1.2.0 has no bootloader, so write
`digmo_tnc_full.hex` once through the ROM DFU. If neither the bootloader nor the modem answers (exit 3,
`no reply from the modem or the bootloader`), check the USB cable and close any other program holding the COM port.
host bytes are ignored; remove the jumper and power-cycle) or the bootloader can be forced with the PC13
button held while plugging in USB.

Recovery: the bootloader waits for `digmo flash` with no time limit when

- the user button of the WeAct module (PC13) is held at power-up or reset;
- the application crashes in a loop: 5 starts in a row that do not run 5 s (3 lead to safe mode
  first). After a crash loop with no USB host for 30 s (stand-alone digipeater on J2) the
  application is tried again;
- an update was interrupted (USB unplugged, Ctrl+C, an error): there is no valid image.

In all three cases `digmo ports` shows `DIGMO.TNC bootloader <version>` and `digmo flash FILE.bin`
continues from there.

## Building

From the repository root, with Docker and the `ax25-fw-dev` image (`docker build -t ax25-fw-dev
tools/docker`; it includes mingw-w64):

```
sh software/utils/build.sh
```

It runs the unit tests (host gcc, sanitizers), builds the static Linux binary and cross-builds
the Windows binary with `cmake/mingw-w64-x86_64.cmake` (`-Wall -Wextra -Werror` everywhere), and
copies both into `bin/`. Rebuild and commit the binaries after any change to the utility or to the
shared firmware files (`firmware/app/kiss/kiss.c`, `kiss.h`, `kiss_hw.h`, `tnc_stat_ids.h`,
`firmware/app/ax25/crc16.*`, `ax25_call.*`) or to `KISS_HW_FW_VERSION`.

The Windows binary has only been cross-built; it has not been run on Windows. Nothing has been
tested against the real modem: the unit tests use a simulated one.

## macOS (build from source)

There is no macOS binary in the repository: build it on the Mac.

1. Install the Xcode Command Line Tools (`xcode-select --install`) and CMake
   (`brew install cmake`, or the installer from cmake.org).
2. From the repository: `sh software/utils/build-macos.sh`. It runs the unit tests, then builds a
   universal binary (arm64 + x86_64, macOS 11 or newer) and prints `lipo -info` and the version.
3. The result is `software/utils/build/macos/digmo`; copy it to a directory in your `PATH`, for
   example `sudo mkdir -p /usr/local/bin && sudo cp software/utils/build/macos/digmo /usr/local/bin/`
   (`/usr/local/bin` is in the default `PATH` but may not exist on a new Mac).

To build for one architecture or another minimum macOS version, pass
`-DCMAKE_OSX_ARCHITECTURES=arm64` or `-DCMAKE_OSX_DEPLOYMENT_TARGET=12.0` to CMake yourself.

The modem appears as `/dev/cu.usbmodem…` (and `/dev/tty.usbmodem…`); use the `cu.` name with
`-p`. `digmo ports` lists it. If you copy a `digmo` binary that came from a download (a browser or
a messenger) and macOS refuses to run it, remove the quarantine flag:
`xattr -d com.apple.quarantine digmo`. A binary you built yourself does not need this.

Status: the macOS code (IOKit discovery in `src/platform/posix/ports_macos.c`, the macOS branch of
`CMakeLists.txt` and `build-macos.sh`) was written without a Mac and has not been compiled or run
on macOS yet. The shared POSIX code it uses is built and tested on Linux.

## Manual check list (PC with the board; not run yet)

- `digmo ports` finds the modem on Windows and on Linux.
- `digmo info`; `digmo get`.
- Safe mode: with a deliberately broken start-up (3 failed starts) `digmo info` prints the
  `SAFE MODE` report; `digmo save` says `not available in safe mode`; after power-off `info` shows no report.
- `digmo set input-gain=2`, `digmo save`, power-cycle the modem, `digmo get` shows the value.
- `digmo stats --watch 1` redraws in Windows Terminal and in cmd.exe.
- `digmo level --stream` reacts to audio and stops cleanly on Ctrl+C.
- `digmo tone mark --time 5` keys and releases PTT (TX LED).
- `digmo loopback --count 10` (at 1200 and after `digmo set modem=300`) reports ok 10 without keying PTT; with PA2 wired to PA0,
  `--mode pins` does the same; Ctrl+C during `--count 50` stops it and prints `(stopped)`.
- Ctrl+C during a tone releases PTT.
- `digmo monitor -o rx.log` with live traffic: the file matches the screen.
- Unplugging USB during `digmo monitor` exits with code 2.
- Unplugging USB during `digmo get` prints `digmo: lost the port (I/O error)` and exits with code 2.
- Closing the console window during `digmo tone mark` and during `digmo level --stream` stops the
  tone (PTT released) and the stream.
- With Dire Wolf (or another program) holding the port, `digmo` says so (cannot open / in use)
  instead of failing silently.
- Linux: `digmo ports` with ModemManager running still finds the modem.
- macOS: `build-macos.sh` succeeds on Apple Silicon and on Intel; `lipo -info` shows
  `x86_64 arm64`; the universal binary runs on both.
- macOS: `digmo ports` finds the modem (`/dev/cu.usbmodem…`) and does not probe other USB serial
  devices (an Arduino or an ST-LINK plugged in at the same time).
- macOS: unplugging USB during `digmo monitor` exits with code 2; Ctrl+C during `digmo tone mark`
  releases PTT.
- `digmo ports` lists a module in the bootloader as `DIGMO.TNC bootloader <version>` (button held at
  power-up).
- `digmo flash` of the same and of a different build on Windows: progress, verify ok, `info` shows the
  new firmware; settings (`digmo get`) and the reset record survive.
- `digmo flash ... > log.txt`: only the start and the final progress line in the file.
- Unplugging USB during `digmo flash` (while writing): exit 8 (I/O error); after plugging in, `digmo ports`
  shows the bootloader and `digmo flash` again recovers the module.
- Ctrl+C during writing: the interrupted message, exit 3; `digmo flash` again recovers.
- `digmo flash` of the combined image or of a build linked for 0x08000000: exit 5, no port opened.
- A module in the bootloader by the button: `digmo flash` writes without sending `C7`.
- `digmo flash` from safe mode.
