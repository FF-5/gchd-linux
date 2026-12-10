# HDMI input

HDMI is V4L2 input 0. Notation: [README.md](README.md). The driver code is
in `src/driver/hdmi.c`. HDMI does not use the video back end (`0x98`).

## 1. Input selection

At every selection of HDMI, before the source detection
(`gchd_prepare_input_detection()`):

| Step | Block |
|---:|---|
| 1 | Route for HDMI and component ([front-end.md §2](front-end.md#2-route-for-hdmi-and-component-gchd_route_hd)); enable register `00 0A` |
| 2 | Receiver setup (`gchd_hdmi_rx_setup()`, below) |

The capture start repeats the receiver setup after its SCMD INIT mode
`A0` (`gchd_input_finalize()`).

Receiver setup, device `0x9C`:

| Step | Bank | Operation |
|---:|---|---|
| 1 | | Common front-end block ([front-end.md §3](front-end.md#3-common-front-end-block-for-hdmi-and-component-gchd_fe_hd_common)) |
| 2 | `CC` | `51 = 45` (input selector); read `88`; `B7 = CC`; enable register written back |
| 3 | `CE` | Read `3E`; `01 = AD`; read `3B`; `04 = CD`, `06 = C4`; read `36`; `09 = E4` |
| 4 | `CC` | Read `6B`; `54 = EC`; read `93`; `AC = 4C` |
| 5 | `4C`, then `CC` | Read `F1`; `CE = 4C`; read `F0`; `CF = CE` |
| 6 | `CC` | Read `6A` |
| 7 | `CC` | Parameter window with the BT.601 RGB table (§5) |

The device also accepts the source detection (§2) right after step 5,
without step 6 and the window.

## 2. Source detection

| Step | Operation |
|---:|---|
| 1 | Bank `CC`, read `0x9C:6A`: the receiver lock. `B1` until the receiver has locked to a source, then `CD` (`CE` for 480p) |
| 2 | High nibble not `C`: no signal. The timing registers keep the last HDMI source's values while unlocked |
| 3 | Locked: timing measurement (§3 step 2) |

## 3. Configuration

`gchd_configure_hdmi()`, after the common capture-start steps
([hardware.md §6](hardware.md#6-capture-start)):

| Step | Operation |
|---:|---|
| 1 | Receiver setup (§1), once after the selection and once after each capture start's SCMD INIT |
| 2 | Read `94`; `AB = 4C`. Timing measurement, 10 reads averaged, repeated until a mode is recognized: bank `CC`, `66/65` (field rate), `64/63` (lines); bank `CE`, `34` (bit 2: RGB source) |
| 3 | Bank `CC`; `B2`/`B5`: 1080 at 50 or 60 Hz `C4`/`D0`; other HD `CC`/`CC`; standard definition `CF`/`CC` |
| 4 | Status reads (below) |
| 5 | First configuration after the receiver setup, below 1080 lines: read `20`; `1F = DC`; read `29`; `1F = CC`; read `3B`; `04 = CF`, `04 = CD` |
| 6 | Bank `CC`; `40 = CC`; bank `CD`: read `3E`, `0B`; bank `CC` |
| 7 | Parameter window (§5) with the table of the source's standard (BT.601 for standard definition, BT.709 for HD); `AB = CC` |
| 8 | Bank `CE`: read `6A`, `A7`, `69`; bank `CC`; one timing measurement; status reads |
| 9 | Bank `CC`; color conversion table of the source (§5), outside the window |
| 10 | Read `8D`, `8A`; `B2` = `CC` (HD) or `CF` (standard definition); `B5 = C4` |
| 11 | Encoder setup, SCMD INIT mode `A0`, START ([encoder.md](encoder.md)) |

Status reads (`gchd_hdmi_status()`): bank `CD`, read `3E`, `0B`; bank `CE`,
read `34`, `33`, `31`, `31`; `1B = 30`; read `2B`, `77`, `74`, `76`.

Modes (± 10):

| `0x9C:64/63` | Lines |
|---|---|
| `B6D7` | 1080, progressive |
| `B081` | 1080, interlaced |
| `B05C` | 720 |
| `B0B5`–`B0CD` | 480 (576 at 50 Hz) |

| `0x9C:66/65` | Field rate |
|---|---|
| `BA95` | 60 Hz |
| `BB75` | 50 Hz |
| `A2F9` | 30 Hz |
| `A13C` | 25 Hz |
| `AD4D` | no signal |

A field rate not in the table is taken as 60 Hz. The lines and the field
rate together give the mode, its size and its frame rate.

| Source | Status |
|---|---|
| 480p, 576p, 720p60, 720p50, 1080p60, 1080p50, 1080p30, 1080p25 | Tested |
| 1080i60, 1080i50 | Not tested |
| 480i, 576i | Not tested: whether the device reports a line value in the table is not known; a value outside it is reported as no signal |
| 720p30, 720p25 | Not tested, probably not working: recognized as 720 lines at 30 or 25 Hz, but the encoder setup for 720p at the source size uses the timing of 60 or 50 frames per second; the frame rate of the stream is then not the source's |
| 24 Hz sources (720p24, 1080p24) | Not tested, not working as such: the field rate is not in the table, so the source is configured at 60 Hz |

## 4. While capturing

The mode worker reads `6A`, `64/63` and `66/65` (bank `CC`) every 0.75 s
(`gchd_hdmi_mode_changed()`):

| Result on two reads in a row | Action |
|---|---|
| Another mode (lines, interlacing or field rate) | NULL, STOP; configuration (§3 steps 2–11) |
| `6A` high nibble not `C`, or no mode recognized | Signal lost: as on component ([component.md §5](component.md#5-while-capturing)) |

With the source unplugged the encoder goes on sending pictures and the
timing registers keep their values; only `6A` shows the loss.

An output size change or an encoder setting change is NULL, STOP, the
encoder fields, SCMD INIT mode `A0`, START, without receiver writes. Output
sizes are those of component ([component.md §6](component.md#6-output-sizes));
encoder values per output: [encoder.md](encoder.md). A change of the
"HDMI Color Range" control rewrites the color conversion table without an
encoder restart.

## 5. Color conversion

`0x9C:92`–`AA` (bank `CC`, 25 bytes, values decoded):

| Bytes | Content |
|---|---|
| `92` | Header: `66` YCbCr source, `40` RGB Standard, `55` RGB Expanded |
| `93`–`A4` | 3 × 3 matrix, 16-bit big-endian words, 15-bit two's complement, 4096 = 1.0; word `in × 3 + out`, output channels Cr, Y, Cb |
| `A5`–`AA` | Offsets Cr, Y, Cb (value × 64): Cr and Cb `2000` (128), Y `0401` (16) |

Parameter window (`gchd_hdmi_csc_window()`): `B0 = E8`, `B1 = 0C`, the table
with Y offset `0400`, `AD = C9`, read `8F`, `B0 = E9`. Outside the window
(read `3F`, bank `CC`) the Y offset is `0401`.

| Source | Header | Coefficients (words 0–8) |
|---|---|---|
| YCbCr (component, HDMI YCbCr) | `66` | identity |
| HDMI RGB, BT.601, Standard | `40` | 1798 1053 −606 / −1507 2064 −1192 / −291 401 1798 |
| HDMI RGB, BT.601, Expanded | `55` | 2093 1225 −705 / −1753 2404 −1389 / −340 467 2093 |
| HDMI RGB, BT.709, Standard | `40` | 1798 750 −414 / −1634 2515 −1384 / −164 254 1798 |
| HDMI RGB, BT.709, Expanded | `55` | 2093 872 −479 / −1900 2928 −1613 / −192 294 2093 |

"Expanded" scales the coefficients by 255/219; the control "HDMI Color
Range" (`hdmi_range`) selects Standard or Expanded.

Picture settings of HDMI and component are applied to this table
(`gchd_csc_picture()`); each change rewrites it while capturing. With the
setting −100 … +100 mapped to v = 0 … 255 (128 at 0):

| Setting | Effect on the table |
|---|---|
| Contrast | Y output × v · 32 / 4096 |
| Saturation | Cr and Cb outputs × v · 32 / 4096 |
| Hue | Rotates Cr/Cb by θ = hue × 123 / 180 half-degrees (±61.5° at ±180): Cr→Cr and Cb→Cb cos θ, Cr→Cb −sin θ, Cb→Cr +sin θ |
| Brightness | Y offset 16 + (v − 128) × 5 / 4 (9 bits, two's complement, bits 14–6 of the offset word) |

Composite and S-video use the decoder's registers instead
([composite.md §9](composite.md#9-picture-settings)).
