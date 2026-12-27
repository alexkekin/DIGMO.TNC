# BM78SPPS5MC2 Firmware Update & Configuration Guide (DIGMO.TNC)

This folder contains the official Microchip firmware packages, configuration UI Tool, and reference documentation for updating and configuring the **BM78SPPS5MC2-0006AA** Bluetooth dual-mode module directly through the **DIGMO.TNC** USB-C port — **no external USB-UART adapter or physical jumpers are required**.

## Downloaded Files

| File | Description |
|---|---|
| `IS1678_BM78_Firmware_v1.39.zip` | **Latest** BM78 / IS1678 Flash firmware package (**v1.39**) |
| `BM78SPPx5MC2-IS1678SM_Firmware_1.38.zip` | Factory Flash firmware for `BM78SPPS5MC2-0006AA` (**v1.38**, fallback/reference) |
| `IS1678_UI_Tool.zip` | Microchip **UI Tool** for editing and writing the BM78 EEPROM table |
| `IS1678_UITool_UserGuide.pdf` | Official UI Tool User Guide |
| `BM78-EEPROM-Upgrade-Protocol-DS00004307.pdf` | AN4307 — BM78 EEPROM Upgrade Protocol |
| `BM78-Bluetooth-Dual-Mode-Module-DS60001380.pdf` | BM78 Dual-Mode Bluetooth Module Datasheet |

> Source: [Microchip BM78 Product Page](https://www.microchip.com/en-us/product/BM78) and [IS1678 Product Page](https://www.microchip.com/en-us/product/IS1678).

---

## Prerequisites

1. A Windows PC (Microchip's flashing & UI tools are Windows executables).
2. A **DIGMO.TNC** board running firmware **v2.3.0** or newer.
3. `digmo.exe` from `software/utils/bin/windows/digmo.exe`.
4. Unpack the ZIP archives (`IS1678_BM78_Firmware_v1.39.zip` and `IS1678_UI_Tool.zip`) into subfolders on your PC.

Check that the board detects `BM78` before starting:

```powershell
..\..\software\utils\bin\windows\digmo.exe bt status
```

Expected output:
```text
present    yes
enabled    yes
connected  no
mode       app
```

---

## Step 1 — Update BM78 Flash Firmware (v1.39)

> Note: `BM78SPPS5MC2-0006AA` ships from the factory with **FW 1.38**. Update to **v1.39** if you want the latest fixes.

1. Enter **Write Flash bridge mode** via USB:
   ```powershell
   ..\..\software\utils\bin\windows\digmo.exe bt bridge flash
   ```
   The STM32 automatically sets the BM78 mode straps (`SW_BTN=H`, `P2_0=L`, `P2_4=L`, `EAN=H`), resets the module, and opens a transparent `USB-CDC <-> UART` bridge at **`115200 8N1` with NO flow control (`RTS/CTS` disabled)**.  
   The blue **`LED5 (BT)`** starts **blinking fast** (100 ms ON / 100 ms OFF).

2. Open the unpacked **`IS1678_BM78_Firmware_v1.39`** folder and launch **`Tools\ISBT_Flash_Update_3.0.0.21\isbtflash.exe`**.

3. In `isbtflash.exe`:
   - Select the **COM port** of DIGMO.TNC (same port used by `digmo.exe`).
   - Set **Baud Rate** to **`115200`**.
   - Load the firmware bank files from **`Firmware Image Files\Firmware Files\IS1678_DUAL_SPP_SHADOW.H00`** (`.H00`–`.H04`).
   - Click **Connect** / **Update** (Write Flash).

4. Wait until flashing reports **100% / Pass / Success**.  
   **Do NOT unplug USB or power during the Flash write!**

5. **Reset or power-cycle the board** to exit bridge mode.  
   *(Reopening the COM port inside Microchip's tool does NOT exit the bridge; only a board reset or power cycle restores normal `APP` mode.)*

---

## Step 2 — Configure BM78 EEPROM (Required for KISS Operation)

1. Enter **Test / Write EEPROM bridge mode** via USB:
   ```powershell
   ..\..\software\utils\bin\windows\digmo.exe bt bridge eeprom
   ```
   The STM32 sets `SW_BTN=H`, `P2_0=L`, `P2_4=H`, `EAN=L`, resets the BM78, and opens a transparent bridge at **`115200 8N1` with NO flow control (`RTS/CTS` disabled)**.  
   The blue **`LED5 (BT)`** blinks fast (100 ms).

2. Launch the newer **`Tools\IS1678SM_UI_Tool v100.131\IS1678SM_UI_Tool v100.131.exe`** bundled inside **`IS1678_BM78_Firmware_v1.39.zip`** (or `IS1678S_151_UI_Tool v100.108.exe` from `IS1678_UI_Tool.zip`), and refer to `IS1678_UITool_UserGuide.pdf` for screenshots. Use **`EEPROM_Tool.exe`** in the same folder to write the generated `.txt`/`.eep` table to the module over the COM port.

3. Configure the following settings for **DIGMO.TNC**:
   - **Device Name:** e.g., `DIGMO.TNC`
   - **Operation Mode:** **Dual-Mode (BR/EDR SPP + BLE)**, **Transparent UART** (not Auto/Manual Pattern Test mode)
   - **UART Baud Rate:** **`115200`** (8 data bits, No parity, 1 stop bit)
   - **Hardware Flow Control (`RTS/CTS`):** **Enabled** *(used in normal `APP` mode by STM32 `USART3`)*
   - **Pairing / PIN:** optional, set to match your phone/tablet app (APRSdroid, WoAD, APRS.fi, RadioMail, etc.)
   - **Low Power / Deep Sleep:** **Disabled** (keep BM78 awake while powered)

4. Select the **DIGMO.TNC COM port** (`115200`), click **Write** to save the configuration into BM78 EEPROM, and wait for confirmation.

5. **Reset or power-cycle the board** to exit bridge mode.

---

## Step 3 — Verify Normal Operation

After reboot, the board automatically boots the BM78 in **`APP` mode** (`115200 8N1` with `RTS/CTS` enabled):

```powershell
..\..\software\utils\bin\windows\digmo.exe bt status
```

- **Standby (advertising):** blue `LED5 (BT)` blinks **slowly** (200 ms ON every 2 s).
- **Connected (SPP or BLE):** blue `LED5 (BT)` stays **solid ON** (flickers quickly during data transfer).
- **Disabled (`digmo set bt=off` + `digmo save`):** `LED5 (BT)` stays **OFF**.

---

## Troubleshooting

| Symptom | Cause / Fix |
|---|---|
| `digmo bt bridge` replies `refused` | `BM78` is absent or failed auto-detect on `PB11`. Check `U1` (`+4V0_BT`) and `U3` soldering. |
| Flash tool / UI Tool times out connecting | Wrong COM port, or another program holds the port open. Confirm `LED5` is blinking fast (100 ms) and baud is `115200`. |
| Bluetooth pairs, but no KISS frames pass | Verify in UI Tool that **Transparent UART** is enabled, **Baud Rate = `115200`**, and **HW Flow Control (`RTS/CTS`) = Enabled**. |
| Stuck in bridge mode | Simply unplug/replug USB-C (or press reset on the WeAct module). |
