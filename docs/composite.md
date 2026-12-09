# Composite input

Composite (V4L2 input 2) and S-video (input 3) share the analog decoder
(`0x88`) and this description; S-video's differences are in
[s-video.md](s-video.md). Notation: [README.md](README.md). The driver
code is in `src/driver/analog.c`.

## 1. Formats

| Source | Lines, rate | Encoded as |
|---|---|---|
| 480i (NTSC) | 480, 60 fields/s | 720 × 480 interlaced |
| 240p | 240, 60 pictures/s | 720 × 480 interlaced, one picture per field |
| 576i (PAL) | 576, 50 fields/s | 720 × 576 interlaced |
| 288p | 288, 50 pictures/s | 720 × 576 interlaced, one picture per field |

Encoder values: [encoder.md](encoder.md). A change between 480i and 240p
restarts the encoder; a change between 576i and 288p reconfigures only the
decoder (§6).

## 2. Status registers

| Read | Values |
|---|---|
| `0x88:CA` (`GCHD_DEC_REG_LOCK`) | Lock and format, both families: `FE` unlocked; `7E` interlaced locked; `66` progressive locked; `76` first value after a change to interlaced; `6E` first value after a change to progressive; `EE`, `E6` transitional |
| `0x88:FA` (`GCHD_DEC_REG_FAMILY`) | Low nibble `6` = 60 Hz family, `7` = 50 Hz family once a signal is present; other values (`1F`, `3E`, `ED`, `FD`) without a source |
| `0x88:E7` | Decoder standard: `69` (60 Hz), `79` (50 Hz), `59` (60 Hz family, see §7); `09` right after a change to 240p; bit 7 set (`E9`, `D9`) while the decoder evaluates the standard, about 0.4–0.9 s after an apply block and when the family changes |
| `0x88:F1` | `7E` (60 Hz), `63` (50 Hz) |
| `0x88:CB` | `6E`; `44` right after a change to 240p |
| `0x88:FD`, `0x88:F8` | `FD`: `6E`, sometimes `60`; `F8`: `C9`, sometimes `CE` or `CC`. Read after the apply block and in the input route; the values are not used; meaning not documented |

## 3. Source detection

After the input route ([front-end.md §4](front-end.md#4-route-for-composite-and-s-video-gchd_prepare_analog_detection)),
the detection (`gchd_probe_video_source()`) repeats:

| Step | Operation |
|---:|---|
| 1 | Read `0x88:FA`; read `0x98:F5` (bit 7 set: back-end retrigger, [front-end.md §5.2](front-end.md#52-settle-gchd_be_retrigger_settle)) |
| 2 | `FA` low nibble not `6` or `7`: no signal; repeat |
| 3 | Read `0x88:CA`, `E7`, `F1`, `FA` |
| 4 | `CA` = `7E` or `66`: source found (interlaced or progressive, family from `FA`); other values: repeat |

60 Hz family with `E7` = `59` or bit 7 set: the driver waits up to 5 s for
the 50 Hz family (§7).

## 4. Capture start

After the common capture-start steps ([hardware.md §6](hardware.md#6-capture-start)
with `gchd_input_finalize()`: SCMD INIT mode `A0`, read `0x88:FD`, `F8`,
bank reads, read `0x9C:6E`), `gchd_configure_composite()`:

| Step | Operation | 480i | 240p | 576i | 288p |
|---:|---|---|---|---|---|
| 1 | `0x88:02 = C9` (S-video `DC`), `3C = 6B`; audio gain ([front-end.md §6](front-end.md#6-audio-0x94)) | yes | yes | yes | yes |
| 2 | Read `0x88:FA`: family | 6 | 6 | 7 | 7 |
| 3 | Apply block (§5) | `28 = 88` | `28 = 8A` | — | `28 = 8A`; 400 ms; read `E7`, `F1` |
| 4 | Read `E7`; retrigger; read `FA`, `CA`, `E7` until `E7` reports a standard (at most 40 × 40 ms); write `0x88:0A` (§5) | — | yes | — | — |
| 5 | Read `CA`, `E7`, `F1`, `CB`, `CA` | yes | — | yes | — |
| 6 | Back-end table and settle ([front-end.md §5.3](front-end.md#53-per-mode-table-and-following-block)), NTSC or PAL | NTSC | NTSC | PAL | PAL |
| 7 | Read `0x88:FA`, `CA`, `E7`, `F1` | yes | yes | yes | yes |
| 8 | Encoder setup, SCMD INIT mode `A0`, START | yes | yes | yes | yes |

For 576i the device also accepts the 50 Hz apply block at step 3 (with
`28 = 88`), followed by `0x88:0A = 85` and `0x88:14 = 1B`.

## 5. Apply block

| Register | 60 Hz family | 50 Hz family |
|---|---|---|
| `0x88:07` | `8A` | `9A` |
| `0x88:08` | `9B` | `90` |
| `0x88:09` | `7A` | `A8` |
| `0x88:28` | `88` (interlaced), `8A` (progressive) | same |

Followed by read `0x88:FD`, `0x88:06 = 08`. While the family changes
(§7), `28` follows bit 3 of `0x88:CA`: set (`7E`, `EE`, `FE`) → `88`,
clear (`66`, `E6`) → `8A`.

`0x88:0A` is written once `E7` reports a standard (`gchd_dec_write_standard()`):

| `0x88:E7` | `0x88:0A` |
|---|---|
| `59` | `8F` |
| `69` | `98` |
| `79` | `85` |

## 6. Mode changes while capturing

The mode worker reads `0x88:CA` with `FA`, `E7` and `F1`. With the
source gone the encoder goes on sending pictures; `FA` not reporting
family `6` or `7` on two reads in a row is a lost signal (with the `debug`
parameter, log "input 2: signal lost; detecting again", input 3 for
S-video), and the input reports `V4L2_IN_ST_NO_SIGNAL` while it lasts.

### 6.1 480i ↔ 240p

| Step | Operation |
|---:|---|
| 1 | To 480i: `CA` reads `76`. To 240p: `CA` reads `6E`; one retrigger; wait for `CA` = `66` |
| 2 | Apply block (§5) for the new mode; 400 ms; read `E7` |
| 3 | Neutral back-end values ([front-end.md §5.4](front-end.md#54-neutral-values-gchd_be_neutral)) |
| 4 | SCMD STATE_CHANGE NULL, STOP |
| 5 | Back-end table and settle (NTSC) |
| 6 | Encoder setup (unchanged: 720 × 480 interlaced), SCMD INIT mode `A0`, START |

The stream resumes with a new SPS after about 1.5 s. Input route and tuning
passes are not repeated; `0x88:0A` is not written.

### 6.2 576i ↔ 288p

No SCMD and no encoder writes; the stream continues.

| Step | To 576i | To 288p |
|---:|---|---|
| 1 | `CA` reads `76` | `CA` reads `6E`; retrigger; wait for `CA` = `66` (about 0.7 s) |
| 2 | Apply block, 50 Hz, `28 = 88` | Apply block, 50 Hz, `28 = 8A` |
| 3 | 430 ms; read `E7`, `F1`; retrigger | same |
| 4 | Steady state `CA` = `7E` | Steady state `CA` = `66` |

While capturing, `0x98:F5` with bit 7 set causes a retrigger.

## 7. 60 Hz and 50 Hz families

With a 50 Hz source the decoder can report the 60 Hz family (`FA` = `x6`,
`CA` = `66`, `E7` = `59`) for a few seconds after the signal appears
(source power-on or reset), then the 50 Hz family. While `E7` reads `59` or
has bit 7 set, the driver waits for the 50 Hz family, at most 5 s, at the
capture start and after the signal had dropped; the wait ends as soon as
the decoder reports 50 Hz. A source that stays at 60 Hz is captured after
5 s; a family change without a signal drop is followed at once.

A family change while capturing restarts the encoder (about 3 s from the
trigger to START):

| Step | Trigger: `E7` bit 7 | Trigger: `FA` reports the other family |
|---:|---|---|
| 1 | Neutral back-end values ([front-end.md §5.4](front-end.md#54-neutral-values-gchd_be_neutral)) | Apply block of that family; 430 ms; read `E7`, `F1`; retrigger |
| 2 | SCMD STATE_CHANGE NULL, STOP | same |
| 3 | Read `FA`, `CA` until locked (`CA` = `7E` or `66`, at most 4 s); while not locked, the apply block of the family read, every 0.5 s | same |
| 4 | The apply block of the locked family unless already loaded; 430 ms | same |
| 5 | `0x88:0A` by `E7` (§5) | same |
| 6 | Back-end table of the family and settle | same |
| 7 | Encoder setup, SCMD INIT mode `A0`, START | same |

Programs that size their window from the first frames (for example
ffplay) show the picture squeezed or stretched after a family change while
capturing; restarting the program shows it correctly.

## 8. Output sizes

`VIDIOC_S_FMT` selects the source size (720 × 480 or 720 × 576), 640 × 480
or 480 × 360; encoder values per output in [encoder.md](encoder.md). A
capture with a scaled output starts with the source size and switches right
after START (NULL, STOP, encoder fields, INIT mode `A0`, START, without the
back-end table); the first second at the source size is not delivered.

## 9. Picture settings

Brightness, contrast, saturation and hue are registers of the decoder,
`0x88:10`–`15` (`gchd_dec_picture()`). All six are written together: as the
third tuning pass of the input route, in the register blocks of the
initialization ([hardware.md §5](hardware.md#5-initialization) step 18,
before `0x94:47 = F9`), and alone when a setting changes while capturing.

| Register | Setting | Value (decoded) | Neutral (sent) |
|---|---|---|---|
| `10` | Brightness | signed, −25 + 1.28 × setting, −128 … 127 | `6F` |
| `11` | Contrast | 98 + 0.64 × setting, 0 … 255 | `EA` |
| `12` | — | fixed | `D0` |
| `13`, `14` | Saturation (both) | 147 + 1.28 × setting, 0 … 255 | `1B` |
| `15` | Hue | signed, 128 per 180°, −128 … 127 | `88` |

The setting is −100 … +100 (hue −180° … +180°); values are sent XOR `88`.
The hue changes the picture only with a 60 Hz (NTSC) source; with a 50 Hz
source the driver marks the hue control inactive
(`V4L2_CTRL_FLAG_INACTIVE`, `gchd_hue_active()`) and keeps its value.
