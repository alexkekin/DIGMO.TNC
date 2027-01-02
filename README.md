# DIGMO.TNC — AX.25 / KISS modem (STM32G431)

**Website:** https://digmo.eu

[![Sponsor on GitHub](https://img.shields.io/badge/Sponsor-%E2%9D%A4-ea4aaa?logo=githubsponsors&logoColor=white)](https://github.com/sponsors/oleksiikekin)

DIGMO.TNC is a 1200 baud AFSK (Bell 202), 300 baud AFSK (HF packet), 9600 baud FSK (G3RUH), and M17 Packet (4FSK, 4800 sym/s, K=5 FEC, transparent AX.25 KISS ↔ M17 bridge) radio TNC built around the WeAct
STM32G431 CoreBoard Long; it runs one pre-configured mode at a time (configured via `digmo set modem=1200|300|9600|m17`) on KISS port 0.
On all three AX.25 modes (1200, 300, and 9600 baud) it also supports **FX.25** forward error correction (Reed-Solomon, all 11 standard correlation tags, interoperable with Dire Wolf): FX.25 RX runs always in parallel with plain AX.25 (deduplicated transparently over KISS), and FX.25 TX is configurable (`off | 16 | 32 | 64 | auto`, default `off`) with automatic fallback to plain AX.25 when a frame exceeds 239 stuffed bytes.
It connects to the PC as a USB virtual COM port speaking KISS, and to any handheld radio
non-destructively through the speaker output and microphone input, with software AGC
on the receive path.

Connecting the modem to a radio and adjusting it (cable, PTT style, receive sensitivity, transmit
level, timing): see the [setup guide](SETUP_GUIDE.md).

## Hardware

A two-layer carrier board (84 × 65 mm; through-hole parts except the optional castellated SMD Bluetooth module `U3`) that the
WeAct STM32G431 CoreBoard Long plugs into (both the QFN48 STM32G431CBU6 and the QFP48
STM32G431CBT6 module variants fit; the module's USB-C connector sits flush with the right PCB edge for enclosure access). KISS uses the module's own USB-C connector (or the optional onboard BM78 Bluetooth module); the carrier
has no USB of its own. If `U3` is left unpopulated, the firmware automatically detects its absence and the modem works over USB-C without any issues (making the carrier a 100% through-hole build).

| Function | Path |
|---|---|
| RX audio (1200/300) | radio speaker (J1 pin 1) → C1 1 µF → R1 47k (bridged by jumper JP1 for sensitive input) → R2 1k → PA5 (OPAMP2 inverting PGA, bias 1.65 V on PA7 from R12/R13) → PA6 → R11 3.3k + C4 10 nF low-pass ~4.8 kHz → PA0 (ADC1). BAT85 clamps D1/D2 to 3V3/GND. |
| RX audio (9600 / M17) | radio discriminator / 9600 data out (J1 pin 5) → C9 1 µF → R18 100k to 1.65 V bias → R19 3.3k + C10 1 nF C0G (~12.8 kHz LPF) → PA1 (OPAMP3 non-inverting follower/PGA with bias on PB2, internal output to ADC2_IN18). BAT85 clamps D3/D4 to 3V3/GND. |
| TX audio (1200/300) | DAC3 channel 1 (inside the MCU) → OPAMP1 follower → PA2 → R6 22k → RV1 1k trimmer (level) with C3 22 nF → C2 1 µF → radio MIC (J1 pin 3) |
| TX audio (9600 / M17) | tap from PA2 (OPAMP1 follower) → R20 1k + C11 10 nF C0G (~18 kHz LPF) → RV2 10k trimmer (level) → C12 10 µF → radio 9600 data in (J1 pin 6) |
| PTT, simplex | PB0 → R9 220 → Q1 2N7000 (gate pull-down R10 100k); drain to the radio's PTT (J1 pin 4, shared across 1200/300/9600/M17), source to GND |
| PTT, multiplex | PB1 → R4 220 → Q2 2N7000 (gate pull-down R5 100k); drain to MIC (J1 pin 3), source through R3 2.2k to GND: radios that take PTT as a DC load on the microphone line |
| Bluetooth (`U3`, optional) | Microchip `BM78SPPS5MC2-0006AA` (Flash dual-mode BT 4.2/5.0, FW 1.38, shielded, integral chip antenna) on USART3 (`PB10` TX → `HCI_RXD`, `PB11` RX ← `HCI_TXD`, `PB13` RTS, `PB14` CTS) with full mode/reset control (`PA9` `SW_BTN` + `R23` 22k, `PA10` `RST_N`, `PB12` `P2_0`, `PA15` `P2_4`, `PB3` `EAN` + `R21` 4.7k, `PB4` `STATUS`), powered by dedicated 4.0 V LDO `U1` (`MCP1702-4002E/TO`, `+5V → +4V0_BT`, `C13`/`C14` 1 µF X7R, `C15`–`C18` decoupling). Optional: if unpopulated, the modem auto-detects its absence and operates normally over USB-C. |

Which PTT output keys the radio is a setting (SetHardware `4F`, see
[Configuration](#configuration-extended-kiss)); the other one stays low. The PTT MOSFETs give no
galvanic isolation from the radio. There are no TVS diodes on the board.

**Radio connector J1** (JST XH 1×6, 2.50 mm): 1 SPK, 2 GND, 3 MIC, 4 PTT, 5 RX_9600, 6 TX_9600.

**Power connector J2** (JST XH 1×2, 2.50 mm): +5 V and GND to the module's 5V pads and `U1` (Bluetooth LDO), so the board can run without a
PC (a standalone digipeater or Bluetooth TNC). J2 and the USB-C of the module may be connected at the same time:
the module has a diode on VBUS.

**Status LEDs** (5 mm, single top row, left to right as marked on the silkscreen):

| LED | Ref | MCU pin | Meaning |
|---|---|---|---|
| TX | LED1 | PB9 | lit while the transmitter is keyed (follows PTT) |
| DCD | LED2 | PB7 | lit while a carrier / frame is being received |
| RX | LED3 | PB6 | 200 ms flash after a valid frame |
| ERROR | LED4 | PB5 | 500 ms flash after a corrupted frame |
| BT | LED5 | PB15 | blue LED (`+5V` via `R22` 470 Ω, open-drain sink on `PB15`): Bluetooth status |

Design files (KiCad 10) are in [`hardware/KiCAD`](hardware/KiCAD), together with the project
libraries `AX25_lib` (custom symbols + `BM78SPPS5xC2.step` 3D model) and `WeAct_lib` (module symbol, footprints, STEP models).
Without KiCad: [schematic (PDF)](hardware/KiCAD/docs/digmo_tnc_schematic.pdf),
[Gerbers for JLCPCB](hardware/KiCAD/gerbers/digmo_tnc_jlcpcb.zip),
JLCPCB PCBA ([BOM](hardware/KiCAD/gerbers/digmo_tnc_jlcpcb_bom.csv), [CPL](hardware/KiCAD/gerbers/digmo_tnc_jlcpcb_cpl.csv)),
[bill of materials](hardware/BOM.md) (generated CSV: [`digmo_tnc_bom.csv`](hardware/KiCAD/docs/digmo_tnc_bom.csv)).

![Carrier board, top](hardware/KiCAD/docs/digmo_tnc_pcb_top.png)

## Firmware

STM32G431 at 168 MHz (8 MHz crystal), FreeRTOS (CMSIS-RTOS2), STM32 HAL, CMake.
The peripheral setup is kept in the STM32CubeMX project
[`firmware/digmo_tnc.ioc`](firmware/digmo_tnc.ioc). Block diagrams of the firmware algorithm
(DMA/FreeRTOS architecture, 1 ms modem loop, 1200/300 baud RX DSP, CSMA/AFSK TX, and digipeater):
see [docs/algorithm.md](docs/algorithm.md).

Signal chain: TIM6 at 48 kHz triggers ADC1 (1200/300 RX via OPAMP2 on PA0, or internal loopback via OPAMP1) or ADC2 (9600/M17 RX via OPAMP3 on PA1, sharing DMA1_Channel1 via DMAMUX1) and DAC3 (channel 1, feeding OPAMP1 inside the chip),
both streaming through circular DMA in 1 ms blocks. The PGA gain (5 steps: OPAMP2 −1..−31 for 1200/300, OPAMP3 +1..+16 for 9600/M17) is set over KISS or picked automatically, see
[Configuration](#configuration-extended-kiss); a clipping counter shows when the input is too loud.

Implemented so far:

- Clock tree, GPIO, TIM6, ADC1/DAC3 with DMA, OPAMP2 PGA, OPAMP1 follower, USB CDC device and FreeRTOS
  initialised from the CubeMX project; OPAMP1, OPAMP2, ADC1, DAC3 and TIM6 are started by the firmware.
  The project file was edited without the CubeMX window and has not been opened in the GUI yet.
- Lean FreeRTOS: static allocation only (no heap, no software timers), two tasks: `modem`
  (high priority, woken by the ADC DMA interrupts; receive, CSMA and transmit) and `io` (KISS
  over USB CDC, LED timing).
- KISS over USB CDC: every frame decoded with a good FCS goes to the host on
  **port 0** (ports 1–15 are ignored); any KISS host on the virtual COM port works (e.g. Dire Wolf's
  `kissutil`, APRSdroid over USB serial). If no program has the port open, frames are dropped
  rather than queued, so a program that connects later sees live traffic, not a backlog. KISS
  parameters (TXDELAY, P, SlotTime, TXtail, FullDuplex) apply to port 0; a save command
  stores them in flash with the hardware settings and active modem speed (see [Configuration](#configuration-extended-kiss)).
- Transmit: KISS port 0 data frames from the host are sent in the configured modem mode (1200,
  300, 9600 baud, or M17 Packet). p-persistent CSMA (P, SlotTime) waits for a clear channel on the active mode;
  PTT, TXDELAY flags, the frame, further frames while the transmission stays
  under 18 s, TXtail flags; PTT stays on 10 ms after the audio ends (audio delay inside the
  radio). PTT is cut after 20 s whatever happens. While transmitting and for 100 ms after,
  received frames are not passed to the host and the channel counts as busy. A test tone for
  setting the TX level is described in [Setting the TX level](#setting-the-tx-level). USB input is
  flow-controlled, so a host that sends faster than the radio can transmit is slowed down
  instead of losing bytes (frames beyond the 4-frame transmit queue are still dropped).
- The independent watchdog (~0.5 s) is refreshed from the idle hook only when both tasks
  have checked in (`firmware/app/rtos/watchdog`, unit-tested on the PC).
- USB clock from HSI48 trimmed to USB SOF by CRS.
- Status LED logic (`firmware/app/ui/indicator`, hardware independent, unit-tested on the PC)
  and its board binding (`firmware/app/board/led`, `firmware/app/board/ptt`): the TX LED is
  switched together with PTT (whichever of the two outputs is selected), DCD follows the receiver, RX/ERROR flash at the end of a frame.
- AFSK 1200 and 300 baud receive chain and modulator (`firmware/app/modem`, `firmware/app/ax25`,
  see [Modem](#modem)). The receive chain runs on the board in the `modem` task, fed from the
  ADC DMA every millisecond (`firmware/app/board/audio_io`, `firmware/app/rtos/modem_task`);
  DCD and end-of-frame drive the LEDs. Clipping, input peak, CPU cycles per block (DWT), missed
  blocks and stack margins are kept in `modem_task_stats` (debugger) and reported over KISS
  (`C4 01`). Not yet tested on
  hardware.
- Two PTT styles (simplex on PB0, multiplex on PB1) chosen by a saved setting, and a standalone
  WIDE1-1 fill-in digipeater on the PB11 jumper ([Digipeater mode](#digipeater-mode)).

Firmware modules that do not touch the hardware (modem, AX.25, KISS, MAC, UI logic, watchdog check-in)
are built and unit-tested on the PC.

## Flashing and the USB bootloader

The module's flash holds a small USB CDC bootloader (`digmo_boot`) and the application, so the firmware
is updated over the same USB cable and virtual COM port as everything else: no ST-LINK, no DFU driver,
no administrator rights. Layout (flash pages are 2 KB):

| Address | Size | Content |
|---|---|---|
| 0x08000000 | 16 KB | bootloader `digmo_boot` |
| 0x08004000 | 108 KB (0x1B000) | application; a descriptor at +0x200 holds its length and CRC-32 |
| 0x0801F000 | 4 KB | settings (pages 62/63, never touched by the bootloader) |

The bootloader uses the same USB IDs and serial number as the application, with the product string
"DIGMO.TNC boot". RAM: a 16-byte handoff record at 0x20000000 (stay-in-bootloader flag, boot attempt
counter); the application's RAM starts at 0x20000010.

**First time** (a blank module, or one with firmware older than 1.2.0, which has no bootloader): write the combined image
once through the module's ROM DFU (hold BOOT0 while plugging in; STM32CubeProgrammer or `dfu-util`):
`firmware/build/Release/digmo_tnc_full.hex` (bootloader + application; a `.bin` of the same is next to it).

**From then on**, with `digmo` only:

```
digmo flash firmware/build/Release/digmo_tnc.bin     # application image, not the _full one
```

`digmo` asks the running modem to reboot into the bootloader (SetHardware `C7 01`), erases, writes (page 0
last, so an interrupted update never leaves a valid-looking image), verifies the CRC, starts the new
firmware and prints `digmo info`. The settings in flash and the reset record survive an update. With
several candidate COM ports `digmo flash` refuses to guess: pick one with `-p`. In digipeater mode the
modem does not take commands; reboot it without the jumper to update. `digmo ports` lists the bootloader
too.

The bootloader stays in the bootloader (LED PA8 double-blinks) when: the PC13 button is held at power-up;
the previous 5 boots in a row did not run for 5 seconds (a crash loop); or there is no valid application
image (blank, or an update that was interrupted). If a crash loop holds it with no USB host attached (for
example the module powered from J2 in digipeater mode) it retries the application after 30 seconds.
Recovery from any of these: `digmo flash FILE.bin` again; if even that fails, the one-time ROM DFU
procedure above always works.

Not yet tested on hardware.

## Configuration (extended KISS)

The modem speaks the Mobilinkd TNC3 hardware protocol over KISS SetHardware frames on port 0
(command byte `06`, subcommand first), so the Mobilinkd configuration programs can set it up:

- modem mode (`C1 82`: `01` = AFSK 1200, `02` = AFSK 300, `03` = FSK 9600 G3RUH, `04` = M17 Packet; `digmo set modem=1200|300|9600|m17`);
- M17 parameters (`C9`: CAN `0..15` and TX polarity inversion `0/1`; `digmo set m17-can=0..15 m17-tx-invert=off|on`);
- FX.25 forward error correction (`CB`: `00` = `off` default, `01` = `16`, `02` = `32`, `03` = `64`, `04` = `auto`; `digmo set fx25=off|16|32|64|auto`). FX.25 RX always runs alongside plain AX.25 on 1200/300/9600 baud with Reed-Solomon decoding offloaded to the lower-priority `io` task so even worst-case `RS(255,191)` correction causes zero 1 ms DSP overruns;
- input gain (PGA step 0..4) by hand or automatically (`2B`);
- input twist (−3..9 dB, 1200 baud);
- output gain (0.1 dB steps down to −25.5 dB) and output twist;
- input level and twist meters;
- test tones;
- pass-all (frames with a bad FCS to the host);
- the PTT style, `4F`: `06 4F 00` simplex (default), `06 4F 01` multiplex (any non-zero value); no
  reply, read back with `06 50`;
- a save command that stores these, the digipeater callsign and the KISS parameters of port 0
  in flash.

The modem's own `0xC4` commands report 98 statistics counters and gauges (frames per mode, FX.25 FEC, CSMA, CPU load,
clipping, USB drops, digipeater, crash diagnostics, per-stage DSP profile and more) and reset counters. The `0xC5` commands read and set the
digipeater callsign (`06 C5 01` get, `06 C5 02 <call>` set, `06 C5 03` jumper state).
The `0xC6` command (`06 C6 01 mm nn`) runs a loopback test: it sends the longest test frame (338 bytes) `nn` times
through the transmit chain without keying PTT and counts how many the receiver decodes, either
inside the microcontroller (`mm` = 0, no radio or wiring) or through PA2 wired to PA0 (`mm` = 1);
`digmo loopback` runs it. The `0xC8` command (`digmo meter [on|off]`, or holding the WeAct `KEY`
button on `PC13` for > 2 s during normal operation) toggles an RX level setup mode where `PA8`
blinks at 5 Hz (50 ms pulse), TX/PTT and digipeater repeating pause, and `DCD` (yellow) / `RX`
(green) / `ERROR` (red) show the live in-band receive level and ADC clipping (auto-exits after 5 min).

Every command, with request and reply bytes, formats, timing and examples (shell, PowerShell, a
Python script that reads the statistics), is in [CUSTOM_KISS.md](CUSTOM_KISS.md).

The step-by-step procedure for a real radio (receive level, twist, TX level, KISS timing, HF) is in
[SETUP_GUIDE.md](SETUP_GUIDE.md).

**Input gain.** Set the radio's volume to a normal listening level, open the squelch or wait
for traffic, and send `C0 06 2B C0`. The modem measures the input for about 2 s, picks the PGA
step and saves it. With a silent input (squelch closed) it keeps the current step.

### Setting the TX level

The modem sends a steady test tone in the currently configured modem mode (1200/2200 Hz for 1200
baud, 1600/1800 Hz for 300 baud, constant ±amplitude / 4800 Hz alternating baseband for 9600 baud, or constant ±3 symbols / 2400 Hz alternating ±3 preamble for M17): SetHardware `07` mark, `08` space, `09` alternating
mark/space every bit, `0A` stop. The tone keys PTT at once (no channel check) and stops by
itself after 15 s; PTT is cut after 20 s of continuous keying even if the command is repeated,
so for a longer test stop it (`0A`) and start again. It is ignored while frames are
being sent. The output gain (`01`) and twist (`1A`) apply to the tone as to frames.

Linux (1200 baud mark tone, then stop; bash, port in raw mode so `0A` is not sent as `0D 0A`):

```sh
stty -F /dev/ttyACM0 raw -echo
printf '\xC0\x06\x07\xC0' > /dev/ttyACM0
printf '\xC0\x06\x0A\xC0' > /dev/ttyACM0
```

Windows PowerShell (replace COM5 with the modem's port):

```powershell
$p = New-Object System.IO.Ports.SerialPort COM5,115200; $p.Open(); $p.Write([byte[]](0xC0,0x06,0x07,0xC0),0,4); $p.Close()
```

With the tone on, turn RV1 from minimum up until a receiver monitoring the frequency hears a
clean tone and the deviation is about 3 kHz (or until the sound stops getting louder on a
second radio, then back off a little); too much level overdrives the microphone input and
distorts the signal. The alternating tone is closest to real packet audio. Set RV1 with the
output gain at 255; the gain can then trim the level from the computer.

## Digipeater mode

With software digipeater mode enabled, the modem runs as a standalone APRS **WIDE1-1 fill-in
digipeater**: power it from J2 (+5 V) and leave it at a site; no PC is
needed. It is the only APRS function in the project (no tracker, GPS or sensors, no WIDEn-N for
n ≥ 2, no beacons or IGate).

Enable and configure it with `digmo`:

```
digmo set digi-call=N0CALL-1     # your callsign, 1..6 letters/digits, SSID 0..15
digmo set digi=on
digmo save
```

The digipeater runs only when `digi=on` and a callsign is saved; with `digi=on` and no callsign
the modem runs as a normal TNC and flashes the ERROR LED every 2 s (`digmo info` explains it).
To disable it again, run `digmo set digi=off` and `digmo save`.

Rules (port 0, at the configured modem speed):

- Only UI frames (control `03`, PID `F0`) with a good FCS are repeated.
- The first address of the digipeater path that is not yet used is examined. If it is the
  modem's own callsign (call and SSID), its used (`*`) bit is set. If it is `WIDE1-1`, it is
  replaced by the modem's callsign with the used bit set (`WIDE1-1` becomes `MYCALL*`, nothing is
  inserted). Any other frame is ignored, and later hops are never looked at.
- A frame whose source is the modem's own callsign is ignored.
- A frame seen in the last 30 s (same destination, source and contents, whatever the path) is
  not repeated again; 32 frames are remembered. A copy the modem sent is remembered too, so it is
  not repeated again when another digipeater relays it back.
- The repeated frame goes out like any other: channel check (CSMA) with the saved KISS
  parameters of port 0 (TXDELAY, P, SlotTime, TXtail, FullDuplex) and the saved PTT style.
- The repeated copy is not sent to USB or Bluetooth. Received frames still go to a KISS host if one is
  connected (USB may be plugged in together with J2). Host KISS data frames are dropped while
  digipeater mode is active, while `SetHardware` commands remain available so you can query
  status or turn digipeater mode off via `digmo`.

LEDs: DCD, RX and ERROR work as usual; TX lights while a repeated frame is sent. The counters
(`digi_repeated`, `digi_dupes`, `digi_drop_full`, `host_bytes_ignored`) are not readable from the
host in this mode (statistics are a debugger value there). Not yet tested on hardware.

## Safe mode and diagnostics

If the firmware keeps resetting during start-up (a fault, a stuck clock, a watchdog reset), it does not
loop forever. After 3 consecutive boots that did not run for 5 seconds, the next boot enters **safe mode**
and stays there until power is removed. Safe mode runs from the internal 16 MHz oscillator (no crystal, no
PLL), brings up only USB (on HSI48 with CRS) and the io task, and keeps the modem task suspended: no
audio, no transmit, no flash writes. SetHardware operations that need the modem task (save, tones, level,
auto-gain, twist, receiver reset) and KISS data frames from the host are refused and counted
(`safe_refused`). The point is that the COM port stays up so the reason for the resets can be read.

The module's on-board LED (PA8, active high, not connected on the carrier board) shows the state:

| LED | Meaning |
|---|---|
| 100 ms flash once per second | normal mode |
| steady on | safe mode |
| fast flashing (~2 Hz), or off for a second or two, then steady on | the mode is not decided yet: a reset loop that has not reached safe mode yet (a watchdog loop flashes about twice a second, a loop in an early error handler shows nothing) |

Reading the record: connect the module and run `digmo info`. In safe mode it prints a banner, the last
failed start (reset cause, fault kind, boot stages reached, watchdog mask, `pc`, `lr`, `cfsr`, fault
address) and the number of resets seen in safe mode. In normal mode it prints `Last crash:` if the last
boot ended in a fault. With firmware that has the load probe, a `modem load:` line follows: audio blocks the modem task processed, DWT cycles of the last and the slowest block against one block period (168000 cycles, 1 ms; above 100 % the modem task starves the io task and idle) and the uptime at the last io tick. The same values are statistics ids 58-77; ids 78-80 (`stage_bpf`, `stage_1200`, `stage_300`) are the live average cycles per block of the receiver stages, shown by `digmo stats` (see [CUSTOM_KISS.md](CUSTOM_KISS.md)).
The watchdog mask in the record is sampled in the idle hook: if a task hogs the CPU so that idle never runs, the mask may show every task checked in. The record is kept in RAM and is lost on power-off, so read `digmo info` before removing power. It is also discarded when a different firmware image is flashed (the build id is a hash of the flashed image, so it changes exactly when the image changes; reflashing an identical image keeps the record), so after a DFU reflash read `digmo info` before powering off and before flashing again if you still need the old record. The record lives at the top of RAM, in the CCM alias, and relies on the factory option bytes: CCMSRAM_RST = 1 (CCM SRAM is not erased on a system reset) and SRAM_PE = 1 (SRAM2 and CCM parity checks off); do not change them.

To map an address to a function, in the Docker image (clear bit 0 of `pc`/`lr` if it is set, it is the
Thumb bit):

```
arm-none-eabi-addr2line -e digmo_tnc.elf -f 0x0800abcc
```

Notes and limits:
- After recording a fault, `Error_Handler`, the stack-overflow hook and the fault handlers reset the
  board with `NVIC_SystemReset()`, so the reset cause then reads "software"; the fault kind is in the
  record. An IWDG reset with no recorded fault is reported as fault "watchdog".
- MemManage, BusFault and UsageFault are not enabled separately and arrive as HardFault; `cfsr` tells the
  real cause.
- The `Error_Handler` address can be the caller's caller when GCC turns a trailing call into a jump at -O2.
- A lockup (a fault while stacking on an exhausted stack) before the watchdog is started hangs without a reset.
- The boot stage "scheduler" is marked just before the scheduler is created and started ("about to start").
- A fault that repeats in safe mode resets quickly in a loop, so the LED is then only briefly on.

Not yet tested on hardware.

## Configuration utility (`digmo`)

`digmo` is a console program for Windows, Linux and macOS that sets up and debugs the modem over its USB
port: it reads and changes the settings and saves them to flash, shows the statistics counters,
runs the input level meter, automatic gain, twist measurement and test tones, and prints (and
logs to a text file) the AX.25 frames the modem receives. Ready-made binaries are in
[software/utils/bin](software/utils/bin) (`linux/digmo`, `windows/digmo.exe`); on macOS build it
from source with `sh software/utils/build-macos.sh` (universal binary, macOS 11+); the full command
reference is in [software/utils/README.md](software/utils/README.md). Only one program can own the
modem's port at a time, so close `digmo` before starting a TNC application.

```
digmo ports                      # find the modem
digmo get                        # all settings
digmo set input-gain=2           # change in RAM; then: digmo save
digmo set ptt=multiplex          # PTT style (simplex or multiplex); also: digmo set digi-call=N0CALL-1
digmo flash digmo_tnc.bin         # update the firmware over USB, see Flashing
digmo stats --watch 1            # live counters
digmo monitor -o rx.log          # decoded frames on screen and in a file
digmo tone mark --time 5         # test tone for the TX level
```

## Modem

Receive chain (`modem_rx`: samples in, frames with their speed and DCD changes out). Tested
at 48 kHz (the board) and 44.1 kHz (test recordings). The 1200 baud path accepts sample
rates from 4.8 to 57.6 kHz, the 300 baud path runs from about 18.5 to 48 kHz:

1. `bpf_fir` (1200 baud only): linear-phase band-pass FIR, 800–2600 Hz, 5 bits long (201
   taps at 48 kHz, 183 at 44.1 kHz; coefficients computed at start-up from the sample rate,
   int16 history, 1.7 KB of RAM). It removes the low end of de-emphasized speaker audio and
   out-of-band noise before the correlators; bypassed below about 5.8 kHz.
2. `afsk_demod` (1200 baud): first-order high-pass at 30 Hz (a DC blocker; without the
   band-pass in front `afsk_demod` defaults to 900 Hz); I/Q correlators against 1200 and 2200 Hz over a
   one-bit window (256-entry sine table, phase accumulators); tone amplitudes; separate
   peak/valley AGC for each tone, so twist from de-emphasis or pre-emphasis cancels out;
   three mark/space decisions (slicers) with the space tone weighted 0, -2 and +2 dB, each
   with its own Dire Wolf style digital PLL for bit timing, NRZI decoding and HDLC (a frame
   decoded by more than one slicer is reported once);
   DCD (on while any slicer has it) from how well tone transitions line up with the
   recovered bit clock.
3. `hdlc`: flag detection, zero-bit removal, abort, frames of 17–340 bytes including the FCS.
4. `crc16`: CRC-16/X-25 frame check. Frames with a bad FCS are passed up only while DCD is
   on (for the ERROR LED); noise fragments are only counted.

Transmit chain (`modem_tx`, one call per 1 ms block): `csma` (channel access) ->
`hdlc_tx_encode` (flags, bit stuffing, FCS) -> `afsk_mod` (NCO, continuous phase, NRZI, kept
continuous across flags, frames and tail) -> `dac_conv` (12-bit DAC samples). None of these
modules uses HAL, FreeRTOS or `malloc`; they are unit-tested on the PC (`firmware/tests`,
including noise, twist and clock-offset round trips, and transmit-to-receive loopback at both
speeds).

### 300 baud mode

HF packet at 300 baud uses tones 1600/1800 Hz (200 Hz shift, NRZI, the same HDLC, AX.25 and
FCS as 1200). On SSB the receiver can be off by up to ±50 Hz, and both tones move together.
`modem_rx` runs one active speed at a time depending on the configured speed
(`digmo set modem=1200|300|9600`), sharing memory via a `union` and a single 3-channel HDLC array:

- `decim4`: 48 → 12 kHz decimator (33-tap FIR, 3.25 multiply-adds per input sample).
- Three `afsk_demod` instances with the 300 baud configuration (`afsk_demod_cfg_300`:
  1.5-bit correlator window, which makes the 200 Hz tone pair orthogonal; 30 Hz DC blocker;
  mark/space decision on the tone amplitudes above their tracked floors, without the per-tone
  span normalisation of the 1200 path, which costs 1–2 dB in heavy noise),
  reference tones shifted by −35, 0 and +35 Hz, each with its own HDLC decoder.
- Duplicate suppression: a good frame equal (length and FCS) to one reported within its own
  air time is dropped, so the copies from neighbouring shifted demodulators are reported once.
  Bad-FCS frames are reported only with DCD and not when a neighbour closed a good frame
  within the same bit.

Because only one mode is active at a time, the receive chain fits in ~5.2 KB of RAM (24,120 /
32,752 B = 73.64 % total firmware RAM in Release `2.2.0`) and only executes the selected mode's
DSP on each 1 ms block. All KISS traffic uses **port 0** regardless of the active mode; ports 1–15
are ignored. `wav_decode -b 1200|300|9600|m17` selects the mode when benchmarking offline WAV recordings.

### 9600 baud mode (G3RUH FSK)

9600 baud baseband FSK (G3RUH, K9NG/G3RUH 17-bit LFSR scrambler `1 + x^12 + x^17`, NRZI, HDLC/AX.25) runs at the same 48 kHz sample rate (5 samples/bit, 48-sample 1 ms DMA blocks) and requires a radio with direct discriminator RX and flat modulator TX (6-pin Mini-DIN data port wired to J1 pins 5/6):

- **Modulator (`fsk9600_mod`):** NRZI encoder, 17-bit LFSR scrambler (bypassed for the unscrambled 4800 Hz alternating calibration tone `digmo tone both`), and a 5-symbol Gaussian `BT = 0.5` pulse-shaping lookup table (32 × 5 `int16_t` entries = 320 B FLASH) scaled by `output-gain`.
- **Demodulator (`fsk9600_demod`):** 15-tap symmetric low-pass FIR (`f_c = 6000` Hz, 7 MACs/sample), adaptive peak/valley envelope and DC tracker, sub-sample zero-crossing DPLL with linear eye interpolation, three offset slicers (`0`, `−0.18`, `+0.18` of half-amplitude), self-synchronising 17-bit descrambler, polarity-invariant NRZI, and DCD from timing jitter and `0x7E` flag lock.
- **Hardware path:** `modem=9600` switches RX DMA via `DMAMUX1` to `ADC2_IN18` fed internally by `OPAMP3` (PA1 input, PB2 = 1.65 V bias, gains +1/+2/+4/+8/+16 via `input-gain=0..4`), keeping `PB1` free for `PTT_MULTIPLEX`. Internal loopback (`digmo loopback --mode internal`) works without a radio attached.
- **Interoperability vs Dire Wolf 1.7 (48 kHz WAV):** `gen_packets -B 9600` clean `4/4` vs `4/4`; rising-noise ramp `-n 100` `62` vs `66` (`93.9 %` of `atest -B 9600`), quiet ramp `-n 100 -a 25` `59` vs `62` (`95.2 %`); DIGMO.TNC `fsk9600_mod` TX decoded by Dire Wolf `atest -B 9600` (`1/1`, symmetric eye `+65/-64`).

### M17 Packet mode (4FSK, AX.25 KISS ↔ M17 bridge)

M17 Packet Mode (M17 Protocol Specification v2.0: 4FSK baseband at 4800 symbols/s, Root-Raised-Cosine `α = 0.5`, rate-1/2 K=5 convolutional FEC with `P1`/`P3` puncturing, QPP interleaver, decorrelator, CRC-16 `0x5935`) runs at the same 48 kHz sample rate (exact 10.0 samples/symbol) and uses the `RX_9600`/`TX_9600` direct baseband hardware path:

- **Transparent AX.25 ↔ M17 bridge (`m17_bridge`):**
  - **TX:** wraps any AX.25 frame from KISS port 0 (15..338 B) as M17 Packet Protocol ID `0x01` (AX.25), deriving the M17 LSF `SRC` and `DST` Base-40 callsigns from the AX.25 header (APRS destinations `AP*`/`CQ`/`BEACON` map to `@ALL`).
  - **RX:** extracts M17 `0x01` (AX.25) frames verbatim to KISS port 0, and also translates native M17 `0x02` (APRS) and `0x05` (SMS) packets into valid AX.25 UI frames (`SRC>DST:payload`) so standard KISS software and `digmo monitor` display them.
- **Modulator (`m17_mod`):** polyphase Q14 81-tap RRC pulse shaper, configurable CAN (`0..15`) and TX polarity inversion (`m17-tx-invert=off|on`, persisted via `0xC9`), `PREAMBLE` (scaled by `txdelay`, min 40 ms) → `LSF` → `PKT` chunks (25 B/frame) → `EOT`. Test tones: `mark`/`space` emit constant `+3`/`−3`, `both` emits a 2400 Hz `±3` alternating calibration signal for setting 2.4 kHz peak FM deviation via RV2.
- **Demodulator (`m17_demod`):** symmetric 81-tap Q15 RRC matched filter, closed-form least-squares syncword estimator (`SYNC_LSF`/`SYNC_PKT`) with automatic polarity, gain, and DC offset recovery, incremental soft-decision K=5 Viterbi decoder (32 trellis steps per 1 ms block to avoid CPU spikes), CAN filter, and multi-frame reassembler (up to 825 B raw M17 packet).
- **Measured on STM32G431 (`v2.3.0` Release):** RAM `27 KB / 32,752 B` (84.42 %), FLASH `90,348 B / 108 KB` (81.69 %), live internal loopback `3/3 ok, 0 overruns`.
- **Interoperability vs official `M17-Project/libm17` (48 kHz RRC baseband WAV):** bidirectional verification — official `libm17` TX (`0x01` AX.25, `0x02` native APRS, `0x05` native SMS, 200-byte 10-chunk packet, inverted polarity) decoded `5/5` by `wav_decode -b m17`; DIGMO.TNC `m17_mod` TX decoded `1/1` (`r² = 1.000`) by official `libm17`; 180-packet AWGN sweep (`σ = 0..12000`, 20 pkts/level) `116/180` vs `118/180` (`98.3 %` of floating-point `libm17`, `20/20` through `σ = 6000`).

### Benchmark against Dire Wolf

Recordings: [WA8LMF TNC Test CD](http://wa8lmf.net/TNCtest/) v2.0 (`TNC_Test_2.iso`).
Track 1 is 25 minutes of busy APRS traffic on 144.39 MHz taken from the discriminator (flat);
track 2 is the same recording with speaker-style de-emphasis (on the disc it is named
`02_100-Mic-E-Bursts-DE-emphasized.flac`, but it has the same length and traffic as track 1).
Track 3 is 100 Mic-E bursts (flat), track 4 a 25-minute mobile drive test.
Counts are frames with a correct FCS. The reference is Dire Wolf's `atest -P A` (one
demodulator, one slicer); `atest -P A+` adds several slicers, like ours (three since
2026-12-02).

| Track | Ours | Before the band-pass | `atest -P A` | `atest` (default) | `atest -P A+` | Ours / `-P A` |
|---|---|---|---|---|---|---|
| 1 (flat) | 999 | 973 | 1005 | 1005 | 1014 | 99.4 % |
| 2 (de-emphasized) | 949 | 937 | 982 | 982 | 1000 | 96.6 % |
| 3 (Mic-E bursts, held out) | 100 | 100 | 100 | 100 | 100 | 100.0 % |
| 4 (drive test, held out) | 99 | 95 | 101 | 101 | 107 | 98.0 % |

Measured 2026-12-03, Dire Wolf 1.7 (Ubuntu 24.04 package `1.7+dfsg-2build2`; its default
1200 baud profile is `A`, so those two columns match). The band-pass parameters (length,
band, high-pass corner) were tuned on tracks 1 and 2 only (`tools/bench/tune_bpf.sh`), frozen,
and only then checked on tracks 3 and 4. On synthetic white noise (`noise1200`: 200 frames,
amplitude 16000) the band-pass raises decoded frames at sigma 12000 / 14000 / 16000 from
145 / 33 / 3 to 198 / 174 / 96, with no false DCD in 500 s of noise.

History: with one slicer 955 / 920 (95.0 % / 93.7 %), with three slicers 973 / 937.

With the usual DC blocker (about 30 Hz) track 2 gave only 650 (66 %): the one-bit
correlators let the strong low end of de-emphasized audio leak into the 1200 Hz channel.
Moving the high-pass corner to 900 Hz fixed that at almost no cost on track 1 (957 → 955).
On synthetic white noise (amplitude 16000, 186 frames) it has a real cost, 30 Hz vs 900 Hz:

- decoded frames at noise sigma 10000: 180 → 154 (−14 %); at sigma 12000: 111 → 65 (−41 %);
  sigma 6000 and 8000: 186 → 186 and 186 → 185;
- flags until DCD turns on (40 seeds): sigma 3000 mean 6.0 → 8.0, max 6 → 33; sigma 7000
  mean 10.3 → 15.1, and 7 of 40 seeds do not lock within a 40-flag preamble;
- false DCD-on in 500 s of noise (sigma 1000/3000/7000): still 0.

The 900 Hz corner was kept at first: de-emphasized speaker audio matters more for this TNC
than heavy synthetic white noise. Since 2026-12-03 the band-pass FIR (step 1 above) does that
job better: it removes the low end of de-emphasized audio and out-of-band noise alike, so the
high-pass went back to a 30 Hz DC blocker. The sweeps and these numbers are in
`firmware/app/modem/afsk_demod.c`. Dire Wolf also uses a band-pass FIR in front of the
correlators, plus a 2.8-bit root-raised-cosine filter instead of the one-bit window (not used
here).

Rerun (Docker, from the repository root in Git Bash; needs the ISO in
`firmware/tests/data/iso/`, which is git-ignored):

```sh
sh tools/bench/bench.sh
```

The script extracts and converts tracks 1–4 to 16-bit PCM WAV in a container on the
first run (`TRACKS="1 2" sh tools/bench/bench.sh` for a subset), builds and runs `wav_decode` in the `ax25-fw-dev` image, installs Dire Wolf from the
Ubuntu 24.04 archive in a temporary `ubuntu:24.04` container, and prints the table.
`wav_decode [-v] [-c channel] file.wav` (built with the PC tests) can also print the decoded
frames in TNC2 format.

Rerun after adding the 300 baud path: unchanged, 955 / 920, and no frame decoded at 300 baud
on either track (`decoded 1200: 955 300: 0`, `decoded 1200: 920 300: 0`). Three slicers
(2026-12-02): 955 / 920 -> 973 / 937, the 300 baud benchmark unchanged. Input band-pass
(2026-12-03): 973 / 937 -> 999 / 949, held-out tracks 3 / 4: 100 / 95 -> 100 / 99, the 300 baud
benchmark unchanged. Tuning: `sh tools/bench/tune_bpf.sh` (tracks 1 and 2 only; white noise and
DCD with `noise1200`).

### 300 baud benchmark

There are no public reference recordings of 300 baud HF packet with a known tuning error, and
Dire Wolf's `gen_packets` cannot shift the tones, so the main set is generated by our
`gen300` (our modulator, 100 AX.25 UI frames of 20–120 bytes per file, 16-bit 48 kHz, mark
amplitude 16000, white Gaussian noise of standard deviation sigma at 48 kHz, saturating at
int16) at offsets −50, −25, 0, +25, +50 Hz and three noise levels. Both decoders read the same
files. The noise levels were chosen so that at offset 0 both decode only part of the frames:
Dire Wolf decodes about 97 % at sigma 26000 and 1 % at 36000, so 28000 / 30000 / 32000 sit in
its partial range. Two more files come from Dire Wolf's own modulator
(`gen_packets -B 300 -n 100`: its built-in frames with noise rising from frame to frame; that
is its only noise option, and the noise scales with the amplitude, so the two files differ in
sample rate instead). The reference is `atest -B 300` in its default mode, which for 1.7 is a
single profile A demodulator at fs/3 (16 kHz) with no frequency-shifted copies. The ±25 / ±50 Hz
comparisons below are therefore against that default, not against Dire Wolf's best HF setup:
the Dire Wolf application can run several demodulators on shifted frequencies (for example
`MODEM 300 1600:1800` with a number of decoders and a spacing in `direwolf.conf`), which
`atest -B 300` does not exercise here.

| File set | Ours | `atest -B 300` | Ours / atest |
|---|---|---|---|
| offset 0, sigma 28000 / 30000 / 32000 | 87 / 66 / 34 | 85 / 75 / 38 | 102.4 / 88.0 / 89.5 % |
| offset 0, all three levels | 187 | 198 | **94.4 %** |
| offset ±25 Hz (6 files) | 278 | 114 | 244 % |
| offset ±50 Hz (6 files) | 185 | 0 | – |
| all 15 `gen300` files | 650 | 312 | 208 % |
| `gen_packets` 48 kHz / 44.1 kHz | 68 / 68 | 73 / 70 | 93.2 / 97.1 % (95.1 %) |
| all 17 files | 786 | 455 | 173 % |

Measured 2026-12-01, Dire Wolf 1.7 (Ubuntu 24.04 package `1.7+dfsg-2build2`); no frame was
decoded at 1200 baud in any of these files. The target is at least 90 % of `atest -B 300` on
the whole set and on each offset group. Off-centre we are far ahead (Dire Wolf's single
demodulator loses most frames at ±25 Hz and all at ±50 Hz, our three shifted demodulators
cover that), and at offset 0 we reach 94 %, so the criterion is met. How we got there: the
one-bit correlator window of the first version decoded 1 of 100 frames at offset 0, sigma
28000, where Dire Wolf decodes 90 (an earlier probe file with its own seed, generated while
choosing the noise levels; on the final file above Dire Wolf decodes 85); the 1.5-bit window
brought it to 89, but on the three
offset-0 files we still had only 161 of 198 (81 %) and 133 of 143 on the `gen_packets` files.
The rest was the per-tone AGC normalisation used at 1200 baud: in heavy noise its peak
trackers hold noise peaks for about a second, randomly for one tone or the other, and the
per-tone division shifts the decision threshold. The 300 baud demodulators therefore decide on
the valley-subtracted amplitudes without that division. The price is the tolerance of a single
demodulator far off tune (clean signal at −50 / +50 Hz: BER 3.3e-2 / 3.2e-3 instead of 0),
which the receiver does not need: with three demodulators 35 Hz apart none sees more than
±17.5 Hz (BER 0), and the ±50 Hz end-to-end tests still decode every frame once. Details are in
`firmware/app/modem/afsk_demod.c` above `afsk_demod_cfg_300`.

The window and the decision rule were chosen on these same files, so the set was rerun once on
held-out seeds (`SEED_BASE=200`: same noise levels and offsets, new noise and frame lengths;
nothing was tuned on it; the `gen_packets` files do not depend on the seed):

| Held-out seeds (`SEED_BASE=200`) | Ours | `atest -B 300` | Ours / atest |
|---|---|---|---|
| offset 0, sigma 28000 / 30000 / 32000 | 89 / 58 / 45 | 86 / 62 / 49 | 103.5 / 93.5 / 91.8 % |
| offset 0, all three levels | 192 | 197 | **97.5 %** |
| offset ±25 Hz (6 files) | 287 | 123 | 233 % |
| offset ±50 Hz (6 files) | 185 | 0 | – |
| all 15 `gen300` files | 664 | 320 | 208 % |

Offset 0 stays above 90 % on held-out seeds (97.5 %, every file above 90 %), and no frame was
decoded at 1200 baud.

Rerun (Docker, from the repository root in Git Bash; writes about 500 MB of WAV files to the
git-ignored `firmware/tests/data/bench300/`):

```sh
sh tools/bench/bench300.sh
SEED_BASE=200 sh tools/bench/bench300.sh   # held-out seeds (default SEED_BASE 100)
```

The script builds `gen300` and `wav_decode` in the `ax25-fw-dev` image, installs Dire Wolf in a
temporary `ubuntu:24.04` container for `gen_packets` and `atest -B 300`, and prints the table
per file and per offset group with the date, the commands and the Dire Wolf version.

## Development environment

Everything runs in a Docker image, so the host needs only Docker Desktop
(Windows 11 with WSLg was used) and, optionally, VS Code.

- **Firmware image** [`tools/docker`](tools/docker): STM32CubeCLT (arm-none-eabi-gcc, CMake, Ninja),
  STM32CubeMX and host GCC for unit tests. The ST installers are not redistributable: download the
  Linux versions from st.com into `tools/docker/vendor/` (see the README there), then
  `docker build -t ax25-fw-dev tools/docker`.
- **VS Code:** open the repository in the Dev Container (`.devcontainer/`).
- **CubeMX GUI:** `powershell -File tools\docker\cubemx.ps1 /workspace/firmware/digmo_tnc.ioc`
  (the window is shown through WSLg).
- **KiCad checks:** the official `kicad/kicad:10.0` image runs `kicad-cli` ERC/DRC.
- **PCB release outputs:** `tools/kicad/jlcpcb.sh` runs ERC/DRC, exports Gerbers and Excellon drill
  files in the format JLCPCB expects and packs them into
  `hardware/KiCAD/gerbers/digmo_tnc_jlcpcb.zip` together with JLCPCB PCBA files
  (`digmo_tnc_jlcpcb_bom.csv` and `digmo_tnc_jlcpcb_cpl.csv`), and writes the schematic PDF, the BOM CSV and top/bottom
  board renders to `hardware/KiCAD/docs/`. Both folders are committed.

Build and test inside the container, from `firmware/`:

```sh
cmake --preset Release && cmake --build --preset Release      # -> build/Release/digmo_tnc, digmo_boot, digmo_tnc_full (.bin/.hex)
cmake -S tests -B build/tests && cmake --build build/tests && ctest --test-dir build/tests
```

The build writes `build/<preset>/digmo_tnc_full.{hex,bin}` (bootloader + application, starts at
0x08000000), `digmo_tnc.{hex,bin}` (application only, starts at 0x08004000) and
`digmo_boot.{hex,bin}`. Flashing (details in "Flashing and the USB bootloader" above):

- **Once**, through the module's ROM DFU (hold BOOT0 while plugging in) or another programmer:
  `digmo_tnc_full.hex` with STM32CubeProgrammer, or `digmo_tnc_full.bin` at address 0x08000000, e.g.
  `dfu-util -a 0 -s 0x08000000:leave -D digmo_tnc_full.bin`.
- **Never** write the application-only `digmo_tnc.hex` / `digmo_tnc.bin` with a programmer: it starts
  at 0x08004000 and does not contain the bootloader.
- **After that**, over the normal USB port: `digmo flash build/Release/digmo_tnc.bin`.

## Repository layout

```
hardware/KiCAD/     schematic, PCB, project libraries (AX25_lib, WeAct_lib)
  gerbers/          fabrication files and JLCPCB zip (generated)
  docs/             schematic PDF, board renders (generated)
firmware/           STM32CubeMX project (CMake), app/ sources, bootloader/ (USB CDC bootloader), tests/ (PC unit tests)
software/utils/     digmo console utility (C, shared KISS code), build.sh, bin/ (committed binaries)
tools/docker/       firmware build image (with mingw-w64), CubeMX launchers
tools/bench/        modem benchmarks against Dire Wolf (bench.sh: 1200, bench300.sh: 300 baud)
docs/               firmware algorithm flowcharts (algorithm.md, images/*.svg) and design specs
.devcontainer/      VS Code Dev Container configuration
CUSTOM_KISS.md      KISS protocol reference (standard, Mobilinkd TNC3 SetHardware, statistics)
SETUP_GUIDE.md      setting the modem up with a radio
LICENSE             MIT License
```

## License

This project is licensed under the MIT License; see [LICENSE](LICENSE).

Parts of the hardware reference files / board pinout configurations are derived from
[WeActStudio.STM32G431CoreBoard](https://github.com/WeActStudio/WeActStudio.STM32G431CoreBoard)
by WeAct Studio. The WeAct Studio STEP models in `hardware/KiCAD/WeAct_lib/WeAct.3dshapes/`
are not covered by the MIT License and remain under WeAct Studio's original terms; check with
WeAct Studio before redistributing them.
