# DIGMO.TNC setup guide: connecting and adjusting the modem with a radio

This guide takes a DIGMO.TNC from a finished board to a working packet station: wiring the
radio cable, choosing the PTT style, setting the receive sensitivity, the transmit level and the
channel-access timing, and checking the result. It uses the `digmo` console utility
([software/utils/README.md](software/utils/README.md)); every step can also be done with raw KISS
SetHardware frames ([CUSTOM_KISS.md](CUSTOM_KISS.md)) or with the Mobilinkd configuration
programs, since the modem speaks the Mobilinkd TNC3 protocol.

> **Status.** The board has not been built and tested with a radio yet. The procedures below follow
> from the circuit and the firmware; the numbers given as starting points (levels, delays) are
> typical values, not measurements on this board. Please report what works with your radio.

## Contents

1. [What you need](#1-what-you-need)
2. [The radio cable](#2-the-radio-cable)
3. [First connection to the PC](#3-first-connection-to-the-pc)
4. [PTT style](#4-ptt-style)
5. [Receive: sensitivity and input gain](#5-receive-sensitivity-and-input-gain)
6. [Receive: input twist](#6-receive-input-twist)
7. [Transmit: audio level (RV1 and output gain)](#7-transmit-audio-level-rv1-and-output-gain)
8. [Transmit: output twist](#8-transmit-output-twist)
9. [Channel access: TXDELAY, persistence, slot time, TXtail](#9-channel-access-txdelay-persistence-slot-time-txtail)
10. [Saving the settings](#10-saving-the-settings)
11. [300 baud on HF (SSB)](#11-300-baud-on-hf-ssb)
12. [Checking the whole station](#12-checking-the-whole-station)
13. [Troubleshooting](#13-troubleshooting)
14. [Quick reference](#14-quick-reference)

## 1. What you need

- The assembled DIGMO.TNC board with the WeAct STM32G431 module and current firmware
  (`digmo info` shows the version; updates: README, "Flashing and the USB bootloader").
- A USB-C cable to the PC.
- The `digmo` utility: `software/utils/bin/windows/digmo.exe`, `software/utils/bin/linux/digmo`,
  or a build from source on macOS.
- A radio cable from J1 to the radio's speaker and microphone jacks (section 2).
- A small screwdriver for the multi-turn trimmer RV1.
- Ideally a second receiver (another handheld, a scanner or an SDR) to listen to your own
  transmission, and a dummy load or a frequency where test transmissions are allowed.
- For an over-the-air check: a second packet station (for example Dire Wolf with another radio)
  or local APRS traffic on 144.800 / 144.390 MHz.

Close every other program that uses the modem's COM port (Dire Wolf, APRSdroid, a terminal)
while `digmo` runs: only one program can own the port at a time.

## 2. The radio cable

J1 on the board (JST XH, 6 pins, 2.50 mm):

| J1 pin | Signal | Goes to the radio's |
|---|---|---|
| 1 | SPK | speaker / earphone output (1200/300 audio from the radio) |
| 2 | GND | ground (speaker, microphone, and 9600 data return) |
| 3 | MIC | microphone input (1200/300 audio to the radio) |
| 4 | PTT | PTT contact (simplex style, shared across 1200/300/9600/M17) |
| 5 | RX_9600 | discriminator / 9600 & M17 data out (Mini-DIN pin 4) |
| 6 | TX_9600 | flat modulator / 9600 & M17 data in (Mini-DIN pin 1) |

The connection is non-destructive: the board only listens on the speaker output and drives the
microphone input, nothing inside the radio is modified. Take the pinout of your radio's
speaker/microphone jacks from its manual; plugs and contact order differ between makers.

Notes:

- The RX input is AC-coupled (C1 1 µF) and clamped by two BAT85 diodes, so a normal speaker
  output cannot harm it. The TX output is AC-coupled too (C2 1 µF).
- The PTT MOSFETs give **no galvanic isolation**: the radio's ground and the PC's USB ground are
  connected through the board. If you hear hum or buzzing on transmit, suspect a ground loop
  (a radio powered from the same supply as the PC, a long USB cable) and run the radio from its
  battery for the test.
- Keep the speaker wire away from the microphone and PTT wires, and keep the cable short; RF
  getting into the cable is the most common cause of "it works into a dummy load but not into the
  antenna".

## 3. First connection to the PC

Plug the module's USB-C into the PC, then:

```
digmo ports        # finds the modem, e.g.  COM7  USB Serial Device (COM7)  DIGMO.TNC 1.2.0
digmo info         # versions, PTT style, digipeater callsign
digmo get          # all settings
```

If more than one candidate port is listed, add `-p COM7` (Windows) or `-p /dev/ttyACM0` (Linux) to
every command.

Before connecting the radio, a quick self-test checks the whole transmit and receive chain inside
the microcontroller, without the radio and without keying PTT:

```
digmo loopback --count 10                         # 1200 baud (default)
digmo set modem=300 ; digmo loopback --count 10   # 300 baud
digmo set modem=9600 ; digmo loopback --count 10  # 9600 baud G3RUH
digmo set modem=m17 ; digmo loopback --count 10   # M17 Packet (4FSK)
digmo set modem=1200                              # back to 1200 baud
```

All four should report `ok 10, bad 0, lost 0, overruns 0`.

## 4. PTT style

The board has two PTT outputs; a setting chooses which one keys the radio (the other stays off):

| Setting | Output | How it keys the radio | Typical radios |
|---|---|---|---|
| `ptt=simplex` (default) | Q1 pulls J1 pin 4 (PTT) to ground | a separate PTT contact | mobile and base radios with a data or accessory connector, a microphone connector with its own PTT pin |
| `ptt=multiplex` | Q2 loads J1 pin 3 (MIC) to ground through 2.2 kΩ | DC current on the microphone line | many handhelds whose speaker-microphone plug has no separate PTT contact and key when the microphone line is loaded |

With `multiplex` leave J1 pin 4 unconnected.

```
digmo set ptt=multiplex      # or ptt=simplex
digmo tone mark --time 2     # keys the radio for 2 s; the TX LED lights
```

Do this test into a dummy load or on a frequency where a short test is allowed. If the radio does
not key, check the cable first, then try the other style. The setting takes effect at the next
transmission and stays in RAM until `digmo save`.

## 5. Receive: sensitivity and input gain

The receive level is set in three places, from coarse to fine:

1. **The radio's volume control.** It sets the audio the board gets.
2. **Jumper JP1** (sensitivity range). Open: a 47 kΩ resistor in series with the input, for loud
   speaker outputs (the normal case). Closed: the resistor is bypassed, for quiet outputs
   (a line-level data jack, an earphone output with low volume).
3. **The input gain step** (`input-gain`, 0..4): the gain of the input amplifier inside the
   microcontroller, nominally ×1, ×3, ×7, ×15, ×31 (the real gain is lower, because the resistors
   in front of the input are in series with the amplifier's internal resistor). It can be set by
   hand or chosen automatically.

The target: on the strongest packet signals the input should use a good part of the converter's
range without reaching its ends. In terms of the level meter, about **25–50 % FS peak-to-peak**
on packet bursts, and the `clipped` counter does not grow. The demodulator has its own automatic
gain control per tone, so it does not need an exact level; what matters is no clipping and not a
whisper.

### Squelch

The modem's carrier detect (DCD, the yellow LED) reacts only to packet signals, not to noise, so
it is fine to run the radio with the **squelch open**: frames are not clipped at the start by the
squelch opening late, and weak stations are heard. With the squelch open the receiver hiss is
usually as loud as or louder than a packet signal on FM, which makes it a good reference for the
level. If the hiss bothers you, set the squelch low rather than tight.

### Procedure

1. Start with JP1 **open**, `input-gain` 0, and the radio's volume at about half to two thirds
   (avoid the top of the volume range: many handhelds distort there).
2. Open the squelch (or wait for traffic) and run the automatic gain:

   ```
   digmo adjust
   ```

   The modem measures the input for about 2 s, picks the highest step that keeps the peaks below
   half of full scale, and saves the result (`input gain 0 -> 3`, `saved`). With a silent input
   (squelch closed, no traffic) it keeps the current step.
3. Check the result with the level meter (Ctrl+C stops it):

   ```
   digmo level --stream
   ```

   It prints the peak-to-peak level of each 100 ms window, for example
   `Vpp 38.0 % FS (-8.4 dBFS)`. Watch it during packet bursts and receiver hiss.
4. Adjust:
   - `Vpp` reaches **100 % FS**, or `digmo stats` shows `clipped` growing: lower the radio's volume
     or `digmo set input-gain=<lower step>`.
   - At `input-gain` 4 the level stays **below about 10 % FS** with the volume at a comfortable
     setting: close JP1 and repeat from step 2.
   - With JP1 closed and `input-gain` 0 the input still clips at the lowest usable volume: open JP1.
5. Mark the radio's volume knob position: it is now part of the setting. If you change the volume,
   run `digmo adjust` again.

### Quick setup with the board LEDs (no PC required)

You can also pre-adjust the radio volume directly on the board using open-squelch noise (especially
handy for a standalone digipeater without a PC):

1. Open the radio's squelch and enter **RX level setup mode** either by holding the WeAct `KEY`
   button (`PC13`) for **more than 2 seconds** (while the modem is already running, not at power-up)
   or by running `digmo meter on`. The blue LED on the WeAct module (`PA8`) starts blinking rapidly
   (**5 Hz, 50 ms pulse**); TX/PTT and digipeater repeating are paused while the mode is active.
2. Adjust the radio's volume knob (and `JP1` if needed) while watching the carrier-board LEDs:
   - **All off** — silent (open the squelch or check the cable).
   - **DCD (yellow)** — too quiet: raise the volume (or close `JP1` / increase `input-gain`).
   - **RX (green)** — optimal receive level (good headroom below clipping; on SSB 300 baud, aim near
     the lower edge of green).
   - **RX (green) + ERROR (red)** — loud, upper margin: back the volume off slightly for headroom.
   - **ERROR (red)** — overload or ADC clipping: lower the volume (or open `JP1` / lower `input-gain`).
3. Exit setup mode by holding `KEY` again for **> 2 seconds** or running `digmo meter off`. If left
   on, the mode exits automatically after 5 minutes.

### Checking reception

```
digmo monitor          # decoded frames on screen; add -o rx.log to keep a log
digmo stats            # rx_good_1200, rx_bad_1200, clipped, peak
```

On the board: DCD (yellow) lights while a packet is heard, RX (green) flashes after every good
frame, ERROR (red/orange) after a frame with a bad checksum. Many ERROR flashes and few RX flashes
mean a weak, distorted or badly levelled signal; ERROR flashes at every burst on strong signals
usually mean clipping (level too high) or strong twist (section 6).

## 6. Receive: input twist

Twist is the level difference between the two tones (1200 and 2200 Hz at 1200 baud). FM
transmitters boost high frequencies (pre-emphasis) and receivers cut them back (de-emphasis);
taken from a speaker output, the 2200 Hz tone often arrives several dB weaker than the 1200 Hz
tone. The receiver already copes with a few dB (separate gain control per tone and three decision
thresholds at 0, −2 and +2 dB); the input twist setting corrects larger, steady differences.

```
digmo twist                  # listens for 5 s; needs 1200 baud traffic during that time
# mark 1.5 dB, space -4.5 dB -> set input-twist=6
digmo set input-twist=6
```

Run it while stations are transmitting (for example busy APRS traffic). It prints
`no 1200 baud signal heard` if nothing was decoded during the 5 s. The range is −3..+9 dB;
positive values mean the space tone (2200 Hz) is weaker, which is typical for speaker audio.
Different stations transmit with different twist, so measure a few times and use a typical value;
`0` is a safe default if in doubt. Input twist affects only 1200 baud.

## 7. Transmit: audio level (RV1 and output gain)

The transmit audio goes from the microcontroller through the trimmer **RV1** (a multi-turn
potentiometer, about 25 turns end to end) to the radio's microphone input. RV1 is the coarse
setting for your radio; the **output gain** (`output-gain`, 0..255, steps of 0.1 dB from 0 dB at
255 down to −25.5 dB at 0) trims it from the computer.

Too little level gives weak deviation and stations do not decode you; too much overdrives the
microphone amplifier and the radio's deviation limiter, distorts the tones and also stops
decoding. For 1200 baud AFSK on narrow and wide FM aim for about **3 kHz deviation** (between
2.5 and 3.5 kHz is fine).

### Procedure

1. Set the output gain to full and the output twist to neutral:

   ```
   digmo set output-gain=255 output-twist=50
   ```

2. Turn RV1 towards the low-level end. If you do not know which end that is, start with the
   tone in step 3 at a short duration and listen: the low end gives silence or a faint tone.
3. Key a test tone into a dummy load or on a test frequency, and listen on the second receiver:

   ```
   digmo tone both --time 15     # alternating 1200/2200 Hz, closest to real packet audio
   ```

   The tone stops by itself after 15 s (and PTT is always cut after 20 s); run the command again
   to continue. `digmo tone stop` (or Ctrl+C) stops it at once.
4. Turn RV1 up while the tone plays, and set the level by one of these methods (best first):
   - **Deviation meter or service monitor:** set about 3 kHz deviation with `tone both`.
   - **SDR waterfall:** the FM signal widens as the level rises; increase until the width stops
     growing, then back off by about a quarter of the range you just turned.
   - **By ear on a second radio:** increase until the tone stops getting louder, then back off a
     little; the tone must sound clean, not harsh or buzzy.
5. Check with real frames (section 12). If the far station decodes you only now and then, try a
   little less level first: too much is more common than too little.
6. Once RV1 is set, small corrections (a different radio of the same model, a different microphone
   gain menu setting) can be made with `output-gain` instead of the trimmer:

   ```
   digmo set output-gain=230     # 2.5 dB lower
   ```

Leave RV1 alone if you later use the board on HF (section 11) and change `output-gain` instead,
or note the RV1 setting for each radio. The radio's own microphone gain menu, if it has one, works
in the same direction; keep it at its default while you set RV1.

## 8. Transmit: output twist

`output-twist` (0..100, default 50) balances the two transmitted tones: above 50 the mark tone
(1200 Hz) is reduced, below 50 the space tone (2200 Hz): 75 = mark at half level, 25 = space at
half level. Most radios need no correction (the receiving station has the same pre-/de-emphasis
pair, which cancels out). Change it only if a receiving station reports strong twist on your
signal, for example another DIGMO.TNC running `digmo twist`, or Dire Wolf's audio level report
(`audio level = 50(25/12)`: the two numbers in parentheses are mark and space). Adjust in small
steps (±5) and check again.

## 9. Channel access: TXDELAY, persistence, slot time, TXtail

These standard KISS parameters apply to KISS port 0 (the modem uses port 0 only; ports 1–15 are
ignored). `digmo get` shows them in milliseconds.

| Parameter | Default | What it does | How to set it |
|---|---|---|---|
| `txdelay` | 500 ms | time between PTT and the start of the frame, filled with flags | long enough for the radio to come up to full power and for the far receiver to open its squelch. Handhelds often need 200–300 ms, old synthesised radios more. Lower it in steps of 50 ms while a second station still decodes every frame, then add 100 ms of margin. Too short: the far station loses the start of your frames. |
| `persist` | 63 (25 %) | p-persistence: the chance to transmit in each slot once the channel is clear | 63 is the usual APRS value; leave it. 255 sends at once (only for a point-to-point link). |
| `slottime` | 100 ms | how often the modem rolls the dice when the channel is clear | 100 ms is the usual value; leave it. |
| `txtail` | 0 ms | flags sent after the frame before PTT is released | 0 is fine: the modem already keeps PTT on for 10 ms after the last sample to cover the radio's audio delay. Raise it (for example 30–50 ms) only if the far station loses the end of your frames. |
| `duplex` | half | `full` skips the channel check | keep `half` on a shared channel. |

```
digmo set txdelay=300
digmo set txdelay=300 txtail=50
```

The modem waits for a clear channel on the configured speed before transmitting, and does not pass
the frames it hears during its own transmission to the PC.

## 10. Saving the settings

`digmo set` changes the settings in RAM only. To keep them after a power-off:

```
digmo save
```

The save waits until the channel is idle (PTT off, nothing queued, no carrier),
then writes one record with all settings: modem speed, gains, twists, pass-all, PTT style, digipeater
callsign and the KISS parameters of port 0. `digmo adjust` saves by itself. KISS parameters
that a TNC program (for example Dire Wolf) sends when it connects are applied in RAM only and do
not overwrite the saved record.

## 11. 300 baud on HF (SSB)

300 baud packet uses the tones 1600 and 1800 Hz on an SSB transceiver (usually upper sideband on
the standard HF packet frequencies). The modem runs one configured speed at a time on KISS port 0;
switch it to 300 baud with `digmo`:

```
digmo set modem=300
digmo save
```

Switch back to VHF 1200 baud at any time with `digmo set modem=1200` (and `digmo save` to persist).
Your TNC program always uses KISS port 0.

- **Tuning.** The receiver tolerates a tuning error of about ±50 Hz (it runs three demodulators
  35 Hz apart), so a station that is a little off frequency is still decoded. Keep the receiver's
  filter wide enough to pass 1500–1900 Hz.
- **Receive level.** The same procedure as in section 5. On SSB keep the squelch off and the AGC
  of the receiver on; run `digmo adjust` or `digmo meter on` on band noise with the volume where you will keep it.
- **Transmit level.** With `modem=300` active, key the 300 baud test tone (`digmo tone both`) and raise the level
  until the transceiver's ALC just begins to act, then back off until the ALC reading is at or
  near zero. With ALC driven hard the signal splatters and is harder to decode. Set it with
  `output-gain` if RV1 is already set for a VHF radio.
- **Power and duty.** A 300 baud frame of 100 bytes takes about 3 s; with the default TXDELAY add
  0.5 s. Check that your transceiver is rated for the duty cycle at the chosen power.
- **TXDELAY.** HF transceivers switch fast; 200–300 ms is usually enough (`digmo set txdelay=250`). Long
  delays cost a lot of air time at 300 baud.

### 9600 baud G3RUH (FM data port)

9600 baud G3RUH uses baseband FSK and requires a radio with a 9600-baud data port (typically a 6-pin Mini-DIN connector: flat discriminator RX → J1 pin 5 `RX_9600`, flat TX modulator input → J1 pin 6 `TX_9600`, PTT → J1 pin 4, GND → J1 pin 2). Handheld speaker/microphone jacks cannot pass 9600 baud baseband.

```
digmo set modem=9600 ptt=simplex
digmo save
```

- **Receive level.** Open squelch on the discriminator output and use `digmo adjust`, `digmo level --stream`, or `digmo meter on` (`input-gain=0..4` sets OPAMP3 gain +1/+2/+4/+8/+16).
- **Transmit level (RV2).** Run `digmo tone both` (transmits an unscrambled 4800 Hz calibration waveform) and adjust **RV2** (`10k` trimmer) for ~3 kHz FM deviation (use `output-gain` for fine trim).
- **TXDELAY.** 9600 baud flags are 8× shorter than at 1200 baud; 100–250 ms (`digmo set txdelay=150`) is typical.

### M17 Packet mode (FM data port)

M17 Packet Mode (4FSK, 4800 sym/s, K=5 FEC) uses the same flat FM data port wiring as 9600 baud (`RX_9600` on J1 pin 5, `TX_9600` on J1 pin 6, PTT on J1 pin 4, GND on J1 pin 2). It operates as a transparent AX.25 (KISS port 0) ↔ M17 Packet bridge: AX.25 frames sent by your PC software are encapsulated as M17 Protocol ID `0x01`, while incoming M17 `0x01` (AX.25), `0x02` (APRS), and `0x05` (SMS) packets appear on KISS port 0 as standard AX.25 frames.

```
digmo set modem=m17 m17-can=0 m17-tx-invert=off ptt=simplex
digmo save
```

- **Receive level & polarity.** Open squelch on the discriminator output and adjust level with `digmo adjust`, `digmo level --stream`, or `digmo meter on` (`input-gain=0..4` sets OPAMP3 gain +1/+2/+4/+8/+16). RX polarity is detected automatically from the M17 syncwords, so no RX inversion setting is needed.
- **Transmit level (RV2) & polarity.** Run `digmo tone both` (transmits a 2400 Hz `±3` alternating preamble) and adjust **RV2** (`10k`) for **2.4 kHz peak FM deviation** (use `output-gain` for fine trim). If the receiving M17 radio/hotspot requires inverted TX modulation on your rig, set `digmo set m17-tx-invert=on` and `digmo save`.
- **CAN & TXDELAY.** `m17-can` (`0..15`, default `0`) sets the M17 Channel Access Number used on TX and filtered on RX. `txdelay` controls the M17 preamble length (minimum 40 ms; 100–200 ms is typical for FM transceivers).

## 12. Checking the whole station

1. **Self-test** (no radio needed): `digmo loopback --count 10`, as in section 3.
2. **Receive:** with traffic on the frequency, `digmo monitor` shows decoded frames; `digmo stats`
   shows `rx_good_1200` growing and `clipped` staying at 0.
3. **Transmit:** start your TNC program (Dire Wolf with `KISSCOM`/`kissutil`, APRSdroid over USB,
   Xastir, YAAC and so on) on the modem's port and send a beacon. On a second station (for example
   Dire Wolf with a second radio) the frame must be decoded; Dire Wolf also prints the audio level
   and the mark/space balance of your signal. Send 10–20 beacons and count: all of them should be
   decoded at a good signal level.
4. **Statistics after a session:** `digmo stats` should show `load_overruns`, `tx_underruns`,
   `dac_underruns` and `tx_timeouts` at 0 (a few `load_overruns` right after a save are normal).

## 13. Troubleshooting

| Symptom | Likely cause | What to do |
|---|---|---|
| `digmo ports` finds nothing | another program holds the port | close the other program and replug USB |
| DCD never lights, no frames | no audio, wrong pins, volume at zero | `digmo level --stream`: the level must react to the radio's audio; check the cable and J1 pin 1 |
| DCD lights, mostly ERROR flashes | clipping, strong twist, weak signals | check `clipped` and the level (section 5); run `digmo twist` (section 6) |
| `clipped` grows quickly | input too loud | lower the volume or `input-gain`; open JP1 |
| Level never above ~10 % FS | input too quiet | raise the volume, `input-gain` 4, close JP1 |
| Radio does not key | wrong PTT style or wiring | section 4; try the other style; check J1 pin 4 (simplex) or pin 3 (multiplex) |
| Radio keys but transmits no audio | RV1 at minimum, MIC wire | turn RV1 up with `digmo tone both`; check J1 pin 3 |
| Radio keys by itself and stays keyed (multiplex) | the microphone line of this radio does not suit multiplex keying | use the simplex style with a separate PTT contact if the radio has one |
| Far station decodes only some of your frames | level too high (most often), TXDELAY too short, twist | lower `output-gain` by 2–3 dB, raise TXDELAY by 100 ms, check twist on the far side |
| Hum or buzz on your signal | ground loop through USB | run the radio from its battery, use a shorter USB cable, keep the radio cable short |
| Works into a dummy load, fails on the antenna | RF in the cable | ferrite on the radio cable and the USB cable; move the antenna away from the board |
| ERROR LED lights and PTT drops after 20 s | PTT timeout | normal protection for a tone or an overly long transmission; check `tx_timeouts` |
| ERROR LED flashes every 2 s, no digipeating | `digi=on` but no digipeater callsign saved | `digmo set digi-call=...`, `digmo save`, see the README, "Digipeater mode" |

## 14. Quick reference

```
digmo ports | info | get
digmo set modem=1200|300|9600|m17
digmo set m17-can=0..15 m17-tx-invert=off|on
digmo set ptt=simplex|multiplex
digmo adjust                          # automatic input gain (squelch open), saves
digmo level --stream                  # input level, Ctrl+C to stop
digmo meter [on|off]                  # LED level meter on DCD/RX/ERROR (or hold KEY > 2 s)
digmo set input-gain=0..4
digmo twist ; digmo set input-twist=-3..9
digmo set output-gain=0..255 output-twist=0..100
digmo tone mark|space|both [--time 1..15] ; digmo tone stop
digmo set txdelay=300 persist=63 slottime=100 txtail=0
digmo save
digmo monitor [-o rx.log] ; digmo stats [--watch 1]
digmo loopback [--count N]
```

Hardware controls: **JP1** closed = sensitive 1200/300 RX input; **RV1** = 1200/300 TX level; **RV2** = 9600 / M17 TX level; **KEY** (`PC13`) held > 2 s while
running = toggle RX level LED meter (held at power-up = USB bootloader). Digipeater mode is enabled in software via `digmo set digi=on`.
