# Bill of materials — DIGMO.TNC

Parts for **one board**. All parts except the optional Bluetooth module (`U3`, 1.1 mm castellated SMD) are
through-hole (if `U3` is omitted, the modem works normally over USB-C and the build is 100% through-hole). The machine-readable list generated from the schematic is
[`KiCAD/docs/digmo_tnc_bom.csv`](KiCAD/docs/digmo_tnc_bom.csv) (fields `Spec`
and `MPN` of the schematic symbols); this file adds the parts that are not on the schematic and
ordering/assembly notes. Keep both in sync when the schematic changes.

## On the board

| Qty | Value | Part | MPN / example | References |
|---:|---|---|---|---|
| 1 | — | WeAct STM32G431 CoreBoard **Long** (STM32G431CBT6 or CBU6), with its 2×24 pin headers | WeAct Studio | U2 |
| 1 | BM78SPPS5MC2-0006AA | Bluetooth 4.2/5.0 Dual-Mode Flash module, shielded, integral chip antenna, 1.1 mm castellated SMD (FW 1.38) | BM78SPPS5MC2-0006AA | U3 |
| 1 | MCP1702-4002E/TO | Low-dropout regulator, 4.0 V, 250 mA, TO-92 (`+5V` → `+4V0_BT` for `U3` `BAT_IN`) | MCP1702-4002E/TO | U1 |
| 3 | 47 kΩ | Resistor, metal film, 0.25 W, 1 %, axial 0207 (6.3 × 2.5 mm), 7.62 mm pitch | — | R1, R12, R13 |
| 2 | 1 kΩ | same | — | R2, R20 |
| 1 | 2.2 kΩ | same | — | R3 |
| 2 | 220 Ω | same | — | R4, R9 |
| 3 | 100 kΩ | same | — | R5, R10, R18 |
| 2 | 22 kΩ | same (`R6` TX audio; `R23` `U3` `SW_BTN` pull-down) | — | R6, R23 |
| 5 | 470 Ω | same (`R14–R17` `LED1–LED4`; `R22` blue `LED5` from `+5V`) | — | R14–R17, R22 |
| 2 | 3.3 kΩ | same | — | R11, R19 |
| 1 | 4.7 kΩ | same (`U3` `EAN` pull-down to GND) | — | R21 |
| 1 | 1 kΩ | Trimmer, multiturn, top adjust, 3296W (1200/300 TX `MIC`) | Bourns 3296W-1-102LF | RV1 |
| 1 | 10 kΩ | Trimmer, multiturn, top adjust, 3296W (9600 TX `DATA IN`) | Bourns 3296W-1-103LF | RV2 |
| 3 | 1 µF | Film capacitor PET (MKS/MKT), ≥ 50 V, 5 mm pitch, body ≤ 7.2 × 5.5 mm | — | C1, C2, C9 |
| 2 | 1 µF | Ceramic MLCC radial, **X7R**, 50 V, 5 mm pitch (`U1` MCP1702 input/output decoupling) | — | C13, C14 |
| 4 | 10 µF | Aluminium electrolytic, ≥ 16 V, Ø 5 mm, 2 mm pitch (`C8` 3V3, `C12` TX_9600, `C15` `+4V0_BT`, `C17` `BT_VDD_IO`) | — | C8, C12, C15, C17 |
| 1 | 47 µF | Aluminium electrolytic, ≥ 16 V, Ø 5 mm, 2 mm pitch (`V_BIAS` AC ground) | — | C6 |
| 4 | 100 nF | Ceramic MLCC radial, X7R, 50 V, 5 mm pitch (`C5` V_BIAS, `C7` 3V3, `C16` `+4V0_BT`, `C18` `BT_VDD_IO`) | — | C5, C7, C16, C18 |
| 1 | 1 nF | Ceramic MLCC radial, **C0G/NP0**, 50 V, 5 mm pitch (9600 RX filter) | — | C10 |
| 2 | 10 nF | Ceramic MLCC radial, **C0G/NP0**, 50 V, 5 mm pitch (audio / 9600 TX filter) | — | C4, C11 |
| 1 | 22 nF | Ceramic MLCC radial, **C0G/NP0**, 50 V, 5 mm pitch (audio filter) | — | C3 |
| 4 | — | Schottky diode, small signal, DO-35 | BAT85 | D1–D4 |
| 1 | — | N-channel MOSFET, TO-92 (PTT simplex) | 2N7000 | Q1 |
| 1 | — | N-channel logic-level MOSFET, 20 V, 0.53 A, Vgs(th) 0.5–1.0 V, TO-92 (PTT multiplex) | TN0702N3-G | Q2 |
| 1 | TX | LED 5 mm, red | — | LED1 |
| 1 | DCD | LED 5 mm, yellow | — | LED2 |
| 1 | RX | LED 5 mm, green | — | LED3 |
| 1 | ERROR | LED 5 mm, red or orange | — | LED4 |
| 1 | BT | LED 5 mm, **blue** (Vf ≈ 3.0 V, driven from `+5V` via `R22` 470 Ω to `PB15` open-drain, ~4 mA) | — | LED5 |
| 1 | — | JST XH header 1×6, 2.50 mm, vertical: radio connector (`SPK, GND, MIC, PTT, RX_9600, TX_9600`) | B6B-XH-A | J1 |
| 1 | — | JST XH header 1×2, 2.50 mm, vertical: external `+5V` supply (standalone digipeater / BT operation) | B2B-XH-A | J2 |
| 1 | — | Pin header 1×2, 2.54 mm, male, straight (sensitive RX input) | — | JP1 |

## `J1` radio connector pinout

| `J1` Pin | Signal | Mode | Standard 6-pin Mini-DIN `DATA` (Yaesu / Kenwood / Icom) |
|---:|---|---|---|
| 1 | `SPK` | 1200 / 300 | Pin 5 (`1200 OUT`, optional) |
| 2 | `GND` | All | Pin 2 (`GND`) |
| 3 | `MIC` | 1200 / 300 | — *(handheld / MIC cable only)* |
| 4 | `PTT` | All | Pin 3 (`PTT`, simplex open-drain) |
| 5 | `RX_9600` | 9600 | Pin 4 (`9600 OUT`, discriminator) |
| 6 | `TX_9600` | 9600 | Pin 1 (`DATA IN`) |

## Not on the schematic

| Qty | Part | Note |
|---:|---|---|
| 1 | Jumper cap 2.54 mm | for `JP1` (closed = sensitive RX input) |
| 2 | Female header 1×24, 2.54 mm, straight | optional: socket the STM32 module instead of soldering it in |
| 4 | M3 standoff + 2 × M3 screw | mounting holes are 3.2 mm (`REF1–REF4`, four corners); **use a nylon M3 standoff & screw in bottom-right `REF4`** (adjacent to `U3` chip antenna keepout) |
| 1 | Radio cable | JST XH 6-pin housing XHP-6 + crimps to `J1`, plugs to suit the radio (handheld SPK/MIC/PTT or 6-pin Mini-DIN `DATA` for 9600; not part of this board) |
| 1 | +5 V cable / mating connector | JST XH 2-pin housing XHP-2 + crimps for `J2`, when running standalone without USB |

## Ordering & assembly notes

- **Bluetooth module (`U3`, optional):** order the **Flash** variant **`BM78SPPS5MC2-0006AA`** (factory pre-flashed with FW 1.38, field-upgradable over UART via STM32 USB-C bridge; **do not** substitute the unshielded or ROM variants). Leaving `U3` unpopulated is fully supported: the firmware automatically detects its absence and operates normally over USB-C (you may also omit `U1`, `LED5`, `R21`–`R23`, and `C13`–`C18` for a USB-only build). When populated, `U3` has 33 castellated SMD pads on a 1.1 mm pitch — hand-solder with a fine chisel tip and tacky flux (tack two opposite corner GND pads first, inspect under magnification) or order via JLCPCB PCBA (Global Sourcing). Use a **nylon** M3 standoff/screw in bottom-right `REF4` (no metal hardware near the antenna keepout area).
- **Bluetooth LDO (`U1`):** use **`MCP1702-4002E/TO`** (4.0 V fixed, TO-92, pinout `1=GND, 2=VIN, 3=VOUT`). This keeps `U3` `BAT_IN` solidly in the middle of its 3.3–4.2 V range (providing ≥ 0.7 V headroom above the internal 3.3 V LDO dropout). **Use ceramic X7R 1 µF capacitors for `C13` and `C14`** (MCP1702 stability requires low-ESR ≥ 1 µF ceramic input/output capacitors; do not omit).
- **LEDs:** `LED1–LED4` are driven from 3.3 V through 470 Ω — use standard red / yellow / green / orange types (Vf ≈ 2 V). `LED5` (`BT`) is driven from `+5V` through `R22` (470 Ω) into STM32 `PB15` (5V-tolerant open-drain), specifically designed for a standard **blue** 5 mm LED (Vf ≈ 3.0 V, ~4.0 mA).
- **Resistors:** 5 % carbon film also works; 1 % metal film is preferred for the bias divider (`R12`, `R13`).
- **`C3`, `C4`, `C10`, `C11`:** C0G/NP0 keeps the audio and 9600 filters stable; X7R works but drifts with voltage and temperature.
- **`C12`:** standard polarised 10 µF ≥ 16 V electrolytic (`+` toward `RV2` wiper, `−` toward `J1.6 TX_9600`); a non-polarised/bipolar 10 µF electrolytic in the same Ø 5 mm / 2 mm footprint is a drop-in option if driving a DC-biased input.
- **PTT MOSFETs:** `Q1` is 2N7000 (60 V, TO-92, `PTT simplex`) and `Q2` is TN0702N3 (20 V, low-threshold logic-level `Vgs(th)` 0.5–1.0 V, TO-92, `PTT multiplex`, same `S-G-D` pinout), driven directly from 3.3 V GPIO pins. `Q2` uses a lower-threshold device so 3.3 V drive fully saturates it on Yaesu single-wire `MIC/PTT` lines (a 2N7000 can leave > 1 V across `Vds` at 3.3 V gate drive and prevent TX keying). There is no optocoupler and no TVS on this revision, so the radio is not galvanically isolated. `digmo_tnc.kicad_dru` relaxes intra-footprint pad clearance to 0.2 mm for `Q1`, `Q2`, `U1` (TO-92), and `U3` (1.1 mm pitch).
- **Spares:** small parts are cheap; ordering 5–10 of each resistor/capacitor value and a couple of spare diodes, LEDs, MOSFETs, and an extra `MCP1702-4002E/TO` is recommended.
