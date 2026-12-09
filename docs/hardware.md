# Hardware, transport and device lifecycle

Notation: [README.md](README.md).

## 1. Device models

| Model | USB product IDs | Firmware files (idle / encoder) | Encoder |
|---|---|---|---|
| Game Capture HD | `0044`, `004e`, `0051` | `gchd/MB86H57_H58_IDLE` / `gchd/MB86H57_H58_ENC_H` | Fujitsu MB86H57/H58 |
| Game Capture HD (HD-New) | `005d` | `gchd/MB86M01_ASSP_NSEC_IDLE` / `gchd/MB86M01_ASSP_NSEC_ENC_H` | Fujitsu MB86M01 |

The sequences in this documentation are those of the `005d` model. The
other models differ in the SCMD payload length and the mailbox transport
(§2).

## 2. USB transport

| Operation | USB transfer | Payload |
|---|---|---|
| Register read | Control IN, `bmRequestType 0xC0`, `bRequest 0xBC`, `wValue = bank`, `wIndex = register` | 2 or 4 bytes, big-endian |
| Register write | Control OUT, `0x40`, `0xBC`, `wValue = bank`, `wIndex = register` | 2 bytes, big-endian |
| Encoder word write | Control OUT `0x40`, `0xBC`, `wValue = 0x0000`, `wIndex = address` | 16-bit big-endian value |
| Encoder field write | Control OUT `0x40`, `0xBC`, `wValue = 0x0001`, `wIndex = address & ~3` | `VALUE32_BE MASK32_BE` (8 bytes) |
| SCMD | Control OUT `0x40`, `bRequest 0xB8`, `wValue = 0`, `wIndex = 0` | `005d`: `CMD MODE DATA_H DATA_L`; other models: `00 00 CMD MODE DATA_H DATA_L` |
| Mailbox data (`005d`) | Control OUT `0xBC`, `0800:00C0` | Payload padded to an even length with `00` |
| Mailbox command (`005d`) | Control OUT `bRequest 0xB9`, `wValue = 0`, `wIndex = 0` | Write `09 00 PORT<<1 LEN`; read request `09 01 PORT<<1 LEN` |
| Mailbox read data (`005d`) | Control IN `0xBC`, `0800:23BE` | `LEN + 2 + (LEN & 1)` bytes: 2 header bytes, data, pad byte for odd lengths |
| Mailbox (other models) | Control OUT/IN, `bRequest 0xBD`, `wValue = 0`, `wIndex = PORT << 8` | Raw bytes, no padding |
| Interrupt | Interrupt IN `0x83`, 3 bytes (for example `10 00 00`) | Notification only |
| Firmware download | Bulk OUT `0x02` | 32 768-byte chunks (`005d`), 16 384-byte chunks (other models) |
| Video stream | Bulk IN `0x81` | Transport output 1 ([encoder.md §3](encoder.md#3-outputs)) |
| Video stream, scaled outputs | Bulk IN `0x84` | Transport output 2 (640 × 480, 480 × 360) |

### 2.1 Mailbox handshake (`005d`)

| Step | Write | Read |
|---:|---|---|
| 1 | `0800:00C0` ← payload, padded to an even length | `0xB9` ← `09 01 PORT<<1 LEN` |
| 2 | `0xB9` ← `09 00 PORT<<1 LEN` (`LEN` = unpadded length) | Interrupt IN `0x83` |
| 3 | Interrupt IN `0x83` | Read `0800:0016` |
| 4 | Read `0800:0016` (`09 00`) | Poll `0900:001C` until bit 0 is set |
| 5 | Poll `0900:001C` until bit 0 is set | Read `0800:23BE`, `LEN + 2 + (LEN & 1)` bytes; drop the 2 header bytes and the pad byte |
| 6 | Read `0800:23BE`, 2 bytes, value not used | — |
| 7 | Write `0900:0014` ← current enable shadow | — |
| 8 | Poll `0900:001C` until bit 0 is set | — |

A read through the bridge is a write of the request ([commands.md §2](commands.md#2-bridge-transactions-port-0x33)) followed by a read.

### 2.2 Mailbox handshake (other models)

| Operation | Sequence |
|---|---|
| Write | `0xBD` OUT with `wIndex = PORT << 8`; write the enable shadow to `0900:0014`; poll `0900:001C` bit 0 |
| Read | One `0xBD` IN transfer |

### 2.3 Cable detection bits in `0900:001C`

| Bits | Meaning |
|---|---|
| 0 | Mailbox ready |
| 8–9 | Cable type: `00` HDMI, `10` component, `11` composite (S-video reads as composite) |
| 10–11 | Cable presence (non-zero if a cable is detected) |

The driver collects these bits during initialization
(`GCHD_MAIL_READY_DETECT`).

## 3. Enable register

| Register | Driver name | Role |
|---|---|---|
| `0900:0018` | `GCHD_REG_ENABLE` | Enable bits |
| `0900:0014` | `GCHD_REG_ENABLE_SHADOW` | Shadow of the enable state; written after every mailbox write; session-specific value |

| Bit | Mask | Driver name | Use |
|---|---|---|---|
| 1 | `0x0002` | `GCHD_EB_FIRMWARE_PROCESSOR` | Set while the bridge processor runs |
| 2 | `0x0004` | `GCHD_EB_ANALOG_INPUT` | Set for component, composite and S-video |
| 3 | `0x0008` | `GCHD_EB_ENCODER_ENABLE` | Set once the encoder firmware runs |
| 4 | `0x0010` | `GCHD_EB_ENCODER_TRIGGER` | Pulsed once during initialization |
| 8 | `0x0100` | `GCHD_EB_COMPOSITE_MUX` | Set for composite and S-video |
| 9 | `0x0200` | `GCHD_EB_ANALOG_MUX` | Set by the driver for component, composite and S-video |

| Input | `0900:0018` after the input selection |
|---|---|
| HDMI | `00 0A` |
| Component | `02 0E` |
| Composite, S-video | `03 0E` |

To change bits (`gchd_do_enable()`), the shadow is written first with the
changed bits, then the enable register; both are read back. The device
also accepts bit 9 set for HDMI (`02 0A`).

## 4. System commands (SCMD)

### 4.1 Commands

| CMD | Name | MODE / DATA | State afterwards |
|---|---|---|---|
| `01` | IDLE | `00` / `0000` | `0x11` |
| `02` | RESET | mode `00`: firmware already loaded | `0x10` |
| `02` | RESET | mode `01`: last step of shutdown | `0x12` |
| `04` | INIT | mode `00`: leave idle and accept the encoder firmware download | `0x01` |
| `04` | INIT | mode `A0`: leave idle without firmware download | `0x01` |
| `05` | STATE_CHANGE | data `0001` = STOP | `0x01` |
| `05` | STATE_CHANGE | data `0002` = START (encoding, stream output) | `0x02` |
| `05` | STATE_CHANGE | data `0004` = NULL (empty stream) | `0x04` |

On the `005d` model, IDLE, INIT and STATE_CHANGE (except INIT mode `A0`)
are followed by an interrupt on `0x83` and a read of `0800:0014` until its
high byte equals `CMD`: the command was received. Completion is confirmed
separately (§4.3).

### 4.2 State register `0800:2008` (low 5 bits)

| Value | State |
|---|---|
| `0x00` | Power-on, no firmware |
| `0x10` | Idle firmware loaded, IDLE not yet sent |
| `0x11` | Idle |
| `0x01` | Initialized, stopped |
| `0x02` | Encoding |
| `0x04` | Null stream |
| `0x12` | After RESET mode `01` |

### 4.3 Completion handshake

| Step | Operation |
|---:|---|
| 1 | Read `0800:2008` |
| 2 | Read `0900:0074`; bit 2 = state change complete |
| 3 | Read `0900:01B0` (value not used) |
| 4 | Repeat 1–3 until bit 2 of `0900:0074` is set |
| 5 | Read `0800:2008` twice; the second value (low 5 bits) is the new state |
| 6 | Write `0900:0074 = 00 04` (acknowledge) |
| 7 | Write `0900:01B0 = 00 00` |

Rounds repeat until the state equals the target state; START from the
stopped state takes two rounds (`0x01`, then `0x02`). The completion bit can
already be set before a command is sent: the round then completes at once
with the previous state, so the loop ends on the target state, not on the
bit alone.

## 5. Initialization

At the first capture start after the device was connected. The device
itself comes up routed to the HDMI input; the driver then selects the
remembered input (the last one used; HDMI only on first use, see
[the driver's remembered settings](../src/driver/README.md#remembered-settings)).

| Step | Operation |
|---:|---|
| 1 | Read the version: `0800:0094`, `0800:0098` (4 bytes each; `005d`: `"V130"`); if both are zero, `0800:0010/14/18` (other models) |
| 2 | `0900:0000 = 00 00` (effect not documented) |
| 3 | Read `0900:0014` (enable shadow) |
| 4 | Read `0800:2008`. If `0x00`: wait for interrupt `0x83`, poll `0900:0074` bit 2, write `0900:0074 = 00 04` |
| 5a | State `0x00`: download the idle firmware (331 696 bytes on `005d`); `0900:0070 = 00 04` (effect not documented); read `0900:0014`, `0900:0018`, `0000:0010` … `001E` (values not used) |
| 5b | Other state: SCMD RESET mode `00`, wait for `0x10` |
| 6 | SCMD IDLE, wait for `0x11` |
| 7 | Processor status: bridge read `AB A9 0F A4 55` (3 bytes) |
| 8 | Repeat 7. While `33 44 55`: write the enable shadow, set `GCHD_EB_ANALOG_INPUT` as required, set `GCHD_EB_FIRMWARE_PROCESSOR`. On `27 F9 7B`: continue |
| 9 | Encoder defaults (about 170 field and word writes, including the PAT, PMT and SIT tables; both transport outputs enabled) |
| 10 | SCMD INIT mode `00` |
| 11 | Download the encoder firmware (1 500 784 bytes on `005d`) |
| 12 | Read `0000:0010/12/14/16` (values not used) |
| 13 | Encoder status, up to five times: bridge read `AB A9 0F A4 5B`; ready when `(reply & F8F0F0) == 78E040` |
| 14 | Set `GCHD_EB_ENCODER_ENABLE`; repeat step 7 until `27 F9 7B` |
| 15 | Bridge: write `28 28`; read `29 89 5B` (1 byte, `91`); read `DD CE 3F B2` (2 bytes, `DA 67`) (effect not documented) |
| 16 | Set `GCHD_EB_ENCODER_TRIGGER`; bridge read `43 23 84` until it returns `F7`; clear `GCHD_EB_ENCODER_TRIGGER` |
| 17 | Read `0x88:FB` |
| 18 | Register blocks on devices `0x88`, `0x94`, `0x9C`, `0x98` and the bridge (§5.1) |
| 19 | Configuration memory read ([commands.md §2](commands.md#2-bridge-transactions-port-0x33)): 56-byte reads `AB 92 3E B4 XX YY`, then the 8-byte read `AB A2 3E B4 FB 79`; `AA 8D 35`. The content is not used |
| 20 | Repeat step 13 |
| 21 | Encoder setup for the selected mode; audio clock on (`amck_mode = 1`) |
| 22 | SCMD INIT mode `A0` |
| 23 | Input route and configuration: [front-end.md](front-end.md) and the input pages |

### 5.1 Register block after the encoder start

Step 18 (`gchd_post_encoder_prefix()`), in this order. Device `0x9C`
values are sent XOR `CC`, `0x88` and `0x98` XOR `88`, `0x94` as they are
([commands.md §2](commands.md#2-bridge-transactions-port-0x33)); "bank
`CD`" is `0x9C:00 = CD`.

| Step | Device | Operation |
|---:|---|---|
| 1 | `0x88` | `02` = `DC` (S-video selected) or `C9` (other inputs); `14 = D2`, `3C = 6B`; read `FA`, `CA`, `E7`; `03 = 2A`, `05 = 89` |
| 2 | `0x88` | Composite selected: `08 = 9B`, `09 = 7A`; other inputs: `08 = 91`, `09 = A8` |
| 3 | `0x88` | `19 = DE`, `1A = 87`, `1B = 88`, `29 = 8B`, `2D = 8F`, `4C = 89`, `55 = 88`, `6B = AE`, `6C = BE`, `6D = 78`, `6E = A0`, `06 = 08` |
| 4 | `0x88` | Step 1's `02`, `14 = D2`, `3C = 6B` again; read `FA`; `28 = 88` |
| 5 | `0x88` | Composite or S-video selected: the picture settings ([composite.md §9](composite.md#9-picture-settings)); HDMI or component: `10`–`15` = `88 D4 D0 08 08 88` |
| 6 | `0x94` | `47 = F9`, `40 = F3`, `43 = B7`, `4E = B7`, `4F = B7`, `48 = B7`, `49 = B7`, `58 = 77`, `40 = F1`, `4D = F5`, `4A = AF`, `4B = AF`, `5C = B7`, `46 = D7` |
| 7 | `0x9C` | Read `88`; `B7 = CE`, `41 = A3`, `B8 = CC` |
| 8 | `0x9C` | Bank `CD`: `0F = CE`, `16 = FC`, `17`–`19 = CC`, `1A = 9C`; read `15`; `2A = CB` |
| 9 | `0x9C` | Bank `CE`: `08 = CF` |
| 10 | `0x9C` | Bank `CD`: `24` = `8C` (`005d`) or `8D` (other models); `25 = CC`, `30 = 4C`, `31 = CC`, `32 = CC`, `25 = CC`, `26 = CC`, `27 = CC` five times |
| 11 | `0x9C` | Bank `CC`: `B0 = E8`; read `91`; `AE = C8`, `B1 = 0C`, `B2 = CC`, `B3 = CC`, `B4 = 99`; read `8B`; `B4 = 98` |
| 12 | `0x9C` | Bank `CE`: `01 = AD`, `02 = 39`; read `3C`; `03 = CE`, `04 = CD`, `05 = CC`, `06 = C4`, `1C = D6`, `1D`–`1F = CC`; read `1A`; `25 = 6E`; read `3D`; `02 = 39`; read `38`; `07 = C8`, `17 = 0C`, `19 = 33`, `1A = 33`, `1B = 30`, `20 = CC`; read `1E`; `21 = CC`, `22 = EA`, `27 = CC`; read `11`; `2E = 6D` |
| 13 | `0x98` | Read `FA`, `F9`, `F8`, `FE`; `05 = 88`, `04 = B5`, `04 = 95`, `61 = B8`, `09 = 3A`, `0A = 70`, `0B = BF`, `C9`–`D0 = 88` |
| 14 | bridge | `005d` only: read `21 01 72` (1 byte, `F4`); `20 02 63`, `20 03 63`, `20 04 77`, `20 05 73`, `20 06 73`, `20 07 33`, `20 08 31`, `20 09 33`, `20 0A 57`, `20 0B 7B`, `20 0C F7`, `20 0D F7`, `20 0E 73`, `20 0F 73` |
| 15 | bridge | `AA 8F 3B` |

Each bank change on `0x9C` is preceded by a read of `3F`. On `005d` the
values read in this block are the same at every start: `0x88:FB` `6E`;
`0x98:FA`, `F9`, `F8`, `FE` `A4`, `7F`, `78`, `0E`; `0x9C:8B` `E7`, `3D`
`47`, the other `0x9C` reads except `3F` `B2`. The driver does not use them.

Durations measured with the driver: the initialization of a device that
was already running (SCMD RESET instead of the idle firmware) takes about
0.15 s until the encoder firmware is ready; the firmware download takes
about 0.8 s on an xHCI controller and about 6 s on an EHCI controller. A
capture start takes about 2–2.5 s until the first data (source detection
0.6–0.9 s of it), a capture stop about 0.85 s.

## 6. Capture start

| Step | Operation |
|---:|---|
| 1 | Encoder setup for the detected mode: 120 field writes in a fixed order, from the PIDs and `dma_sel_out = 1` to the transport-output fields ([encoder.md](encoder.md)) |
| 2 | Receive transfers queued on bulk IN `0x81` (32–36 × 65 536 bytes) and `0x84` (8 transfers); only the endpoint of the enabled transport output carries data |
| 3 | SCMD INIT mode `A0` |
| 4 | Read `0800:2008` (`0x01`) |
| 5 | SCMD STATE_CHANGE START (`05 00 00 02`); receipt: interrupt and `0800:0014 = 05 00` |
| 6 | Completion handshake (§4.3) until state `0x02` |
| 7 | Transport stream on `0x81` (or `0x84`); the first transfer completes about 0.5 s after START |

At a restart while capturing the driver queues the receive transfers
after step 3; the device also accepts them queued before step 1.

The device fills every receive transfer completely (it never ends one with a
short packet): stream data waits in a transfer until the transfer is full.
The driver queues transfers of 16 KiB instead of 64 KiB (parameter `urb_kb`),
which shortens that wait fourfold (5 ms at 27 Mbit/s, 11 ms at 12 Mbit/s)
for a little more CPU time; the number of transfers queued is as above
([video-output.md §3.6](video-output.md#36-latency-and-buffer-sizes)).

## 7. Capture stop

| Step | Operation |
|---:|---|
| 1 | SCMD STATE_CHANGE NULL (`05 00 00 04`); the receive transfers stay queued, data keeps arriving for about 0.4 s |
| 2 | Completion handshake until state `0x04` (about 0.7 s) |
| 3 | SCMD STATE_CHANGE STOP (`05 00 00 01`); completion handshake until `0x01` (about 0.3 s). The last data (a multiple of 512 bytes, so the transfer is not terminated) stays in a pending transfer |
| 4 | All pending transfers are canceled, `0x81` first, then `0x84`; the partly filled transfer is discarded |

## 8. Shutdown

Between captures the device stays initialized in STOP with the encoder
loaded; the next capture starts with SCMD INIT mode `A0` (no firmware
reload). The shutdown runs only when the driver releases a device that is
still attached (module unload, unbind) and at system shutdown, so that the
next driver load finds the boot state.

| Step | Condition | Operation |
|---:|---|---|
| 1 | State START or NULL | Capture stop (§7) |
| 2 | State not `0x00`, `0x10`, `0x12` | `0x88:06 = 86`; read `0x88:F8`; `0x88:03 = 2F` |
| 3 | | `0900:0000 = 00 00`; read the enable shadow; read `0800:2008` |
| 4 | | Audio clock off (`amck_mode = 0`) |
| 5 | | SCMD INIT mode `A0` |
| 6 | | Clear `GCHD_EB_ENCODER_ENABLE`, `GCHD_EB_ENCODER_TRIGGER`, `GCHD_EB_COMPOSITE_MUX`, `GCHD_EB_ANALOG_MUX` in the shadow; processor status (§5 step 7) |
| 7 | | Clear `GCHD_EB_FIRMWARE_PROCESSOR`; processor status until `33 44 55` |
| 8 | | SCMD IDLE (`0x11`), then SCMD RESET mode `01` (`0x12`) |
