# Encoder

The H.264 encoder (Fujitsu MB86H57/H58 or MB86M01) is programmed with field
and word writes ([hardware.md §2](hardware.md#2-usb-transport)) before every
capture start (`gchd_transcoder_write_start()`, 120 field writes in a fixed
order) and once with defaults during initialization. Notation:
[README.md](README.md).

## 1. Fields

Field names are defined in `src/driver/gchd_transcoder_fields.h` as
`GCHD_TC_<FIELD>`. A field is written as (address, least significant bit,
width, value); a field whose address has bit 1 clear lives in the upper 16
bits of the 32-bit word at `address & ~3`. Fields ending in `_bl` (and
`_ts_out2`) belong to the second stream.

| Field | Address / lsb / bits | Values |
|---|---|---|
| `v_format` | `1502 / 0 / 8` | Source mode (§2) |
| `v_ip_format` | `1512 / 8 / 7` | `0` interlaced, `2` progressive |
| `v_in_source_type` | `1504 / 8 / 3` | `0` HD source, `3` standard-definition source, `2` stretched standard definition |
| `tfrff` | `1504 / 0 / 2` | `2` |
| `v_hsize_out`, `v_vsize_out` | `152C`, `152E` | Output size |
| `v_bitrate`, `v_max_bitrate`, `v_ave_bitrate`, `v_min_bitrate` | `1532`, `1534`, `1536`, `1538` | kbit/s (§4) |
| `v_rate_mode`, `v_max_cpb_delay` | — | CBR `0`, `3`; VBR `1`, `10` |
| `v_gop_struct`, `v_gop_size` | `1518 / 0 / 8`, `1518 / 8 / 8` | `3` (B-frames); GOP length (§3) |
| `v_h264_profile`, `v_h264_level` | — | `1` (High); level (§3) |
| `v_vinpelclk` | — | `1` HDMI and 50 Hz sources, else `0` |
| `time_scale_l`, `num_units_in_tick` | — | Stream timing (§5); `0` = none |
| `colour_primaries`, `matrix_coefficients` | — | `1` BT.709 (HD sources), `6` SMPTE 170M (standard definition) |
| `v_pid_out`, `a_pid_out`, `pmt_pid_out`, `pcr_pid_out`, `sit_pid_out` | `1126`, `1128`, `112C`, `112E`, `1134` | TS PIDs ([video-output.md](video-output.md)) |
| `system_rate` | `1104` | Transport stream rate, kbit/s (§4) |
| `auto_null` | `1102 / 0 / 2` | `2` |
| `a_mode`, `a_bitrate` | `100C / 12 / 4`, `1A04` | `3` = MPEG-1 Layer II; 320 kbit/s |
| `amck_mode` | `1A08 / 3 / 1` | Audio clock enable |
| PAT, PMT, SIT tables | word writes from `1144`, `1174`, `1010` | Second stream: `1284`, `12B4`, `1370` |

### 1.1 PSI tables

The tables are written without their CRC; the encoder adds it. The same
tables go to both streams.

| Table | Bytes (hex) |
|---|---|
| PAT | `00 B0 11 00 00 C1 00 00 00 01 E1 10 00 00 E0 1F`: program 1 → PMT PID `0x0110`, network PID `0x001F` |
| PMT | `02 B0 37 00 01 C1 00 00 E1 00 F0 0C 05 04 48 44 4D 56 88 04 0F FF FC FC 1B F0 11 F0 14 05 08 48 44 4D 56 FF 1B 44 3F 28 04 64 00 28 3F 2A 02 7E FF 03 E1 0F F0 00`: PCR PID `0x0100`; program descriptors: registration `HDMV`, descriptor `0x88`; H.264 (type `0x1B`) on PID `0x1011` with a registration descriptor `HDMV` (8 bytes), an AVC descriptor (profile `0x64`, level `0x28`) and an AVC timing and HRD descriptor (`0x2A`); MPEG-1 audio (type `0x03`) on PID `0x010F` |
| SIT | `7F F0 0B FF FF C1 00 00 F0 00` |

The full ordered list of the encoder's default writes and of the 120
field writes at every capture start is in `src/driver/transcoder.c`
(`gchd_transcoder_defaults()`, `gchd_transcoder_write_start()`); the
fields that depend on the source, output and settings are in §2–§5.

## 2. Source mode

| Source | `v_format` (60 Hz / 50 Hz) | `v_in_source_type` | Color |
|---|---|---|---|
| 480i, 576i; 240p, 288p (composite, S-video) | `4` / `5` | `3` (`2` with "Stretch SD Input") | `6` |
| 480i, 576i (component) | `4` / `5` | `3` | `6` |
| 480p, 576p | `8` / `9` | `3` | `6` |
| 720p | `2` / `3` | `0` | `1` |
| 1080i | `0` / `1` | `0` | `1` |
| 1080p | `32` / `33` | `0` | `1` |

The source mode stays the same for every output size. `v_ip_format` is `0`
for an interlaced source at its own size (also 240p and 288p, carried as
one picture per field) and `2` otherwise.

"Stretch SD Input" keeps the picture size; the stream's sample aspect ratio
becomes 40:33 instead of 10:11 at 720 × 480 and 16:11 instead of 12:11 at
720 × 576 (display aspect 16:9 instead of 4:3).

## 3. Outputs

| Output | Sources | Transport output | GOP (60 / 50 Hz) | Level |
|---|---|---|---|---|
| Source size, analog | composite, S-video | 1 | 14 / 12 | 31 |
| Source size, 480i, 576i, 1080i | component, HDMI | 1 | 14 / 12 | 31 (1080i: 40) |
| Source size, 480p, 576p | component, HDMI | 1 | 8 / 6; level 3.1: 14 / 12 | 30; level 3.1: 31 |
| Source size, 720p | component, HDMI | 1 | 14 / 12; level 3.1: 8 / 6 | 40; level 3.1: 31 |
| Source size, 1080p | component, HDMI | 1 | 8 / 6 | 40 |
| 1280 × 720 | 1080i, 1080p | 1 | 8 / 6 | 31 |
| 640 × 480 | every source | 2 | 8 / 6 (480p, 576p with level 3.1: 14 / 12) | 30 (480p, 576p with level 3.1: 31) |
| 480 × 360 | every source | 2 | 8 / 6 (480p, 576p with level 3.1: 14 / 12) | 22 |

"Level 3.1" is the control "H.264 Level 3.1" (default off; it applies to
480p, 576p and 720p sources). The second stream's level is at most 31.

Transport output fields:

| Field | Output 1 | Output 2 |
|---|---|---|
| `v_ts_out_mode`, `a_ts_out_mode`, `a_mode` | `1`, `2`, `3` | `0`, `0`, `0` |
| `v_ts_out2_mode`, `a_ts_out2_mode`, `a2_mode` | `0`, `0`, `0` | `1`, `2`, `3` |

Output 2 is delivered on bulk IN `0x84`, output 1 on `0x81`. A START with
output 2 completes only when output 2 was enabled in the encoder defaults
after the firmware INIT; the driver enables both there.

## 4. Bitrate

The highest bitrate B of an output is its default:

| Output | Highest B (kbit/s) |
|---|---|
| Source size, composite, S-video, 480i, 576i | 11250 |
| Source size, 480p, 576p; 720p with level 3.1 | 15000 |
| Source size, 720p | 26250 |
| Source size, 1080i, 1080p | 30000 |
| 1280 × 720 | 15000 |
| 640 × 480 | 11250 |
| 480 × 360 | 15000 |

| Mode | Range of B |
|---|---|
| CBR (default) | 10000 to the highest |
| VBR | 8/15 of the highest to 19980 |
| 480 × 360 (VBR only) | 4000 to 15000 |

Derived values:

| Field | Value |
|---|---|
| `v_max_bitrate` | 0.9 · B |
| `v_ave_bitrate` | B / 2 |
| `v_min_bitrate` | 0 for B ≤ 4000; B / 10 below 10000; B / 4 below 26250; 0.35 · B from 26250 (composite and S-video: B / 4 above 10000) |
| `system_rate`, composite and S-video | ⌊1.0728 · B + c⌋, c = 462.1 (50 Hz), 470.6 (60 Hz) |
| `system_rate`, component and HDMI | ⌊1.07285 · B + c⌋, c below |

| Component / HDMI `system_rate` constant c | 50 Hz | 60 Hz |
|---|---|---|
| Output at 50 or 60 frames per second (480p, 576p, 720p at source size) | 504.7 / 504.5 | 521.5 / 522.0 |
| Other outputs | 461.7 / 461.0 | 470.2 / 470.2 |

Each output mode keeps its own bitrate mode and the last bitrate of each
mode, the same for every input. The output modes are: 480 × 360;
640 × 480 together with 480i and 576i; 480p and 576p; 720p; 720p with
level 3.1 together with 1280 × 720; 1080i and 1080p. A change of input,
output size, source mode or "H.264 Level 3.1" uses that output mode's
values.

## 5. Frame rate and stream timing

Encoded frame rate:

| Output | Frame rate |
|---|---|
| Interlaced source at source size | Source frame rate (two fields per frame) |
| 480p, 576p, 720p at source size | Source rate (60 or 50) |
| 720p with level 3.1 | Component: 60, signaled 30 (`time_scale_l_bl` / `num_units_in_tick_bl` = 60000 / 1001); HDMI: 30 or 25 (`time_scale_l` = 60 or 50, `num_units_in_tick` = 1, both streams) |
| 1080p | Component: 30, signaled 60000 / 1001 on the second stream; HDMI 1080p60/50: 30 or 25 as 720p with level 3.1; HDMI 1080p30/25: source rate |
| Scaled outputs | 30 or 25; for progressive 60 Hz component sources signaled 60000 / 1001; 1280 × 720 of 1080i: 30 progressive frames |

`time_scale` and `num_units_in_tick` are `0` (no timing information) in all
other cases.

An output size change or an encoder setting change while capturing is
NULL, STOP, the encoder fields, INIT mode `A0`, START, without front-end or
back-end writes ([hardware.md §6](hardware.md#6-capture-start)).
