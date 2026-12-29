# DIGMO.TNC Firmware Algorithm

This document describes the firmware algorithm of **DIGMO.TNC** (STM32G431, `v2.3.0`) across five views: system architecture (hardware, DMA, and FreeRTOS tasks), the 1 ms `modem` task loop, the configurable RX DSP pipeline, the CSMA/HDLC/TX pipeline, and the `io` task with dual USB/Bluetooth KISS, software digipeater, and boot modes.

---

## 1. System Architecture (Hardware, DMA, and FreeRTOS)

The audio stream is clocked by `TIM6` at 48 kHz. Both `ADC1` and `DAC3` run on circular DMA with 48-sample half-buffers (**1 ms** per half). Firmware execution is split across two static FreeRTOS tasks (`modem` at `osPriorityHigh` and `io` at `osPriorityNormal`), supervised by `IWDG` from the `Idle` hook.

![System Architecture](images/algorithm-01-architecture.svg)

<details>
<summary>Mermaid source</summary>

```mermaid
flowchart LR
    subgraph HW["Hardware & DMA (48 kHz, 48-sample halves = 1 ms)"]
        RADIO_RX["Radio RX audio (PA0)"] --> OPAMP2["OPAMP2 PGA\n(-1..-31 gain)"]
        OPAMP2 --> ADC["ADC1 + DMA\n(2 x 48 uint16)"]
        TIM6["TIM6 TRGO\n(48 kHz)"] -.-> ADC
        TIM6 -.-> DAC["DAC3 + DMA\n(2 x 48 uint16)"]
        DAC --> OPAMP1["OPAMP1\nfollower"]
        OPAMP1 --> RADIO_TX["Radio TX audio (PA2)"]
        OPAMP1 -. "Internal loopback" .-> ADC
        PTT_PIN["PTT (Simplex / Multiplex)\n& LEDs (TX, DCD, ERR)"]
    end

    subgraph MODEM["modem task (osPriorityHigh, 1 ms cadence)"]
        MT_WAIT["Wait ADC DMA IRQ"] --> MT_RX["RX: adc_conv →\nmodem_rx (1200 or 300)"]
        MT_RX --> MT_OPS["Service ops:\nlevel / twist / auto_gain"]
        MT_OPS --> MT_TX["TX: loopback /\nmodem_tx → dac_conv"]
        MT_TX --> MT_WD["Check in\nWD_MODEM"]
    end

    subgraph IPC["Queues & Shared State"]
        RX_Q["rx_q + rx_pool\n(8 slots)"]
        TX_Q["tx_q + tx_pool\n(4 slots)"]
        OP_Q["op_q (4)\nio → modem"]
        RES_Q["res_q (4)\nmodem → io"]
        CFG["Shared settings\n(dec.params, shared_hw)"]
    end

    subgraph IO["io task (osPriorityNormal, 10 ms tick)"]
        IO_RX["Drain rx_q →\ndigipeater + host_fifo"]
        IO_USB["USB CDC ↔\nkiss_dec / kiss_link"]
        IO_HW["kiss_hw: SetHardware,\nstats, bootloader"]
        IO_DIGI["Digipeater\n(digi_enable + digi_call)"]
        IO_WD["Check in\nWD_IO"]
    end

    subgraph IDLE["Idle Hook + IWDG"]
        IWDG["HAL_IWDG_Refresh\n(requires WD_MODEM & WD_IO)"]
    end

    ADC -- "TaskNotify (HT/TC)" --> MT_WAIT
    MT_TX --> DAC
    MT_TX --> PTT_PIN
    MT_RX --> RX_Q --> IO_RX
    IO_RX --> IO_DIGI --> TX_Q
    IO_RX --> IO_USB
    IO_USB --> TX_Q --> MT_TX
    IO_HW --> OP_Q --> MT_OPS
    MT_OPS --> RES_Q --> IO_HW
    IO_HW --> CFG -.-> MT_TX
    IO_USB <--> PC["Host PC over USB CDC\n(KISS / digmo)"]
    MT_WD -.-> IWDG
    IO_WD -.-> IWDG
```

</details>

---

## 2. 1 ms Audio Block Loop (`modem_task_run`)

At startup, the `modem` task enables the DWT cycle counter, initializes RX and TX DSP chains, calibrates `OPAMP1`, `OPAMP2`, and `ADC1`, and starts `TIM6`. Each ADC DMA half/complete interrupt wakes the task to process one 48-sample block.

![1 ms Modem Loop](images/algorithm-02-modem-loop.svg)

<details>
<summary>Mermaid source</summary>

```mermaid
flowchart TD
    START(["Start modem_task_run\n(init DWT, RX, TX, calibrate OPAMP/ADC, start TIM6)"]) --> WAIT["ulTaskNotifyTake (10 ms timeout)"]
    WAIT -- "Timeout (DMA stalled)" --> WAIT
    WAIT -- "Wake-up" --> SEQ["Read audio_io_block_seq;\nn = seq - last_seq"]
    SEQ --> CHECK_N{"n == 0?"}
    CHECK_N -- "Yes (stale wake-up)" --> WAIT
    CHECK_N -- "No" --> UNDERRUN{"n > 1 and PTT on?"}
    UNDERRUN -- "Yes" --> INC_UR["tx_underruns += n − 1"]
    UNDERRUN -- "No" --> SAVE["try_save: deferred Flash write\n(only when RX, TX, and queues are idle)"]
    INC_UR --> SAVE
    SAVE --> ONTIME{"n == 1 (on time)?"}
    ONTIME -- "Yes" --> RECOV["audio_io_dac_recover +\nswitch_loopback_path (if pending)"]
    ONTIME -- "No" --> APPLY["apply_hw: PGA, input_twist,\noutput_gain/twist, PTT, passall"]
    RECOV --> APPLY
    APPLY --> ADCCONV["adc_conv_block:\n48 x uint16 → int16, peak & clipping"]
    ADCCONV --> RXPROC["modem_rx_process:\nconfigured 1200 or 300 baud DSP"]
    RXPROC --> RUNOPS["run_ops:\nlevel_meter, twist_meter, auto_gain"]
    RUNOPS --> TXBLK["transmit_block:\nop_q → loopback → modem_tx → dac_conv → PTT & LEDs"]
    TXBLK --> RETRY["retry_results:\nresend queued replies to res_q"]
    RETRY --> STATS["DWT stage profiling, load_stats,\nwd_checkin(WD_MODEM)"]
    STATS --> SLOW{"Every 1000th block (1 s)?"}
    SLOW -- "Yes" --> UPD["update_slow_stats\n(peaks, duplicates, task stacks)"]
    SLOW -- "No" --> BEHIND{"audio_io_block_seq != seq\n(falling behind)?"}
    UPD --> BEHIND
    BEHIND -- "Yes" --> YIELD["vTaskDelay(1 tick)\nkeep io & Idle watchdog alive"]
    BEHIND -- "No" --> WAIT
    YIELD --> WAIT
```

</details>

---

## 3. Receive DSP Pipeline (`modem_rx` — Single Configured Speed: 1200 or 300 Baud)

Only the configured speed (`digmo set modem=1200|300`, default 1200 baud) runs on the 48 kHz input stream; the 1200 and 300 baud chains share memory via a `union` and 3 shared HDLC channel slots. All decoded frames go to the host on **KISS port 0** (ports 1–15 are ignored), while per-speed statistics counters (`rx_good_1200` / `rx_good_300`) are preserved. Switching speed at runtime takes effect automatically when the modem is idle.

![Receive DSP Pipeline](images/algorithm-03-rx-dsp.svg)

<details>
<summary>Mermaid source</summary>

```mermaid
flowchart TD
    IN(["Input block: 48 int16 samples @ 48 kHz"]) --> MODE{"Configured speed\n(modem=1200|300)"}
    MODE -- "1200 baud" --> SPLIT1200["1200 baud path\n(Bell 202: 1200 / 2200 Hz)"]
    MODE -- "300 baud" --> SPLIT300["300 baud path\n(HF: 1600 / 1800 Hz, raw input)"]

    subgraph P1200["1200 baud DSP path (48 kHz)"]
        BPF["bpf_fir: 201-tap BPF (800-2600 Hz)\nsymmetric SHADD16 + SMLALD, coefs in Flash"]
        D1200["afsk_demod[0]: 30 Hz HPF → I/Q NCO 1200/2200\n→ 40-sample window (1 bit) → per-tone AGC"]
        S1200["3 slicers with twist offsets {0, -2, +2} dB (+ input_twist):\nDPLL → NRZI → DCD (8/12-bit windows)"]
        H1200["3 x hdlc_rx decoders:\nbit-unstuffing + running CRC-16"]
        BPF --> D1200 --> S1200 --> H1200
    end

    subgraph P300["300 baud DSP path (48 kHz → 12 kHz)"]
        DECIM["decim4: 33-tap FIR (6 kHz cutoff, 3.25 MAC/sample)\nemits 1 sample per 4 inputs"]
        D300["3 x afsk_demod[1..3] at {-35, 0, +35} Hz:\n30 Hz HPF → 60-sample window (1.5 bits) → valley-sub"]
        S300["1 slicer per demod:\nDPLL → NRZI → DCD"]
        H300["3 x hdlc_rx decoders:\nbit-unstuffing + running CRC-16"]
        DECIM --> D300 --> S300 --> H300
    end

    SPLIT1200 --> BPF
    SPLIT300 --> DECIM

    H1200 --> ONHDLC{"on_hdlc_frame:\nFCS valid?"}
    H300 --> ONHDLC

    ONHDLC -- "Yes (fcs_ok)" --> CANCEL_BAD["Cancel held bad frames on\nsibling channels of same speed"]
    CANCEL_BAD --> DUPE{"seen_recently:\nin recent[8] within air-time window?"}
    DUPE -- "Yes" --> DROP_DUP["duplicates++, drop"]
    DUPE -- "No" --> REPORT_OK["Record in recent[8] →\non_frame(ok)"]

    ONHDLC -- "No (bad FCS)" --> HAS_DCD{"Slicer DCD active?"}
    HAS_DCD -- "No (noise)" --> DROP_BAD["dropped++, drop"]
    HAS_DCD -- "Yes" --> TWIN{"Good twin closed on sibling\nchannel within 1 bit?"}
    TWIN -- "Yes" --> DROP_BAD
    TWIN -- "No" --> HOLD["Hold bad frame for 1 bit\n(pending_mask)"]
    HOLD --> FLUSH["flush_pending (after 1 bit):\n1200 dedupes copies within 8 bits → on_frame(bad)"]

    REPORT_OK --> ONFRAME["modem_task::on_frame"]
    FLUSH --> ONFRAME

    ONFRAME --> LB_CHK{"Loopback active?"}
    LB_CHK -- "Yes" --> LB_CONSUME["Consume in loopback_on_frame"]
    LB_CHK -- "No" --> MUTE_CHK{"modem_tx_rx_muted\n(TX or < 100 ms post-PTT)?"}
    MUTE_CHK -- "Yes" --> DROP_ECHO["Own TX / echo:\nrx_during_tx++, drop"]
    MUTE_CHK -- "No" --> PASS_CHK{"fcs_ok or PASSALL enabled?"}
    PASS_CHK -- "Yes" --> POST_RX["io_task_post_frame → rx_q\n(always KISS port 0)"]
    PASS_CHK -- "No" --> STATS_ONLY["rx_bad++ & blink ERROR LED"]
```

</details>

---

## 4. Transmit Pipeline (`modem_tx`, CSMA, Streaming HDLC, and AFSK)

Called once per 1 ms block. Implements p-persistent CSMA channel access, streaming HDLC encoding in 32-byte chunks, multi-frame bursts up to 18 s on the same port, continuous-phase AFSK modulation via sine LUT, a 20 s PTT safety timeout, 10 ms PTT hang time, and 100 ms post-TX receive muting.

![Transmit Pipeline](images/algorithm-04-tx-pipeline.svg)

<details>
<summary>Mermaid source</summary>

```mermaid
flowchart TD
    IDLE(["ST_IDLE: waiting"]) --> TONE_REQ{"Test tone command\n(Mark / Space / Alt)?"}
    TONE_REQ -- "Yes (no active frame burst)" --> KEY_TONE["PTT ON → SEG_TONE\n(up to 15 s or STOP)"]
    TONE_REQ -- "No" --> PEEK{"Frame in tx_q\n(or loopback test)?"}
    PEEK -- "No" --> SILENCE["Fill block with zeros (silence)"]
    PEEK -- "Yes" --> ACCESS["ST_ACCESS: p-persistent CSMA\n(csma_block)"]

    ACCESS --> FD{"full_duplex?"}
    FD -- "Yes" --> KEY_DATA["ST_KEYED: PTT ON\n(silent in loopback)"]
    FD -- "No" --> BUSY{"DCD active or\nrx_muted (< 100 ms)?"}
    BUSY -- "Yes" --> WAIT_CLR["Reset slot timer, wait for clear channel"]
    BUSY -- "No" --> SLOT{"Waiting SlotTime?"}
    SLOT -- "Yes" --> DEC_SLOT["Decrement slot timer by 1 ms"]
    SLOT -- "No" --> DRAW{"Random r (0..255) <= P (persist)?"}
    DRAW -- "No" --> SET_SLOT["deferrals++, wait SlotTime x 10 ms"]
    DRAW -- "Yes" --> KEY_DATA

    KEY_DATA --> SEG_L["SEG_LEAD:\nemit 0x7E flags for TXDELAY"]
    SEG_L --> SEG_F["SEG_FRAME: streaming hdlc_tx_stream\n(32-byte chunks: 0x7E + bit-stuffing + CRC-16 + 0x7E)"]
    SEG_F --> POP["Release tx_q slot once last\ndata byte is encoded"]
    POP --> MORE{"Another frame queued\nand burst <= 18 s?"}
    MORE -- "Yes" --> SEG_F
    MORE -- "No" --> SEG_T["SEG_TAIL:\nemit TXtail flags"]
    SEG_T --> RELEASE

    KEY_TONE --> MOD["afsk_mod_fill: NRZI + continuous-phase NCO\n(sine LUT) + output_gain & output_twist"]
    SEG_L -.-> MOD
    SEG_F -.-> MOD
    SEG_T -.-> MOD
    MOD --> TIMEOUT{"PTT keyed >= 20 s?"}
    TIMEOUT -- "Yes" --> ERR_TO["PTT timeout: timeouts++, ERROR LED\n→ force release"]
    TIMEOUT -- "No" --> DACOUT["dac_conv_block: int16 → 12-bit clipped\n→ DAC3 DMA half buffer"]
    ERR_TO --> RELEASE

    RELEASE["ST_RELEASE: finish playing last DAC half\n+ hold PTT 10 ms (PTT_HANG)"] --> PTT_OFF["PTT OFF, start RX_MUTE = 100 ms"]
    PTT_OFF --> IDLE
```

</details>

---

## 5. `io` Task, Boot Modes, and Standalone Digipeater

On reset, the bootloader decides whether to stay in USB DFU-like update mode or boot the application. In the application, `io_task_init` checks crash-loop recovery (`safe_mode`), loads settings from Flash, probes the optional `BM78` on `PB11` (if unpopulated, Bluetooth is skipped and the modem operates normally over USB-C), and checks the software `digi_enable` flag and stored `digi_call`.

![IO Task and Digipeater](images/algorithm-05-io-digipeater.svg)

<details>
<summary>Mermaid source</summary>

```mermaid
flowchart TD
    BOOT(["MCU Reset"]) --> BL{"Bootloader requested?\n(button / C7 cmd / invalid app)"}
    BL -- "Yes" --> BL_MODE["USB Bootloader mode\n(boot_server: receive & flash image)"]
    BL -- "No" --> SAFE{"Crash loop detected\n(safe_mode)?"}
    SAFE -- "Yes" --> SAFE_MODE["Safe mode: modem task disabled,\nUSB diagnostics & bootloader only"]
    SAFE -- "No" --> INIT_IO["Load settings from Flash,\nprobe BM78, check digi_enable & digi_call"]

    INIT_IO --> DIGI_CHK{"digi_enable AND\ndigi_call set?"}
    DIGI_CHK -- "Yes" --> MODE_DIGI["Standalone digipeater active\n(data frames ignored; SetHardware allowed)"]
    DIGI_CHK -- "No" --> MODE_TNC["Normal USB + BT KISS TNC mode\n(digi_enable without callsign blinks ERROR every 2 s)"]

    MODE_DIGI --> LOOP["Main io_task loop\n(wake on Notify or 10 ms tick)"]
    MODE_TNC --> LOOP

    subgraph IOLOOP["io_task iteration"]
        L1["1. Check USB re-enumeration & TX completion"]
        L2["2. Read USB CDC RX: if digipeater → discard,\nelse → kiss_dec (frames → tx_q, cmds → kiss_hw / op_q)"]
        L3["3. drain_results: move modem replies from res_q\n(level, twist, adjust, save, loopback) into kiss_reply"]
        L4["4. take_rx_frames: pop received frames from rx_q"]
        L5{"Digipeater active?"}
        L6["digi_offer (port 0, active speed, fcs_ok, UI 0x03 / PID 0xF0, not MYCALL):\nMYCALL → H=1 or WIDE1-1 → MYCALL*; 30 s dupe table (32 slots) → tx_q"]
        L7["5. Enqueue into host_fifo; send_frames:\nflush kiss_reply, then kiss_encode host_fifo → USB CDC"]
        L8["6. Every 10 ms: ind_tick, wd_checkin(WD_IO), heartbeat LED;\nafter DIAG_STABLE_MS mark stable boot"]
        L9["7. If bootloader requested (C7) and 100 ms elapsed\n→ software reset into bootloader"]

        L1 --> L2 --> L3 --> L4 --> L5
        L5 -- "Yes" --> L6 --> L7
        L5 -- "No" --> L7
        L7 --> L8 --> L9
    end

    LOOP --> L1
    L9 --> LOOP
```

</details>
