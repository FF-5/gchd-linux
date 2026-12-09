# Input routing and shared sequences

The blocks below are used by more than one input; the input pages link
here. Notation: [README.md](README.md).

## 1. Front end (`0x9C`)

Values of device `0x9C` are sent XOR `CC` (`GCHD_FE_XOR`): `CC` is 0, `33`
is `FF`. Register numbers are sent as they are.

| Register | Values | Use |
|---|---|---|
| `00` | `CC`, `CE`, `CD`, `4C` (banks 0, 2, 1, `0x80`) | Bank select (`GCHD_FE_REG_BANK`). A bank write is usually preceded by a read of `3F`. |
| `51` | see below | Input selector (`GCHD_FE_REG_INPUT_SEL`) |

Input selector values:

| Input | Value | Driver name |
|---|---|---|
| HDMI | `45` | `GCHD_FE_SEL_HDMI` |
| Component | `ED` | `GCHD_FE_SEL_COMPONENT` |
| Composite, S-video, when the input selected before was HDMI | `44` | `GCHD_FE_SEL_ANALOG` |
| Composite, S-video, when the input selected before was component, composite or S-video | `EC` | `GCHD_FE_SEL_ANALOG_ALT` |

Composite and S-video are told apart by the decoder (§4), not by the
selector.

## 2. Route for HDMI and component (`gchd_route_hd()`)

Written at every selection of HDMI or component, before the source
detection, and again at the capture start (`gchd_input_finalize()`, after
SCMD INIT mode `A0`).

| Step | Device | Operation |
|---:|---|---|
| 1 | `0x88` | `06 = 86`; read `F8`; `03 = 2F` |
| 2 | `0x9C` | read `3F`; bank `CC`; `B3 = CC`; read `3F`; bank `CE`; `27 = CC` |
| 3 | enable register | clear `GCHD_EB_COMPOSITE_MUX`; then `GCHD_EB_ANALOG_INPUT` and `GCHD_EB_ANALOG_MUX` set for component, clear for HDMI ([hardware.md §3](hardware.md#3-enable-register)) |

## 3. Common front-end block for HDMI and component (`gchd_fe_hd_common()`)

| Step | Bank | Operation on `0x9C` |
|---:|---|---|
| 1 | `CC` | read `94`; `AB = 4C` |
| 2 | `CE` | `1B = 33` |
| 3 | `CC` | read `88`; `B7 = CE`, `B8 = DC`, `B8 = CC` |
| 4 | `CE` | `07 = 38`, `07 = C8` |
| 5 | `CC` | — |

Each bank change is preceded by a read of `3F`.

## 4. Route for composite and S-video (`gchd_prepare_analog_detection()`)

Written at every selection of composite or S-video, before the source
detection. The decoder keeps its composite or S-video setting while the
device has power; the first steps depend on it (`dec_svideo`).

| Step | Device | Composite, decoder set for composite | Composite, decoder set for S-video | S-video |
|---:|---|---|---|---|
| 1 | `0x88` | read `FD` | read `FD` | read `FD` |
| 2 | `0x88` | — | `02 = C9`, `14 = D2`, `3C = 6B`; 220 ms pause; `28 = 88` | `02 = DC`, `14 = D2`, `28 = 88` |
| 3 | `0x88` | `06 = 08`; read `F8` | — | `06 = 08`; read `F8` |
| 4 | `0x88` | `03 = 28` | `03 = 28` | `03 = 28` |
| 5 | `0x9C` | `B3 = 33`; bank `CE`; `27 = 33`; bank `CC` | same | same |
| 6 | `0x9C` | `51 = 44` or `EC` (§1) | same | same |
| 7 | enable register | set `GCHD_EB_COMPOSITE_MUX`, `GCHD_EB_ANALOG_INPUT`, `GCHD_EB_ANALOG_MUX`, one at a time (`0900:0018`: `02 0E`, `03 0E`, `03 0E`) | same | same |
| 8 | `0x88`, `0x98` | two no-signal polls ([composite.md §3](composite.md#3-source-detection)) | same | same |
| 9 | `0x88` | tuning passes on `10`–`15`: `6F D4 D0 08 08 88`, `6F EA D0 08 08 88`, then the picture settings ([composite.md §9](composite.md#9-picture-settings)) | same | same |
| 10 | `0x94` | audio gain ([commands.md §3](commands.md#device-0x94--audio)) | same | same |

The driver tracks the decoder's setting from its own writes; on the first
composite selection after loading it uses the column "decoder set for
S-video", since the decoder's state is not known then. With the decoder
set for composite, the device also accepts composite without step 2 after
HDMI or component.

## 5. Back end (`0x98`)

Values of device `0x98` are sent XOR `88`.

### 5.1 Retrigger (`gchd_be_retrigger()`)

| Step | Operation |
|---:|---|
| 1 | Read `F5`, `FD`, `FC`, `F3`, `F5` |
| 2 | `0D = C8` |
| 3 | Read `F5` |
| 4 | `0E = P`, then `0E = P` with bit 0 clear; `P = 05 \| (F5 & 10)` (`05`/`04` or `15`/`14`) |

### 5.2 Settle (`gchd_be_retrigger_settle()`)

A retrigger, then `F5` read about every 4 ms until it reads `72` (settled)
or has bit 7 set (`F2`, `E2`), at most 1.5 s. With bit 7 set: a second
retrigger and wait (at most 1 s). Capture starts only after `F5` reads
`72`.

While no analog source is present, `F5` is read with every poll; bit 7 set
causes a retrigger (`gchd_be_poll_status()`). With a 50 Hz source the
decoder locks only after this retrigger.

### 5.3 Per-mode table and following block

Analog inputs (`gchd_analog_backend_table()`):

| Step | Operation |
|---:|---|
| 1 | `04 = 95`; read `8B` |
| 2 | Per-mode table (below) |
| 3 | Read `89`; `72 = 88`, `C0 = 88`, `61 = 98`, `63 = 89`, `64 = 96`, `65 = 88` |
| 4 | Read `FF`; `04 = 8D`, `62 = 91` |
| 5 | Settle (§5.2) |

| Register | NTSC (60 Hz) | PAL (50 Hz) |
|---|---|---|
| `70` | `D0` | `D0` |
| `0F` | `88` | `88` |
| `90` | `01` | `D8` |
| `91` | `BD` | `BF` |
| `92`–`94` | `9A`, `3A`, `E9` | — |
| `95`–`97` | `AB`, `17`, `88` | `9D`, `1B`, `88` |
| `98`–`9F` | `84`, `8A`, `9C`, `8C`, `98`, `93`, `83`, `A9` | — |
| `A0`–`A3` | `8B`, `E8`, `81`, `49` | `8A`, `D8`, `B2`, `59` |

Component uses its own per-mode table with the same frame
([component.md §4](component.md#4-configuration)). HDMI does not use the
back end.

### 5.4 Neutral values (`gchd_be_neutral()`)

Written before an analog mode change that restarts the encoder
([composite.md §6](composite.md#6-mode-changes-while-capturing)):

| Step | Operation |
|---:|---|
| 1 | `04 = 95`; read `8B` |
| 2 | `70 = C8`, `90 = 88`, `91`–`A3 = 77` |
| 3 | Read `6B`; `C0 = 80`, `A2 = 77`; read `58`; `C0 = 77` |
| 4 | §5.3 steps 3–4 |
| 5 | Retrigger (§5.1) |

## 6. Audio (`0x94`)

Analog audio gain, written during the set-up of component, composite and
S-video and alone when the setting changes (`gchd_audio_put()`):

| Register | Value | Use |
|---|---|---|
| `41` | `37` (0 to −12 dB), `57` (above 0 dB, adds 20 dB) | Gain range |
| `4A`, `4B` | code XOR `08`, code = `A7` + 2 per dB of attenuation | Attenuation, left and right |

The driver's default is 0 dB: `41 = 37`, `4A = 4B = AF`.
