# Component input

Component is V4L2 input 1. Notation: [README.md](README.md). The driver
code is in `src/driver/component.c`.

## 1. Input selection

At every selection of component, before the source detection
(`gchd_prepare_input_detection()`), and again at the capture start:

| Step | Block |
|---:|---|
| 1 | Route for HDMI and component ([front-end.md §2](front-end.md#2-route-for-hdmi-and-component-gchd_route_hd)); enable register `02 0E` |
| 2 | Common front-end block ([front-end.md §3](front-end.md#3-common-front-end-block-for-hdmi-and-component-gchd_fe_hd_common)) |
| 3 | Component selection (`gchd_component_select()`, below) |

Component selection, device `0x9C`:

| Step | Operation |
|---:|---|
| 1 | `51 = ED` (input selector) |
| 2 | Enable register: `GCHD_EB_COMPOSITE_MUX` clear, `GCHD_EB_ANALOG_INPUT` and `GCHD_EB_ANALOG_MUX` set |
| 3 | Bank `4C`; read `3F`; bank `CC` |
| 4 | `24 = 0C`; bank `CC`; read `1E` |
| 5 | `21 = C5`; read `AE`; `91 = C8`, `0E = 8C`, `11 = EC` |
| 6 | Read `6B`; `54 = FC`; read `4E`; `71 = 4C`, `04 = CC` |

Without the selection the front end reads `B2` in every status register
after another input.

## 2. Source detection

| Read | With a source | Without a source |
|---|---|---|
| `0x9C:2B`, `2A` (signal flags) | `F8`, `FA` | `B2`, `B2` |
| `0x9C:66/65` (field rate) | `BA95` 60 Hz, `BB75` 50 Hz, `A2F9` 30 Hz, `A13C` 25 Hz | `AD4D` (about `B4xx` after the cable is pulled while capturing) |
| `0x9C:68/67` (timing) | mode, below | keeps the last mode's value |

A source is present when the flags read `F8`/`FA`, `66/65` shows a field
rate and `68/67` a mode (all ± 10):

| `0x9C:68/67` | Mode |
|---|---|
| `BBF4` | 1080p30 |
| `A03D` | 1080i60 |
| `BF59` | 720p60 |
| `A6B7` | 576p50 |
| `9AB9` | 576i50 |
| `A150` | 480p60 |
| `9576` | 480i60 |

The mode, and with it the frame rate, comes from `68/67` alone; `66/65`
only confirms that a field rate is present (60, 50, 30 or 25 Hz). A
timing value not in the table is reported as no signal.

| Source | Status |
|---|---|
| 480i, 480p, 576i, 576p, 720p60, 1080i60, 1080p60 (encoded at 30 frames/s) | Tested |
| 1080p30 | Should work, not tested: same line structure as 1080p60, so the same timing value is expected; the driver then configures what it uses for 1080p60, which is encoded at 30 frames/s anyway |
| 720p50, 1080i50, 1080p50, 1080p25 | Unclear: their timing values are not known. A value outside the table: no signal. The value of the 60 Hz mode with the same lines: the mode is configured with the 60 Hz frame rate (`v_format`, GOP and timing of 60 Hz), whose result is not known. The component tables (§4) depend only on the lines, not the frame rate; the 50 Hz encoder values are those of HDMI, where 720p50, 1080p50 and 1080p25 are tested |
| 720p30, 720p25, 720p24, 1080p24 | Unclear, as the 50 Hz modes above: their timing values are not known, and the driver has no 30, 25 or 24 Hz configuration for 720p, nor a 24 Hz one for 1080p |

## 3. Capture start

After the common capture-start steps ([hardware.md §6](hardware.md#6-capture-start),
`gchd_input_finalize()` with the route of
[front-end.md §2](front-end.md#2-route-for-hdmi-and-component-gchd_route_hd)),
`gchd_configure_component()`:

| Step | Operation |
|---:|---|
| 1 | Audio gain ([front-end.md §6](front-end.md#6-audio-0x94)) |
| 2 | Common front-end block and component selection (§1 steps 2–3) |
| 3 | Mode detection: 10 reads of `66/65` and `68/67`, averaged, repeated until a mode is found (§2) |
| 4 | Configuration (§4) |
| 5 | Encoder setup, SCMD INIT mode `A0`, START ([encoder.md](encoder.md)) |

## 4. Configuration

Device `0x9C` unless noted.

| Step | Operation |
|---:|---|
| 1 | `B2` = `CF` (480, 576 lines) or `CC`; `B5 = CC` |
| 2 | Timing block (table A) |
| 3 | Read `2F`; `10 = 71`; read `30`; `0F = E4`, `12 = C8`; read `28`; `17 = C6`; `12` = `C8` (480, 576 lines) or `CC`; `13 = D8`, `0B = 4C`, `0C = AC`, `0D = 4C`, `1B`–`1D = CC`, `18`–`1A = DC`, `2D = DD`, `2E = DD`, `2F = CE`, `3A = C0`, `3B = C4`; read `39` |
| 4 | Second block (table B) |
| 5 | Parameter window: `B0 = E8`, `B1 = 0C`; then 576i: `AD = CC`, read `8F`, `B0 = F9` twice, `B1 = CC`; 480i: `AD = CC`, read `8F`, `B0 = F9`, `B1 = 4C`; other modes: `AD = C9`, read `8F`, `B0 = E9` |
| 6 | `AB = CC`; back end ([front-end.md §5.3](front-end.md#53-per-mode-table-and-following-block) steps 1–5 with table C); `0F = E4` |
| 7 | `0B`–`0D = 4C`, `08`–`0A = 4C`, `1E = 98`, `1F = C9`; color conversion table ([hdmi.md §5](hdmi.md#5-color-conversion), identity); 480i: `B0 = F9`, `B1 = CC` |
| 8 | Read `8D`, `8A`; final values (table D); `04 = CC`, `E0 = CC` |
| 9 | Wait for the back end (`0x98:F5` = `72`, at most 0.5 s), else settle again; `0F = E4` |

Table A, timing block (in this order):

| Register | 1080i | 1080p | 720p | 576i | 576p | 480i | 480p |
|---|---|---|---|---|---|---|---|
| `03` | `94` | `24` | `94` | `C4` | `D4` | `C4` | `EC` |
| `05` | `F4` | `F4` | `F4` | `C4` | `C4` | `C4` | `C4` |
| `06` | `EC` | `FC` | `EC` | `C4` | `C4` | `C4` | `C4` |
| `07` | `FC` | `AC` | `FC` | `D4` | `D4` | `D4` | `D4` |
| `1E` | `DD` | `CC` | `DD` | `88` | `FF` | `88` | `FF` |
| `1F` | `CD` | `CC` | `CD` | `C8` | `CF` | `C8` | `CF` |
| `01` | `45` | `45` | `AB` | `F9` | `F9` | `F9` | `F9` |
| `02` | `BC` | `BC` | `DC` | `3C` | `3C` | `5C` | `5C` |

Table B, second block (in this order):

| Register | 1080i | 1080p | 720p | 576i | 576p | 480i | 480p |
|---|---|---|---|---|---|---|---|
| `39` | `2C` | `3C` | `2C` | `54` | `54` | `54` | `54` |
| `2C` | `51` | `51` | `51` | `51` | `51` | `51` | `51` |
| `03` | `8C` | `24` | `8C` | `CC` | `8C` | `CC` | `8C` |
| `12` | `C8` | `CC` | `C8` | `C8` | `C8` | `C8` | `C8` |
| `13` | `D8` | `C6` | `D8` | `C2` | `E4` | `D8` | `EC` |
| `17` | `C7` | `C7` | `C7` | `C6` | `C7` | `C7` | `C7` |
| `21` | `C6` | `CB` | `C6` | `C6` | `C6` | `C6` | `C6` |
| `20` | `CC` | `CC` | `CC` | `EC` | `CC` | `EC` | `CC` |
| `40` | `CC` | `CC` | `CC` | `C4` | `CC` | `C4` | `CC` |
| `80` | `CC` | `CC` | `CD` | `CC` | `CC` | `CC` | `CC` |
| `81` | `73` | `73` | `CF` | `4F` | `8F` | `F4` | `F7` |
| `82` | `CB` | `CB` | `C9` | `CE` | `CE` | `CE` | `CE` |
| `83` | `4C` | `4C` | `CC` | `1C` | `1C` | `1C` | `1C` |
| `84` | `DF` | `E4` | `D4` | `D9` | `E7` | `DD` | `EF` |
| `85` | `EE` | `C8` | `CE` | `ED` | `CE` | `EC` | `CD` |
| `86` | `D0` | `F4` | `1C` | `EC` | `8C` | `3C` | `2C` |

Table C, back-end per-mode table (`gchd_setup_subblock()`, device `0x98`,
after a read of `0x98:8B`):

| Register | 1080i | 1080p | 720p | 576i | 576p | 480i | 480p |
|---|---|---|---|---|---|---|---|
| `70` | `C0` | `C0` | `C0` | `D0` | `C0` | `D0` | `C0` |
| `0F` | `88` | `88` | `88` | `88` | `88` | `88` | `88` |
| `90` | `AE` | `7E` | `FE` | `D8` | `28` | `68` | `78` |
| `91` | `C2` | `77` | `BB` | `BF` | `93` | `BF` | `B9` |
| `95` | `DE` | `DE` | `E4` | `9D` | `82` | `AB` | `86` |
| `96` | `0A` | `0A` | `1C` | `1B` | `C2` | `17` | `C4` |
| `97` | `88` | `88` | `88` | `88` | `88` | `88` | `88` |
| `A0` | `8A` | `8C` | `8D` | `8A` | `8D` | `8C` | `81` |
| `A1` | `F8` | `18` | `28` | `D8` | `28` | `F8` | `78` |
| `A2` | `BC` | `77` | `77` | `B2` | `77` | `82` | `77` |
| `A3` | `1A` | `77` | `77` | `59` | `77` | `59` | `77` |

Table D, final values:

| Register | 1080i | 1080p | 720p | 576i | 576p | 480i | 480p |
|---|---|---|---|---|---|---|---|
| `B2` | `CC` | `CC` | `CC` | `CF` | `CF` | `CF` | `CF` |
| `B5` | `CC` | `C4` | `CC` | `C4` | `C4` | `C4` | `C4` |
| `03` | `0C` | `04` | `8C` | `8C` | `84` | `8C` | `84` |

The same `B2`, `B5` and `03` values are stored per mode in the device's
configuration memory ([commands.md §2.1](commands.md#21-configuration-memory-0xaa)).

## 5. While capturing

The mode worker reads `2B`, `2A`, `66/65` and `68/67` every 0.75 s
(`gchd_component_mode_changed()`):

| Result on two reads in a row | Action |
|---|---|
| Another mode in `68/67` | NULL, STOP; the detection configures the new mode (§3 steps 3–5) and starts again |
| Flags not `F8`/`FA` or no field rate in `66/65` (cable out; also briefly at a mode change) | NULL, STOP (with the `debug` parameter, log "input 1: signal lost; detecting again"); the input reports `V4L2_IN_ST_NO_SIGNAL` until the detection finds the source and starts again |

A loss of the stream for 0.5 s is handled as a lost signal. While the
cable is out the front end keeps sending the last picture.

An output size change or an encoder setting change is NULL, STOP, the
encoder fields, SCMD INIT mode `A0`, START, without front-end or back-end
writes.

The device also accepts, at a mode change, the neutral back-end values
([front-end.md §5.4](front-end.md#54-neutral-values-gchd_be_neutral)) and
a ramp on `0x9C:04` before and after the new configuration: the decoded
value (XOR `CC`) rises by `0C` per step, wrapping from `F4` to `00`, for 16
to 22 steps from a different start value each time, with `0x9C:E0 = 6C`,
`8C` after each step (a single `0x9C:04` write with `0x9C:E0 = CC` also
occurs at a restart without a mode change). The driver does not use this,
and the effect of the ramp is not documented.

## 6. Output sizes

| Source | Output sizes (`VIDIOC_ENUM_FRAMESIZES`) |
|---|---|
| 1080i, 1080p30 | source, 1280 × 720, 640 × 480, 480 × 360 |
| 720p, 480i, 480p, 576i, 576p | source, 640 × 480, 480 × 360 |

`VIDIOC_S_FMT` selects one; a size the source does not allow gives the
source size, and the request applies again to a source that allows it.
While no source has been detected since the input was selected, sizes,
bitrate range and frame rate follow the mode detected last. Encoder
values, bitrate and frame rate per output: [encoder.md](encoder.md).
