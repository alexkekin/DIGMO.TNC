# KISS protocol reference

This document lists every KISS command the DIGMO.TNC modem understands: standard KISS, the Mobilinkd TNC3
hardware commands (`SetHardware`) and the modem's own digipeater-callsign, statistics, loopback-test, bootloader and RX level meter commands. It is written for
anyone who talks to the modem from their own software. Firmware version `2.2.0`, hardware version
`DIGMO.TNC.V.1.0`.

The modem appears as a USB CDC serial port (`/dev/ttyACM*` on Linux, `COMx` on Windows). The baud
rate setting is ignored; any value works.

## Contents

- [Framing](#framing)
- [Ports](#ports)
- [Standard KISS commands](#standard-kiss-commands)
- [SetHardware: overview](#sethardware-overview)
- [SetHardware: command reference](#sethardware-command-reference)
- [Digipeater callsign (0xC5)](#digipeater-callsign-0xc5)
- [Statistics (0xC4)](#statistics-0xc4)
- [Loopback test (0xC6)](#loopback-test-0xc6)
- [Enter bootloader (0xC7)](#enter-bootloader-0xc7)
- [RX level setup mode (0xC8)](#rx-level-setup-mode-0xc8)
- [M17 parameters (0xC9)](#m17-parameters-0xc9)
- [Requests that get no reply](#requests-that-get-no-reply)
- [Examples](#examples)

## Framing

A KISS frame is `C0 <command byte> <data...> C0`. Inside a frame, two bytes are escaped:

| Byte in the data | Sent as |
|---|---|
| `C0` (FEND) | `DB DC` |
| `DB` (FESC) | `DB DD` |

`DB` followed by anything other than `DC` or `DD` makes the modem drop the frame. Several `C0` in a
row are allowed: empty frames are skipped. Replies from the modem use the same framing.

The command byte is `(port << 4) | command`. The high nibble is the port and the low nibble is
the command.

Limits:

- A data frame carries at most 338 bytes (an AX.25 frame without its FCS). A longer frame is
  dropped.
- A frame from the modem is at most 679 bytes after escaping.
- 16-bit values in SetHardware replies are big-endian.

## Ports

| Port | Speed | Tones | Notes |
|---|---|---|---|
| 0 | Configured mode: AFSK 1200 (Bell 202, VHF), AFSK 300 (HF), FSK 9600 (G3RUH), or M17 Packet (4FSK, 4800 sym/s) | 1200 / 2200 Hz (1200), 1600 / 1800 Hz (300), baseband Gaussian $BT=0.5$ (9600), baseband RRC 4FSK $\alpha=0.5$ (M17) | 300 baud RX tolerates ±50 Hz tuning error; 9600 and M17 use J1 pins 5/6 |

The modem runs one configured mode at a time on **KISS port 0** (default: AFSK 1200). Select the
mode with Mobilinkd extended SetHardware `06 C1 82 tt` (`01` = 1200 baud, `02` = 300 baud, `03` = 9600 baud, `04` = M17 Packet;
`digmo set modem=1200|300|9600|m17`). Frames addressed to ports 1–15 are ignored (`host_ignored`).

## Standard KISS commands

| Command | Byte (port 0) | Data | Meaning | Default |
|---|---|---|---|---|
| Data | `00` | AX.25 frame without FCS, up to 338 bytes | received frame (modem → host) or frame to send (host → modem) | |
| TXDELAY | `01` | 1 byte, 10 ms units | flags sent after PTT goes on, before the frame | 50 (500 ms) |
| P (persistence) | `02` | 1 byte | transmit chance per slot = (P + 1) / 256 | 63 |
| SlotTime | `03` | 1 byte, 10 ms units | CSMA slot | 10 (100 ms) |
| TXtail | `04` | 1 byte, 10 ms units | flags after the last frame | 0 |
| FullDuplex | `05` | 1 byte, 0 or not 0 | not 0: transmit without waiting for a clear channel | 0 |
| SetHardware | `06` | subcommand + arguments | see below | |
| Return | `FF` | — | ignored (there is no KISS mode to leave) | |

Notes:

- Only port 0 is active; frames for ports 1–15 are ignored.
- A parameter frame without a value byte is ignored.
- The parameters change RAM only. The save command (`06 00` or `06 2A`) writes them to flash, and
  they are loaded at power-up.
- Only frames with a good FCS reach the host, unless pass-all is on (`06 51 01`).

Example: set TXDELAY to 300 ms on port 0.

```
C0 01 1E C0
```

## SetHardware: overview

A request is a frame with command byte `06` (port 0). The first data byte is the
subcommand, followed by its arguments. A reply is a frame with the same command byte (`06`). Its first
data byte names the value being reported; this is usually the matching GET subcommand, not the
request's own.

```
host  -> C0 06 02 00 03 C0        set input gain to step 3
modem -> C0 06 0D 00 03 C0        input gain is now 3
```

The subcommand numbers and reply formats are those of the Mobilinkd TNC3, so the Mobilinkd
configuration programs work with the modem. Where the modem has no such hardware, it either
gives a fixed answer or does not reply ([list](#requests-that-get-no-reply)).

The settings are:

- modem type (AFSK 1200, AFSK 300, FSK 9600 G3RUH, or M17 Packet);
- M17 parameters (`m17-can` 0..15, `m17-tx-invert` 0/1);
- input gain, input twist;
- output gain, output twist;
- pass-all;
- the PTT style (simplex or multiplex);
- the digipeater callsign;
- the KISS parameters (port 0).

Set commands change RAM only. Save writes all of them to flash, and they are loaded at power-up.

## SetHardware: command reference

All commands use port 0 (`06`). Byte strings are shown without the surrounding `C0`.

### Gains and twists

| Sub | Name | Request | Reply | Range and meaning |
|---|---|---|---|---|
| `01` | SET_OUTPUT_GAIN | `06 01 hh ll` | `06 0C 00 gg` | 0..255 (larger values are clamped). Tone amplitude × 10^(−(255 − g) × 0.1 / 20): 0.1 dB steps from full level (255) down to −25.5 dB (0). |
| `0C` | GET_OUTPUT_GAIN | `06 0C` | `06 0C 00 gg` | |
| `02` | SET_INPUT_GAIN | `06 02 hh ll` | `06 0D 00 gg` | PGA step 0..4 (larger values are clamped) = OPAMP2 gain −1, −3, −7, −15, −31 (1200/300) and OPAMP3 gain +1, +2, +4, +8, +16 (9600/M17). Takes effect within 1 ms. |
| `0D` | GET_INPUT_GAIN | `06 0D` | `06 0D 00 gg` | |
| `1A` | SET_OUTPUT_TWIST | `06 1A tt` | `06 1B tt` | 0..100 (clamped). Mark scale min(1, (100 − t) / 50), space scale min(1, t / 50). 50 = equal tones, 75 = mark at half level, 25 = space at half level. |
| `1B` | GET_OUTPUT_TWIST | `06 1B` | `06 1B tt` | |
| `18` | SET_INPUT_TWIST | `06 18 tt` | `06 19 tt` | Signed byte, −3..9 dB (clamped): how much weaker the space tone arrives than mark. Positive for de-emphasized audio (a radio's speaker output). Affects 1200 baud only. 0 = no correction. |
| `19` | GET_INPUT_TWIST | `06 19` | `06 19 tt` | |
| `7C` | GET_MIN_INPUT_GAIN | `06 7C` | `06 7C 00 00` | |
| `7D` | GET_MAX_INPUT_GAIN | `06 7D` | `06 7D 00 04` | |
| `79` | GET_MIN_INPUT_TWIST | `06 79` | `06 79 FD` | −3 |
| `7A` | GET_MAX_INPUT_TWIST | `06 7A` | `06 7A 09` | 9 |

Examples:

```
06 01 00 C8   -> 06 0C 00 C8     output gain 200 (−5.5 dB)
06 18 FE      -> 06 19 FE        input twist −2 dB
06 1A 3C      -> 06 1B 3C        output twist 60: space at full level, mark at 80 %
```

### Input level and twist meters

| Sub | Name | Request | Reply |
|---|---|---|---|
| `04` | POLL_INPUT_LEVEL | `06 04` | `06 04 00` at once, then one level frame |
| `05` | STREAM_INPUT_LEVEL | `06 05` | a level frame every 100 ms |
| `2C` | POLL_INPUT_TWIST | `06 2C` | after 5 s: `06 2C mh ml sh sl` |

A level frame is `06 04 PP PP AA AA NN NN XX XX`, four 16-bit values computed over a 100 ms window
of raw ADC samples:

| Value | Meaning |
|---|---|
| PP PP | Vpp = Vmax − Vmin |
| AA AA | Vavg, the mean |
| NN NN | Vmin |
| XX XX | Vmax |

Each value is a 12-bit ADC code shifted left by 4, so full scale is 65520 and the bias point
(silence) is about 32768. The stream stops at the next SetHardware frame with at least a subcommand byte; that frame is
then processed as usual. If the modem's internal command queue is full at that moment, the stream
goes on until a later request.

The twist reply carries the mean power of the mark and the space tone, as signed 16-bit dB
relative to full scale × 256 (Q8). Only samples taken while a 1200 baud signal is being decoded
count. `80 00 80 00` means no 1200 baud signal was heard during the 5 s. Mark minus space, in
dB, is the input twist to set with `18`.

Example: mark −20.5 dB, space −26.0 dB, so set the input twist to about 5 or 6 dB.

```
06 2C  -> (5 s) -> 06 2C EB 80 E6 00
```

### Automatic input gain

| Sub | Name | Request | Reply |
|---|---|---|---|
| `2B` | ADJUST_INPUT_LEVELS | `06 2B` | `06 0D 00 gg` when done, then a save (`06 20 2A`) |

How the measurement works:

1. The modem measures the input for 2 s at the current gain step.
2. It picks the highest step whose predicted peak stays below half of full scale.
3. If the input clipped during the measurement, it steps down, waits 50 ms and measures again, up
   to 5 rounds.
4. A peak below 3 % of full scale counts as a silent input (squelch closed): the step is kept, the
   reply carries the unchanged value, and statistics id 53 counts the attempt.

Before sending `2B`:

- open the squelch, or make sure there is traffic or a steady signal;
- set the radio's volume where it will stay.

A request sent while the modem is transmitting is ignored, and so is one sent while a measurement
is already running; both go to statistics id 25 and get no reply. If PTT comes on during the
measurement, it is abandoned, the previous step stays, and it is counted in id 25 without a
reply. The input twist is not changed.

### Test tones

| Sub | Name | Request | Reply |
|---|---|---|---|
| `07` | SEND_MARK | `06 07` | none |
| `08` | SEND_SPACE | `06 08` | none |
| `09` | SEND_BOTH | `06 09` | none (mark and space alternate every bit) |
| `0A` | STOP_TX | `06 0A` | none |

The tones are those of the currently configured modem mode (1200/2200 Hz for AFSK 1200;
1600/1800 Hz for AFSK 300; constant ±amplitude / unscrambled 4800 Hz alternating pattern for FSK 9600; constant ±3 / 2400 Hz alternating ±3 preamble for M17 Packet). PTT goes on at once, without waiting for a clear
channel. The tone stops by itself after 15 s, and PTT is cut after 20 s of continuous keying (ERROR
LED, id 12) even if the command is repeated; for a longer test, stop it (`0A`) and start again.

A tone command sent while frames are being transmitted is ignored. A frame waiting to be sent
goes out after the tone. The output gain and twist apply to the tone exactly as to frames. Use
the tone to set the radio's microphone level (RV1, see the README).

### Save, reset and other settings

| Sub | Name | Request | Reply | Notes |
|---|---|---|---|---|
| `00` | SAVE | `06 00` | `06 20 2A` once written | see below |
| `2A` | SAVE_EEPROM_SETTINGS | `06 2A` | `06 20 2A` once written | same as `00` |
| `0B` | RESET | `06 0B` | none | re-initialises the receiver (filters, DCD, decoders); settings and statistics stay |
| `51` | SET_PASSALL | `06 51 vv` | `06 52 vv` | 1: frames with a bad FCS that the receiver reports while it has carrier also go to the host (as data frames, without FCS); 0: off (default) |
| `52` | GET_PASSALL | `06 52` | `06 52 vv` | |
| `4F` | SET_PTT_CHANNEL | `06 4F vv` | none | PTT style: 0 = simplex (default), not 0 = multiplex; see below |
| `50` | GET_PTT_CHANNEL | `06 50` | `06 50 00` or `06 50 01` | 0 simplex, 1 multiplex |

How a save works:

1. The save waits until the channel is idle: PTT off, nothing queued for transmission, no carrier
   on the active speed.
2. It then writes one 64-byte record into the last 4 KB of flash.
3. The `20 2A` reply comes only after the record has been written and read back. A failed write
   gets no reply and is counted in statistics id 52.

A record holds the KISS parameters of port 0, the modem type, M17 CAN and TX polarity inversion, the gains, the twists, pass-all, the PTT style and the digipeater callsign. A power
loss during a save leaves the previous record in effect.

### PTT style

The board has two PTT outputs, and the setting picks the one that keys the radio:

| Value | Style | Output | Keys the radio by |
|---|---|---|---|
| 0 | simplex (default) | PB0, MOSFET Q1 | pulling the PTT contact (J1 pin 4) to ground |
| not 0 | multiplex | PB1, MOSFET Q2 | loading the microphone line (J1 pin 3) with 2.2 kΩ to ground |

`06 4F vv` selects the style and does not reply (as on the Mobilinkd TNC3); `06 50` reports it as
`06 50 00` or `06 50 01`. The value is also in GET_ALL_VALUES, is changed in RAM and kept in
flash only by a save. The other output stays low. A change takes effect at the next keying: it is
applied only while the modem is idle, so a transmission never switches lines half-way.

```
06 4F 01      -> (no reply)      multiplex
06 50         -> 06 50 01
06 00         -> 06 20 2A        save
```

### Identity and capabilities

| Sub | Name | Request | Reply |
|---|---|---|---|
| `28` | GET_FIRMWARE_VERSION | `06 28` | `06 28` + ASCII `2.4.0` |
| `29` | GET_HARDWARE_VERSION | `06 29` | `06 29` + ASCII `DIGMO.TNC.V.1.0` |
| `2F` | GET_SERIAL_NUMBER | `06 2F` | `06 2F` + 24 ASCII hex digits (the chip's 96-bit unique ID) |
| `7B` | GET_API_VERSION | `06 7B` | `06 7B 02 01` |
| `7E` | GET_CAPABILITIES | `06 7E` | `06 7E 08 06` |

The capabilities value `0x0806` is the sum of three flags:

| Flag | Value |
|---|---|
| EEPROM save | `0x0002` |
| input auto-adjust | `0x0004` |
| firmware version | `0x0800` |

The strings carry no terminating zero.

### KISS parameters

| Sub | Name | Reply |
|---|---|---|
| `21` | GET_TXDELAY | `06 21 vv` |
| `22` | GET_PERSIST | `06 22 vv` |
| `23` | GET_TIMESLOT | `06 23 vv` |
| `24` | GET_TXTAIL | `06 24 vv` |
| `25` | GET_DUPLEX | `06 25 vv` |

These report the parameters of port 0. They are set with the standard KISS commands
1–5.

### Modem type (Mobilinkd extended commands)

| Request | Reply | Meaning |
|---|---|---|
| `06 C1 81` | `06 C1 81 tt` | active modem type: `01` = AFSK 1200 (default), `02` = AFSK 300, `03` = FSK 9600 G3RUH, `04` = M17 Packet |
| `06 C1 82 tt` | `06 C1 81 tt` | select active modem type (`01`..`04`); switches live in RAM when idle, persisted on save; unsupported values leave the setting unchanged and reply with the active type |
| `06 C1 83` | `06 C1 83 01 02 03 04` | supported types |

### FX.25 forward error correction (`0xCB`)

FX.25 RX runs always in parallel with plain AX.25 HDLC across AFSK 1200, AFSK 300 and FSK 9600
(deduplicated with plain HDLC; M17 is unaffected). Frames whose bit-stuffed length exceeds the
selected RS data capacity (max 239 bytes) automatically fall back to plain AX.25.

| Request | Reply | Meaning |
|---|---|---|
| `06 CB 01` | `06 CB 01 mm` | get active FX.25 TX mode |
| `06 CB 02 mm` | `06 CB 01 mm` | set FX.25 TX mode in RAM (persisted on save); invalid values clamp to `00` |

Values of `mm`: `00` = `off` (default), `01` = `16` check bytes, `02` = `32`, `03` = `64`, `04` = `auto`.

### GET_ALL_VALUES

`06 7F` returns one frame per value, in this order (port 0 shown):

| # | Frame | Contents |
|---|---|---|
| 1 | `06 7B 02 01` | API version |
| 2 | `06 28 …` | firmware version |
| 3 | `06 29 …` | hardware version |
| 4 | `06 2F …` | serial number |
| 5 | `06 0C 00 gg` | output gain |
| 6 | `06 1B tt` | output twist |
| 7 | `06 0D 00 gg` | input gain |
| 8 | `06 19 tt` | input twist |
| 9–13 | `06 21 vv` … `06 25 vv` | KISS parameters |
| 14 | `06 50 vv` | PTT style (0 simplex, 1 multiplex) |
| 15 | `06 52 vv` | pass-all |
| 16 | `06 7E 08 06` | capabilities |
| 17 | `06 7C 00 00` | minimum input gain |
| 18 | `06 7D 00 04` | maximum input gain |
| 19 | `06 79 FD` | minimum input twist |
| 20 | `06 7A 09` | maximum input twist |
| 21 | `06 C1 81 tt` | modem type |
| 22 | `06 C1 83 01 02 03 04` | supported types |

## Digipeater callsign (0xC5)

Specific to this modem; Mobilinkd programs ignore it. The callsign is used by the standalone
digipeater (see the README, "Digipeater mode"). It is a setting like the others: changed in RAM,
written to flash by a save (`06 00` or `06 2A`).

| Request | Reply | Meaning |
|---|---|---|
| `06 C5 01` | `06 C5 01` + ASCII call | the stored callsign, for example `N0CALL-1`; no `-0` suffix; nothing after `01` when no callsign is set |
| `06 C5 02` + ASCII call | `06 C5 02 01` accepted, `06 C5 02 00` rejected | set the callsign; an empty string clears it |
| `06 C5 03` | `06 C5 03 vv` | 1 if the digipeater is currently active (enabled and callsign set), else 0 |
| `06 C5 04` | `06 C5 04 vv` | get software digipeater enable flag (0 = off, 1 = on) |
| `06 C5 05 vv` | `06 C5 05 vv` | set software digipeater enable flag (0/1), updates live; persist with save |

Digipeater mode is controlled purely by `C5 04`/`C5 05` (saved in flash byte 34). While digipeater is active, KISS data frames from USB/BT are ignored, but `SetHardware` remains accessible so the digipeater can always be turned off.

## Bluetooth BM78 control (0xCA)

Controls the `BM78SPPS5MC2-0006AA` Bluetooth module (Transparent UART mode on `USART3`, `115200 8N1`). If the module is absent or not responding during boot auto-detection on `PB11`, `present = 0` and `USART3` and `PB15` (`LED5`) remain disabled.

| Request | Reply | Meaning |
|---|---|---|
| `06 CA 01` | `06 CA 01 pp ee cc mm` | status: `pp` present (0/1), `ee` enabled setting (0/1), `cc` connected from `PB4` (0/1), `mm` mode (0=off, 1=app, 2=eeprom, 3=flash) |
| `06 CA 02 vv` | `06 CA 02 vv` | set `bt_enable` (0/1); powers `BM78` on immediately or off after a 100 ms reply-drain delay; persist with save |
| `06 CA 03 mm` | `06 CA 03 mm ok` | enter `USB-CDC <-> UART` bridge mode (`1`=app, `2`=eeprom, `3`=flash); `ok=0` if `BM78` absent, invalid mode, or sent over Bluetooth |

In bridge modes `eeprom` (`2`, Microchip UI Tool) and `flash` (`3`, `isBTflash.exe`), hardware flow control (`RTS`/`CTS`) is disabled (plain `115200 8N1`). Reset or power-cycle the board to exit bridge mode.

A valid callsign is 1 to 6 letters or digits (`A`–`Z`, `0`–`9`; lower case is folded to upper
case), optionally followed by `-0` to `-15`. A rejected call leaves the stored one unchanged.
APRS path aliases are refused as well (`WIDE` followed by a digit, `TRACE` with an optional digit, `RELAY`; any SSID), so the
digipeater cannot be set to repeat as `WIDE1-1`.
Unknown second bytes are counted in id 48.

The digipeater runs only when the jumper is closed at power-up and a callsign was saved; in that
mode the modem accepts no commands at all, so the host only sees a reply to `03` in normal mode.
`06 C5 03 01` therefore means the jumper is closed but no valid callsign is saved: the modem runs
as a normal TNC (and flashes the ERROR LED every 2 s) so the call can be set.

Examples:

```
06 C5 02 4E 30 43 41 4C 4C 2D 31   -> 06 C5 02 01     set "N0CALL-1"
06 C5 01                           -> 06 C5 01 4E 30 43 41 4C 4C 2D 31
06 C5 02                           -> 06 C5 02 01     clear
06 C5 02 54 4F 4F 4C 4F 4E 47 31   -> 06 C5 02 00     "TOOLONG1": rejected
06 2A                              -> 06 20 2A        save
```

## Statistics (0xC4)

These subcommands are specific to this modem; Mobilinkd programs ignore them.

| Request | Reply | Meaning |
|---|---|---|
| `06 C4 00` | `06 C4 00 01` | statistics format version (1) |
| `06 C4 01` | one or more frames `06 C4 01` + records | every counter |
| `06 C4 02` | `06 C4 02` | reset the counters |

Each record is 5 bytes: `<id> <value, 32 bits big-endian>`. A frame holds up to 40 records, so the
86 counters/gauges come in three frames: ids 1–40, ids 41–80, and ids 81–86. A reply ends with a frame of fewer than 40 records (if the count were an exact multiple of 40, an empty frame `06 C4 01` would follow).

There are two kinds of counter:

- A **counter** counts events since power-up or since the last `C4 02`. It wraps at 2^32.
  `C4 02` resets counters without touching the firmware's own values: it stores a baseline that
  later reads subtract.
- A **gauge** is a current value and is not affected by `C4 02`.

Ids never change meaning; new ones are only added at the end. Unknown ids should be skipped.

| Id | Name | Kind | Meaning |
|---|---|---|---|
| 1 | uptime_s | gauge | seconds since power-up |
| 2 | input_gain | gauge | current PGA step |
| 3 | load_blocks | counter | 1 ms audio blocks processed |
| 4 | load_overruns | counter | audio blocks missed (CPU late); a save costs a few |
| 5 | load_cycles_max | gauge | worst block, CPU cycles (168000 = 100 %) |
| 6 | load_cycles_avg | gauge | average block, CPU cycles |
| 7 | clipped | counter | ADC samples at the rails (input too loud) |
| 8 | peak | gauge | loudest sample of the last second, 0..32768 |
| 9 | rx_dropped | counter | bad frames not reported (no carrier, or shadowed by a good copy) |
| 10 | rx_duplicates | counter | good frames reported by several decoders, passed once |
| 11 | tx_frames_sent | counter | frames transmitted |
| 12 | tx_timeouts | counter | PTT cut by the 20 s timeout |
| 13 | tx_bursts | counter | transmissions (PTT on) with frames |
| 14 | tx_tones | counter | test tones started |
| 15 | tx_tones_ignored | counter | tone commands ignored (frames being sent) |
| 16 | tx_encode_errors | counter | frames that could not be encoded |
| 17 | tx_csma_deferrals | counter | slots waited for a clear channel |
| 18 | tx_underruns | counter | audio blocks missed while transmitting |
| 19 | dac_underruns | counter | DAC DMA underruns |
| 20 | rx_during_tx | counter | frames heard while transmitting (not passed on) |
| 21 | rx_good_1200 | counter | good frames received, 1200 baud |
| 22 | rx_good_300 | counter | good frames received, 300 baud |
| 23 | rx_bad_1200 | counter | bad-FCS frames reported, 1200 baud |
| 24 | rx_bad_300 | counter | bad-FCS frames reported, 300 baud |
| 25 | adjust_ignored | counter | `2B` requests ignored (transmitting or already running) |
| 26 | stack_modem | gauge | free stack of the modem task, words |
| 27 | stack_io | gauge | free stack of the io task, words |
| 28 | stack_idle | gauge | free stack of the idle task, words |
| 29 | link_sent | counter | frames sent to the host over USB |
| 30 | link_drop_unconfigured | counter | frames dropped: USB not connected |
| 31 | link_drop_stalled | counter | frames dropped: no program has the port open |
| 32 | link_drop_busy | counter | frames dropped: USB write failed |
| 33 | link_stalls | counter | times the host stopped reading |
| 34 | host_data_frames | counter | data frames from the host |
| 35 | host_param_frames | counter | parameter frames (commands 1–5) applied |
| 36 | host_ignored | counter | frames ignored: `FF`, ports 1–15, unknown command, empty |
| 37 | host_hw_frames | counter | SetHardware frames |
| 38 | host_too_long | counter | frames over 338 bytes |
| 39 | host_bad_escape | counter | frames with a bad escape sequence |
| 40 | host_no_value | counter | parameter or SetHardware frames without a value |
| 41 | frames_queued | counter | received frames queued for the host |
| 42 | drop_pool_full | counter | received frames dropped: buffers full |
| 43 | host_bytes_dropped | counter | USB input bytes lost |
| 44 | tx_queued | counter | host frames queued for transmission |
| 45 | tx_drop_full | counter | host frames dropped: transmit queue full (4 frames) |
| 46 | hw_ops | counter | SetHardware actions passed to the audio side |
| 47 | hw_ops_dropped | counter | SetHardware actions lost: queue full |
| 48 | hw_unknown | counter | SetHardware requests not answered (unknown or unsupported) |
| 49 | hw_short | counter | SetHardware requests missing an argument |
| 50 | reply_dropped | counter | reply frames lost (reply buffer full or USB) |
| 51 | saves | counter | settings saved to flash |
| 52 | save_errors | counter | failed saves |
| 53 | adjust_silent | counter | `2B` runs that kept the gain (silent input) |
| 54 | digi_repeated | counter | frames repeated by the digipeater (queued for transmission) |
| 55 | digi_dupes | counter | frames the digipeater ignored as duplicates (same frame seen in the last 30 s) |
| 56 | digi_drop_full | counter | frames to repeat dropped: transmit queue or buffers full |
| 57 | host_bytes_ignored | counter | USB input bytes dropped unparsed in digipeater mode |
| 58 | safe_mode | gauge | 1 = running in safe mode (boot on the internal oscillator, no transmit or flash writes) |
| 59 | safe_refused | counter | refused in safe mode: SetHardware operations that need the modem task (save, test tones, level, auto-gain, twist, receiver reset, loopback, RX meter) and KISS data frames from the host |
| 60 | boot_fails | gauge | consecutive boots that did not reach the stable stage |
| 61 | safe_resets | gauge | resets seen while in safe mode |
| 62 | normal_info | gauge | info word of the last failed normal boot (layout below) |
| 63 | normal_stages | gauge | boot stages reached by that boot (bitmask, below) |
| 64 | normal_pc | gauge | faulting PC of that boot (0 if none) |
| 65 | normal_lr | gauge | LR at the fault |
| 66 | normal_cfsr | gauge | CFSR at the fault |
| 67 | normal_addr | gauge | fault address (MMFAR/BFAR) |
| 68 | safe_info | gauge | info word of the last reset in safe mode |
| 69 | safe_stages | gauge | boot stages reached by that boot |
| 70 | safe_pc | gauge | faulting PC (0 if none) |
| 71 | safe_lr | gauge | LR at the fault |
| 72 | safe_cfsr | gauge | CFSR at the fault |
| 73 | safe_addr | gauge | fault address |
| 74 | normal_blocks | gauge | load probe of the normal-mode record: modem audio blocks processed in that boot |
| 75 | normal_cycles_max | gauge | DWT cycles of the slowest block in that boot (one block period is 168000 cycles: 1 ms at 168 MHz) |
| 76 | normal_cycles_last | gauge | DWT cycles of the last block processed before the reset |
| 77 | normal_uptime_ms | gauge | uptime (ms) at the last 10 ms tick of the io task before the reset |
| 78 | stage_bpf | gauge | receiver profile, average CPU cycles per block (1 ms = 168000 cycles): 1200 input band-pass |
| 79 | stage_1200 | gauge | the rest of the receiver: 1200 demodulators, HDLC and callbacks |
| 80 | stage_300 | gauge | the 300 baud path: decimator, demodulators and HDLC |
| 81 | rx_good_9600 | counter | good frames received, 9600 baud |
| 82 | rx_bad_9600 | counter | bad-FCS frames reported, 9600 baud |
| 83 | stage_9600 | gauge | the 9600 baud path: LPF, DPLL, 3 slicers, descrambler and HDLC |
| 84 | rx_good_m17 | counter | good packets received, M17 Packet |
| 85 | rx_bad_m17 | counter | bad-CRC packets reported, M17 Packet |
| 86 | stage_m17 | gauge | the M17 Packet path: 81-tap RRC, sync estimator, incremental Viterbi and bridge |

Info word (ids 62 and 68): bits 0–7 reset cause (0 none, 1 power, 2 pin, 3 software, 4 IWDG, 5 WWDG,
6 low power, 7 option bytes), bits 8–15 fault (0 none, 1 Error_Handler, 2 HardFault, 3 MemManage,
4 BusFault, 5 UsageFault, 6 stack overflow, 7 watchdog, 8 NMI other than a flash ECC error in the settings pages; its address field is FLASH_ECCR), bits 16–23 watchdog mask (the tasks that had checked in since the last IWDG refresh: bit 0 modem, bit 1 io;
the missing bit is the stuck task; the mask is sampled in the idle hook, so if a task hogs the CPU and idle never runs, the recorded mask may show every task checked in), bit 24 HFSR.VECTTBL, bit 25 HFSR.FORCED, bit 26 HFSR.DEBUGEVT. In the firmware these are
`DIAG_INFO_*_SHIFT` in `diag_ids.h`.

Boot stages (ids 63 and 69, bitmask): 0x001 clocks, 0x002 peripherals, 0x004 audio init,
0x008 scheduler, 0x010 USB (io task running), 0x020 OPAMP, 0x040 ADC calibration, 0x080 audio start,
0x100 first audio block, 0x200 stable. A boot without 0x200 counts as failed.

Example: the first record of the first frame, uptime 3600 s.

```
06 C4 01 01 00 00 0E 10 02 00 00 00 03 03 …
         |-- id 1 ---| |-- id 2 = 3 --|
```

## Loopback test (0xC6)

Specific to this modem; Mobilinkd programs ignore it. Sends the stored maximum-length test frame
through the whole transmit chain without keying PTT and checks that the receiver decodes it. It
needs no radio. Not tested on hardware yet.

The test frame is an AX.25 UI frame `TEST` <- `DIGMO`, PID `F0`, 338 bytes without the FCS (the
longest frame the modem handles): the information field is the bytes 0..255 followed by 66 bytes
`FF`. The receiver counts a frame as good only if it is bit-identical to it.

| Request | Reply | Meaning |
|---|---|---|
| `06 C6 01 mm nn` | `06 C6 01 ss sent ok bad lost ovr` when the test ends | start at the configured modem speed; `mm` mode, `nn` frame count |
| `06 C6 02` | none of its own; the running test ends early and sends the reply of `01` | stop |

The test runs on port 0 in the currently configured modem mode (1200, 300, 9600 baud, or M17 Packet).
`mm` is 0 = internal, 1 = pins; `nn` is 1..255. Both may be left out (defaults: mode 0, count 1).
A mode above 1 or a count of 0 is refused at once with status 3. A stop with no test running is ignored.

Result bytes after `06 C6 01`:

| Byte | Meaning |
|---|---|
| `ss` | status: 0 finished (every requested frame was sent, also when the stop arrived during the last one), 1 stopped early, 2 busy (nothing was started: a test is running or its path restore is pending, a frame is keyed or in RELEASE or a tone is on, a host frame is queued or waiting in CSMA, or input auto-adjust is running), 3 bad arguments |
| `sent` | frames transmitted |
| `ok` | frames received bit-identical |
| `bad` | frames of the test speed received but not identical (bad FCS or other content) |
| `lost` | frames not received at all |
| `ovr` | receiver late blocks during the test (saturates at 255); must be 0 |

For status 2 and 3 the five counters are 0. After a stop the frame in progress still finishes and is
counted. Like any reply, the result is lost if the USB link drops it.

Modes:

- **internal (0):** the audio never leaves the chip. OPAMP1's output is connected to an internal ADC1
  channel (the receiver reads it instead of PA0) and PA2 stays silent. At the start the receiver is
  reset and the first frame is sent only after that.
- **pins (1):** the audio goes out on PA2 and is read on PA0; wire PA2 to PA0 (radio disconnected).
  No hardware is switched. On a built board PA0 is also the radio input, so real traffic at the test
  speed during the test is counted as bad.

In both modes PTT stays off, received frames are not passed to the host, the transmit queue is held
(host frames wait and go out after the test) and the digipeater does not run. Each frame is followed
by a settle time of 100 ms. At the end the audio path is restored first, then the queue is released
and the result is sent; a new start is answered with status 2 until then. The test transmits at full level with equal tones (gain 255, twist 50); the saved values are restored
after the test. In safe mode the command is not served.

Examples:

```
06 C6 01 00 0A    -> 06 C6 01 00 0A 0A 00 00 00   internal, 10 frames at configured speed, all ok
06 C6 01 01 14    -> 06 C6 01 00 14 13 01 00 00   pins, 20 frames, one bad
06 C6 01 00 32, then 06 C6 02 -> 06 C6 01 01 07 07 00 00 00   stopped after 7
06 C6 01 02 01    -> 06 C6 01 03 00 00 00 00 00   bad mode
```

Linux shell (`digmo loopback` does this and waits for the reply):

```
printf '\xC0\x06\xC6\x01\x00\x0A\xC0' > /dev/ttyACM0
```

## Enter bootloader (0xC7)

Specific to this modem; Mobilinkd programs ignore it. Makes the application reset into the USB
bootloader so a new firmware image can be loaded (used by `digmo flash`). Not tested on hardware yet.

| Request | Reply | Meaning |
|---|---|---|
| `06 C7 01` | `06 C7 01` | acknowledge, then reset into the bootloader about 100 ms later |

The reply goes out first on port 0; the reset follows after a short delay so the
reply can leave over USB. The USB device then disappears and re-enumerates as the bootloader. The
command also works in safe mode (it does not need the modem task). In digipeater mode it is not
available: host bytes are ignored there. A request without a subcommand (`06 C7`) is counted as
short and a subcommand other than `01` as unknown; neither gets a reply.

## RX level setup mode (0xC8)

Specific to this modem; Mobilinkd programs ignore it. Switches the board into RX audio level setup
mode (LED meter) so the radio volume and `JP1` can be adjusted on open-squelch noise or live traffic
using the carrier-board LEDs (`DCD` yellow = too low, `RX` green = optimal, `RX` + `ERROR` = high
margin, `ERROR` red = overload/clipping; onboard `PA8` LED blinks at 5 Hz, 50 ms pulse). The same
mode can also be toggled without a PC by holding the WeAct `KEY` button (`PC13`) for more than 2 s
during normal operation.

| Request | Reply | Meaning |
|---|---|---|
| `06 C8 00` | `06 C8 00 00` | stop (turn off); idempotent |
| `06 C8 01` | `06 C8 01 ss` | start (turn on, or reset the 5-minute timeout if already on); `ss`: `01` on, `02` busy |
| `06 C8 02` | `06 C8 02 ss` | query state; `ss`: `00` off, `01` on |

Only port 0 (`06`) is accepted; frames on ports 1–15 are ignored. Start returns `02` (busy) while
transmitting (or waiting in CSMA / RELEASE / test tone / queued TX frame), during a loopback test,
or while input auto-adjust is running. While active, TX/PTT and digipeater repeating are paused,
`input-gain` is unchanged, `loopback` returns busy (`02`), `adjust` and `tone` requests are ignored
(counted in statistics), flash saves are deferred, and the mode exits automatically after 5 minutes. In safe mode the command is not served; in digipeater mode host
bytes are ignored (use the `KEY` button). A truncated `06 C8` is counted as short and a subcommand
above `02` as unknown; neither gets a reply.

## M17 parameters (0xC9)

Specific to this modem; Mobilinkd programs ignore it. Reads and writes the M17 Packet Channel Access
Number (`can`, 0..15, default 0) and TX 4FSK polarity inversion (`tx_invert`, 0 = normal, 1 = inverted,
default 0; RX automatically detects polarity). Values change RAM only and are persisted to flash on
`06 00` / `06 2A` save.

| Request | Reply | Meaning |
|---|---|---|
| `06 C9 01` | `06 C9 01 <can> <tx_invert>` | read current M17 CAN (`0..15`) and TX inversion (`0` or `1`) |
| `06 C9 02 <can> <tx_invert>` | `06 C9 01 <can> <tx_invert>` | set M17 CAN (clamped to `0..15`) and TX inversion (`0` or `1`); replies with the active values |

A truncated request (`06 C9`, `06 C9 02`, or `06 C9 02 <can>`) is counted in id 49 (`hw_short`) and
gets no reply; an unknown subcommand is counted in id 48 (`hw_unknown`).

Examples:

```
06 C9 01         -> 06 C9 01 00 00    default CAN 0, normal TX polarity
06 C9 02 07 01   -> 06 C9 01 07 01    CAN 7, inverted TX polarity
06 2A            -> 06 20 2A          save to flash
```

## Requests that get no reply

- Subcommands of the TNC3 that this hardware lacks: battery level, USB power, Bluetooth, date and
  time, MAC address, error message. These are counted in id 48.
- Unknown subcommands, and unknown `C1`, `C4`, `C5`, `C6`, `C7`, `C8` or `C9` second bytes. These are counted in id 48.
- Requests missing their argument, for example `06 02` with no value or `06 C5` with no subcommand. These are counted in id 49.
- An empty SetHardware frame (`06` with no data). This is counted in id 40.
- `07`–`0A` (tones), `0B` (reset) and `4F`: these never reply.
- `2B` ignored or abandoned (transmitting, or a run already going): counted in id 25.
- A save that failed to write: counted in id 52.
- Requests whose work could not be passed to the audio side because the internal queue was full
  (`00`, `2A`, `2B`, `2C`; `04` still replies `04 00` but sends no level frame): counted in id 47.
- Any reply is lost if the USB link drops it, for example when no program has the port open. This
  is counted in id 50.

## Examples

For day-to-day work there is a ready-made client, the `digmo` console utility
([software/utils/README.md](software/utils/README.md)): it sends these requests, decodes the
replies and statistics, and monitors received frames, so the manual commands below are only
needed for scripting or debugging the protocol itself.

### Linux shell

Raw bytes go out with bash's `printf` (dash's `printf` does not know `\x`). Put the port in raw
mode first: by default the tty turns byte `0A` into `0D 0A` and echoes what it receives, so
`C0 06 0A C0` (stop the tone) would arrive as `C0 06 0D 0A C0`, a different command.

```sh
stty -F /dev/ttyACM0 raw -echo

# 1200 baud mark tone for setting the TX level, then stop
printf '\xC0\x06\x07\xC0' > /dev/ttyACM0
printf '\xC0\x06\x0A\xC0' > /dev/ttyACM0

# input gain step 2, then save
printf '\xC0\x06\x02\x00\x02\xC0' > /dev/ttyACM0
printf '\xC0\x06\x2A\xC0' > /dev/ttyACM0

# read every setting: hex dump in the background, then the request
xxd /dev/ttyACM0 &
printf '\xC0\x06\x7F\xC0' > /dev/ttyACM0
```

### Windows PowerShell

```powershell
$p = New-Object System.IO.Ports.SerialPort COM5,115200
$p.Open()
$p.Write([byte[]](0xC0,0x06,0x09,0xC0),0,4)        # alternating tone
Start-Sleep -Seconds 5
$p.Write([byte[]](0xC0,0x06,0x0A,0xC0),0,4)        # stop
$p.Write([byte[]](0xC0,0x06,0x28,0xC0),0,4)        # firmware version
Start-Sleep -Milliseconds 200
$b = New-Object byte[] 64; $n = $p.Read($b,0,64)
[BitConverter]::ToString($b,0,$n)                  # C0-06-28-32-2E-30-2E-30-C0
$p.Close()
```

### Python: read the statistics

Needs `pyserial` (`pip install pyserial`).

```python
import sys
import time

import serial

FEND, FESC, TFEND, TFESC = 0xC0, 0xDB, 0xDC, 0xDD

NAMES = [
    None, "uptime_s", "input_gain", "load_blocks", "load_overruns", "load_cycles_max",
    "load_cycles_avg", "clipped", "peak", "rx_dropped", "rx_duplicates", "tx_frames_sent",
    "tx_timeouts", "tx_bursts", "tx_tones", "tx_tones_ignored", "tx_encode_errors",
    "tx_csma_deferrals", "tx_underruns", "dac_underruns", "rx_during_tx", "rx_good_1200",
    "rx_good_300", "rx_bad_1200", "rx_bad_300", "adjust_ignored", "stack_modem", "stack_io",
    "stack_idle", "link_sent", "link_drop_unconfigured", "link_drop_stalled", "link_drop_busy",
    "link_stalls", "host_data_frames", "host_param_frames", "host_ignored", "host_hw_frames",
    "host_too_long", "host_bad_escape", "host_no_value", "frames_queued", "drop_pool_full",
    "host_bytes_dropped", "tx_queued", "tx_drop_full", "hw_ops", "hw_ops_dropped",
    "hw_unknown", "hw_short", "reply_dropped", "saves", "save_errors", "adjust_silent",
    "digi_repeated", "digi_dupes", "digi_drop_full", "host_bytes_ignored",
    "safe_mode", "safe_refused", "boot_fails", "safe_resets", "normal_info", "normal_stages",
    "normal_pc", "normal_lr", "normal_cfsr", "normal_addr", "safe_info", "safe_stages",
    "safe_pc", "safe_lr", "safe_cfsr", "safe_addr",
    "normal_blocks", "normal_cycles_max", "normal_cycles_last", "normal_uptime_ms",
    "stage_bpf", "stage_1200", "stage_300",
    "rx_good_9600", "rx_bad_9600", "stage_9600",
    "rx_good_m17", "rx_bad_m17", "stage_m17",
    "bt_present", "bt_connected", "bt_tx_sent", "bt_rx_bytes",
    "bt_drop_full", "bt_link_stalls", "bt_uart_errors",
    "rx_fx25_ok", "rx_fx25_err_bytes", "rx_fx25_bad",
    "tx_fx25_sent", "tx_fx25_fallback",
]


def kiss_frame(cmd, data=b""):
    out = bytearray([FEND, cmd])
    for b in data:
        if b == FEND:
            out += bytes([FESC, TFEND])
        elif b == FESC:
            out += bytes([FESC, TFESC])
        else:
            out.append(b)
    out.append(FEND)
    return bytes(out)


def kiss_split(buf):
    """Yield unescaped frames (command byte first) found in buf."""
    for raw in buf.split(bytes([FEND])):
        if not raw:
            continue
        out, esc = bytearray(), False
        for b in raw:
            if esc:
                out.append(FEND if b == TFEND else FESC)
                esc = False
            elif b == FESC:
                esc = True
            else:
                out.append(b)
        yield bytes(out)


def parse_stats(frames):
    stats = {}
    for f in frames:
        if len(f) < 3 or f[0] & 0x0F != 6 or f[1:3] != b"\xC4\x01":
            continue
        rec = f[3:]
        for i in range(0, len(rec) - 4, 5):
            ident = rec[i]
            name = NAMES[ident] if ident < len(NAMES) else f"id_{ident}"
            stats[name] = int.from_bytes(rec[i + 1:i + 5], "big")
    return stats


def main(port):
    with serial.Serial(port, 115200, timeout=0.5) as s:
        s.write(kiss_frame(0x06, b"\xC4\x01"))
        time.sleep(0.3)
        stats = parse_stats(kiss_split(s.read(4096)))
    for name, value in stats.items():
        print(f"{name:24} {value}")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0")
```

Run it as `python stats.py /dev/ttyACM0` (Linux) or `python stats.py COM5` (Windows). A received
data frame that happens to arrive at the same time is skipped by `parse_stats`.
