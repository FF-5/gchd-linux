# Register and command reference

Notation and the mailbox devices: [README.md](README.md). Transport and
SCMD: [hardware.md](hardware.md). Driver names refer to
`src/driver/gchd_protocol.h`. Encoder fields: [encoder.md](encoder.md).

## 1. Control registers

| Register | Driver name | Access | Use |
|---|---|---|---|
| `0800:0094`, `0098`, `009C` | `GCHD_REG_HDNEW_VERSION0..2` | R, 4 bytes | Version text on `005d` (`"V130"`…); zero on other models |
| `0800:0010`, `0014`, `0018` | `GCHD_REG_HD_VERSION0..2` | R, 4 bytes | Version text on other models |
| `0800:0014` | `GCHD_REG_HDNEW_SCMD_RECEIPT` | R | High byte = last SCMD received (`005d`) |
| `0800:0016` | `GCHD_REG_HDNEW_INT_STATUS` | R | Read after every interrupt; reads `09 00` |
| `0800:00C0` | `GCHD_REG_HDNEW_MAIL_WRITE` | W | Mailbox payload (`005d`) |
| `0800:23BE` | `GCHD_REG_HDNEW_MAIL_READ` | R | Mailbox read data (`005d`) |
| `0800:2008` | `GCHD_REG_SCMD_STATE` | R | SCMD state, low 5 bits |
| `0900:0000` | `GCHD_REG_BANKSEL` | W | Written `0000` at the start of the initialization, before encoder programming and at shutdown; never read, no other value used. The device also accepts it before the status polls, between back-end retriggers and several times in a row. Effect not documented |
| `0900:0014` | `GCHD_REG_ENABLE_SHADOW` | R/W | Enable shadow; session-specific |
| `0900:0018` | `GCHD_REG_ENABLE` | R/W | Enable bits ([hardware.md §3](hardware.md#3-enable-register)) |
| `0900:001C` | `GCHD_REG_MAIL_READY` | R | Bit 0 mailbox ready; bits 8–11 cable type and presence |
| `0900:0070` | `GCHD_REG_POST_IDLE_FW` | W | Written `0004` once, right after the idle firmware download (only when the device starts in state `0x00`); effect not documented |
| `0900:0074` | `GCHD_REG_SCMD_COMPLETE` | R/W | Bit 2: state change complete (sticky), acknowledged by writing `0004`. Reads `0004` or `000C` before the idle firmware, then `011E` (complete) or `011A`; the other bits do not change. Other bits not documented |
| `0900:01B0` | `GCHD_REG_SCMD_COMPLETE_AUX` | R/W | Read in every completion round, written `0000` after the acknowledge. Reads `0000` before the idle firmware, then one of `0010`, `0110`, `0150`, `0152`, `0352`, `03D2`, mostly the same through a session and not related to the input or mode; the `0000` write does not change what is read next. Effect not documented |
| `0000:0010` … `001E` | `GCHD_REG_TC_PROBE_FIRST/LAST` | R | Read after the firmware downloads; values not used. `005d`: `0010`–`0016` read `20 13`, `12 10`, `18 80`, `20 30`, and `0018`–`001E` repeat them |

## 2. Bridge transactions (port `0x33`)

A payload on port `0x33` is a transaction the bridge relays to a device:

| Byte | Write | Read |
|---|---|---|
| 0 | Device address (bit 0 clear) | Device address with bit 0 set |
| 1 | First data byte (usually the register) | Number of bytes to read, XOR K |
| 2… | Further data bytes | Register or memory address |

A read request is followed by a mailbox read of that many bytes. K is the
low nibble of the device address in both nibbles (`0x88`, `0x98`, `0x28` →
`88`; `0x9C`, `0xDC` → `CC`; `0xAA` → `AA`; `0x42` → `22`; `0x20`, `0xA0`
→ `00`). Values of devices `0x88` and `0x98` are sent XOR `88`, of `0x9C`
XOR `CC`.

| Payload | Device | Reply | Use |
|---|---|---|---|
| `89 89 RR` | `0x88` | 1 byte | Register read (`GCHD_DEC_R`) |
| `99 89 RR` | `0x98` | 1 byte | Register read (`GCHD_BE_R`) |
| `99 8A RR` | `0x98` | 2 bytes | 2-byte register read |
| `9D CD RR` | `0x9C` | 1 byte | Register read (`GCHD_FE_R`) |
| `94 RR VV` | `0x94` | — | Register write (`GCHD_AUX_W`) |
| `AB A9 0F A4 55` | `0xAA` | 3 bytes | Processor status: `33 44 55` not running, `27 F9 7B` running |
| `AB A9 0F A4 5B` | `0xAA` | 3 bytes | Encoder status: ready when `(reply & F8F0F0) == 78E040` (for example `78 E0 45`, `7B EC 47`) |
| `AB 92 3E B4 XX YY` | `0xAA` | 56 bytes | Configuration memory read (§2.1) |
| `AB A2 3E B4 FB 79` | `0xAA` | 8 bytes | Last 8 bytes of the configuration memory |
| `AA 8F 3B`, `AA 8D 35` | `0xAA` | — | Written once per initialization, before and after the configuration memory read; no reply; effect not documented |
| `AA B8 29 F6`, `AA B8 29 E7` | `0xAA` | — | Written before and after an EDID read (§2.2), once per initialization, during the input set-up; no reply; effect not documented; not used by the driver |
| `A1 08 XX` | `0xA0` | 8 bytes | EDID read (§2.2); not used by the driver |
| `43 23 84` | `0x42` | 1 byte | Polled while `GCHD_EB_ENCODER_TRIGGER` is set until it returns `F7` |
| `28 28` | `0x28` | — | Once per initialization, after the encoder reports running ([hardware.md §5](hardware.md#5-initialization) step 15); effect not documented |
| `29 89 5B` | `0x28` | 1 byte (`91`) | Right after `28 28`; the reply is always `91`; effect not documented |
| `DD CE 3F B2` | `0xDC` | 2 bytes (`DA 67`) | Right after `29 89 5B`; the reply is always `DA 67`; effect not documented |
| `21 01 72` | `0x20` | 1 byte (`F4`) | `005d` only, once per initialization ([hardware.md §5.1](hardware.md#51-register-block-after-the-encoder-start)); the reply is always `F4`; effect not documented |
| `20 0N VV` | `0x20` | — | `005d` only, right after `21 01 72`, `N = 2…F` with fixed values ([hardware.md §5.1](hardware.md#51-register-block-after-the-encoder-start)); effect not documented |

### 2.1 Configuration memory (`0xAA`)

`AB 92 3E B4 XX YY` reads 56 bytes at address `YYXX` XOR `7603`; the driver
reads the whole 4096 bytes (addresses `000`–`FF7` in 56-byte steps, then
`FF8`–`FFF` with `AB A2 …`, `gchd_post_encoder_sweep()`). The data is sent
XOR a fixed 56-byte pattern. Content:

| Offset | Content |
|---|---|
| `0` | Header `AA 55 02 75 01 45 00 00` |
| `8` | Records: length, type (`E4`, `E6`), mode number, then entries of 4 bytes: mailbox port, bank, register, value |
| after the records | Zero |

The entries hold front-end values per mode, for example `4E 00 B2 03` and
`4E 00 B5 08` (port `0x4E`, bank 0, register `B2`/`B5`, decoded value):
the same per-mode `B2`, `B5` and `03` values the driver writes from its own
tables ([component.md §4](component.md#4-configuration),
[hdmi.md §3](hdmi.md#3-configuration)). The driver does not use the
content.

### 2.2 EDID (`0xA0`)

`A1 08 XX` reads 8 bytes at offset `XX` XOR `73` of device `0xA0`, the
usual EDID address; 32 reads give 256 bytes (data XOR an 8-byte pattern):
an EDID with a CEA-861 extension and the display name "Elgato", presented to
sources on the HDMI input.

## 3. Device registers

### Device `0x9C` — input front end, HDMI receiver

Values XOR `CC`. Shared sequences: [front-end.md](front-end.md).

| Register | Values | Use |
|---|---|---|
| `00` | `CC`, `CE`, `CD`, `4C` | Bank select (banks 0, 2, 1, `0x80`) |
| `51` | `45`, `ED`, `44`, `EC` | Input selector ([front-end.md §1](front-end.md#1-front-end-0x9c)) |
| `B3`, `27` (bank `CC`, `CE`) | `CC` HDMI and component, `33` composite and S-video | Input route |
| `6A` (bank `CC`) | `B1` unlocked, `CD`/`CE` locked | HDMI receiver lock ([hdmi.md §2](hdmi.md#2-source-detection)) |
| `66/65` (bank `CC`) | 16-bit | Field rate measurement; `AD4D` without a signal |
| `64/63` (bank `CC`) | 16-bit | HDMI line measurement |
| `68/67` | 16-bit | Component timing measurement |
| `2B`, `2A` | `F8`, `FA` with a source; `B2`, `B2` without | Component signal flags |
| `34` (bank `CE`) | bit 2 | HDMI RGB source |
| `92`–`AA` (bank `CC`) | 25 bytes | Color conversion table ([hdmi.md §5](hdmi.md#5-color-conversion)) |
| `B0` | `E8` / `E9` | Opens and closes the parameter-table write window |
| `B2`, `B5`, `03` | per mode | Per-mode values (also in the configuration memory, §2.1) |

### Device `0x88` — analog video decoder

Values XOR `88`. Status registers: [composite.md §2](composite.md#2-status-registers).

| Register | Values | Use |
|---|---|---|
| `02` | `C9` composite, `DC` S-video | Composite or S-video path |
| `03` | `2F` HDMI and component, `28` composite and S-video | Input route |
| `06` | `86` HDMI and component, `08` composite and S-video | Input route |
| `07`, `08`, `09` | `8A`, `9B`, `7A` (60 Hz); `9A`, `90`, `A8` (50 Hz) | Apply block ([composite.md §5](composite.md#5-apply-block)) |
| `0A` | `8F`, `98`, `85` | Written once `E7` reports a standard, with the value for that standard ([composite.md §5](composite.md#5-apply-block)); effect not documented |
| `10`–`15` | | Tuning passes and picture settings ([composite.md §9](composite.md#9-picture-settings)) |
| `14` | `D2` | Written with `02` |
| `28` | `88` interlaced, `8A` progressive | Line format |
| `3C` | `6B` | Written with `02 = C9` |

### Device `0x94` — audio

See [front-end.md §6](front-end.md#6-audio-0x94).

### Device `0x98` — video back end

Values XOR `88`. Sequences: [front-end.md §5](front-end.md#5-back-end-0x98).

| Register | Use |
|---|---|
| `70`, `0F`, `90`–`A3` | Per-mode table |
| `72`, `C0`, `61`, `63`, `64`, `65`, `04`, `62` | Block after the per-mode table |
| `0D`, `0E` | Retrigger |
| `04` | Written (`95`, `8D`) around the per-mode table, after a read of `FF` |

| Read | Values | Use |
|---|---|---|
| `F5` | `62`, `72`, `F2`, `E2`, `82` | Status: `72` settled; bit 7 set: retrigger needed; bit 4 is copied into `0E` |
| `FD`, `FC`, `F3` | `6E`, `6E`, `7E` | Read before every retrigger |
| `FF` | `73`, `6B`, `6A` | Read before every `04` write |
| `8B` | `2E`, `6E` | Read after `04 = 95`; session-dependent |
