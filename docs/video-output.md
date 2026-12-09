# Video output

## 1. Stream produced by the device

In the encoding state (SCMD state `0x02`) the device sends an MPEG-2
transport stream on bulk IN endpoint `0x81` (`0x84` for the scaled outputs);
encoding is done entirely on the device. Encoder values:
[encoder.md](encoder.md).

| Item | Value |
|---|---|
| Container | MPEG transport stream, 188-byte packets, null packets inserted (`auto_null = 2`) |
| Video | H.264 High profile, PID `0x1011`, stream id `0xE0`; B-frames (`v_gop_struct = 3`) |
| Audio | MPEG-1 Layer II, 320 kbit/s, PID `0x010F`, stream id `0xC0` |
| PSI | PAT (program 1 → PMT PID `0x0110`), PMT, SIT on PID `0x001F`; PCR PID `0x0100` |

## 2. Analog sources in the stream

| Source | Size | Coding | Rate |
|---|---|---|---|
| 480i, 240p | 720 × 480 | Field-coded interlaced, top field first | 30000/1001 frames (60000/1001 fields) per second |
| 576i, 288p | 720 × 576 | Field-coded interlaced, top field first | 25 frames (50 fields) per second |

A 240p or 288p source is carried with one complete picture per field.
Displaying it without blending fields needs the fields separated instead of
deinterlaced, for example:

```sh
ffmpeg -i capture.ts -vf separatefields,scale=720:480:flags=neighbor out.mkv
```

A 480i or 576i source is displayed with a regular deinterlacer, for example
`-vf bwdif`.

## 3. V4L2 device

The driver registers one capture device (`/dev/videoN`). The firmware is
loaded and the input configured at the first `VIDIOC_STREAMON`.

### 3.1 Inputs

| Index | Input | Standards / timings |
|---|---|---|
| 0 | HDMI | DV timings |
| 1 | Component | DV timings |
| 2 | Composite | NTSC, PAL |
| 3 | S-Video | NTSC, PAL |

| Call | Behavior |
|---|---|
| `VIDIOC_S_INPUT` | Selects the input from any file handle, also while another handle captures (the capture continues with the new input) |
| `VIDIOC_ENUMINPUT` | `V4L2_IN_ST_NO_SIGNAL` for the selected input while no source is detected (the result of the last detection, kept when the device is closed); before the first capture the status is `V4L2_IN_ST_NO_SIGNAL` |
| Detection on demand | On a started device, each enumeration of the selected input and each `VIDIOC_S_INPUT` makes the driver look for the source once, without configuring or starting it while nothing captures (not while capturing with a signal) |
| `VIDIOC_QUERYSTD` | Composite and S-video: `V4L2_STD_NTSC_M` (60 Hz) or `V4L2_STD_PAL` (50 Hz) of the detected source, `V4L2_STD_UNKNOWN` without one. HDMI and component: `ENODATA` |
| `VIDIOC_G_STD`, `VIDIOC_S_STD` | The last detected standard; `S_STD` accepts the standards and changes nothing (the source decides) |
| `VIDIOC_G/S_DV_TIMINGS`, `VIDIOC_ENUM_DV_TIMINGS`, `VIDIOC_DV_TIMINGS_CAP` | HDMI and component: CEA-861 timings of 1080p60, 1080i60, 720p60, 576p50, 576i50, 480p and 480i 59.94; 720p60 before a detection or `S_DV_TIMINGS`; the mode detected last while none is detected |
| `VIDIOC_QUERY_DV_TIMINGS` | The detected mode, `ENOLINK` without a signal |
| `V4L2_CID_DV_RX_POWER_PRESENT` | Read-only; 1 while a source is detected on the selected HDMI or component input |

### 3.2 Formats

| Item | Behavior |
|---|---|
| Pixel formats | `V4L2_PIX_FMT_H264` (default), `V4L2_PIX_FMT_MPEG`; kept while the device stays connected |
| Output size | `VIDIOC_S_FMT` selects among the sizes of the source ([composite.md §8](composite.md#8-output-sizes), [component.md §6](component.md#6-output-sizes)); `VIDIOC_ENUM_FRAMESIZES` lists them. While buffers are allocated, a new size is applied to the running capture by an encoder restart; the negotiated format of the buffers does not change |
| Field order | Interlaced sources at their own size: `V4L2_FIELD_INTERLACED_TB` (also 240p and 288p); everything else `V4L2_FIELD_NONE` |
| Composite and S-video size | `VIDIOC_G_FMT` reports the current source (720 × 480 or 720 × 576), also while capturing; before a detection, the standard last detected on that input (NTSC before the first detection; remembered across module loads) |
| Frame rate | `VIDIOC_G_PARM`, `VIDIOC_ENUM_FRAMEINTERVALS`: the source rate; scaled outputs 30 or 25 ([encoder.md §5](encoder.md#5-frame-rate-and-stream-timing)) |

### 3.3 Buffers

| Item | Behavior |
|---|---|
| H.264 | The payload of one video PES packet (PID `0x1011`) per buffer, starting with the first packet that contains an SPS; no audio |
| MPEG | Transport-stream packets as sent by the device without null packets, starting with a PAT after each stream start; video, audio and PSI. A buffer ends before each video frame's first packet (one frame per buffer), at most 348 packets (65 424 bytes) |
| I/O | Streaming (mmap) and `read()`; with `read()` the MPEG format reads like a transport-stream file |
| Timestamps | H.264: the PES decoding timestamp (DTS, or PTS without DTS), converted to the monotonic clock and anchored at the first buffer of a stream. MPEG: the time the buffer was completed |

### 3.4 Controls

| Control | Values |
|---|---|
| `V4L2_CID_MPEG_VIDEO_BITRATE` | Range and default per output ([encoder.md §4](encoder.md#4-bitrate)); after a change of the bitrate mode it reads the value last used in that mode (volatile) |
| `V4L2_CID_MPEG_VIDEO_BITRATE_MODE` | CBR (default) or VBR; 480 × 360 is VBR only |
| "H.264 Level 3.1" | Default off; for 480p, 576p and 720p sources, inactive for the others ([encoder.md §3](encoder.md#3-outputs)) |
| "Stretch SD Input" | Composite and S-video ([encoder.md §2](encoder.md#2-source-mode)) |
| "HDMI Color Range" | Standard or Expanded ([hdmi.md §5](hdmi.md#5-color-conversion)); applies without an encoder restart |
| Brightness, contrast, saturation, hue | [composite.md §9](composite.md#9-picture-settings), [hdmi.md §5](hdmi.md#5-color-conversion); hue inactive with a 50 Hz analog source |

A change of an encoder control while capturing restarts the encoder (about
2 s).

`VIDIOC_LOG_STATUS` writes the selected input, the detected source, the
output size and format, whether the device captures, and every control to
the kernel log.

### 3.5 Events and mode changes

| Event | Behavior |
|---|---|
| `V4L2_EVENT_SOURCE_CHANGE` | Queued when the signal appears or is lost, and when a composite or S-video source changes between 480i and 240p or between 576i and 288p |
| 480i ↔ 240p | The encoder restarts; the stream resumes with a new SPS after about 1.5 s ([composite.md §6](composite.md#6-mode-changes-while-capturing)) |
| 576i ↔ 288p | Only the decoder is reconfigured; the stream continues |
| HDMI or component mode change | The encoder restarts with the new mode |

### 3.6 Latency and buffer sizes

Encoded data passes through four stages between the device and a
program. The times below were measured with the `timing` parameter
(§3.6.4) on one test system; CPU figures are percent of one CPU core.

| Stage | Size | Wait it adds |
|---|---|---|
| USB receive transfer | `urb_kb` KiB (default 16) | Until the transfer is full: the device fills every transfer completely, so data waits until `urb_kb` KiB have arrived. |
| Frame assembly | One frame (H.264: one video PES; MPEG-TS: the packets up to the next frame's first packet) | About one frame period: a frame is known to be complete when the next one starts. |
| Frame buffer (ring) | Up to 128 frames or `ring_bytes` (8 MiB) | Only when the program reads late: frames wait for a free V4L2 buffer. |
| V4L2 buffers | Requested by the program | Whatever the program does with them. |

#### 3.6.1 USB transfer size (`urb_kb`)

The parameter takes 4 to 64 KiB and applies at the next capture start:

```sh
echo 32 | sudo tee /sys/module/elgato_gchd/parameters/urb_kb        # until unloaded
echo "options elgato_gchd urb_kb=32" | sudo tee /etc/modprobe.d/elgato-gchd-urb.conf   # permanent
```

Time to fill one transfer: transfer size divided by the data rate. The
data rate is the stream's bitrate (video and audio), so the wait is
longest for small outputs and low bitrates:

| Stream (about) | 64 KiB | 32 KiB | 16 KiB | 8 KiB |
|---|---|---|---|---|
| 27 Mbit/s (720p60) | 19 ms | 10 ms | 5 ms | 2.4 ms |
| 12 Mbit/s (576i/480i, 1080p60) | 44 ms | 22 ms | 11 ms | 5.5 ms |
| 5.5 Mbit/s (480x360) | 95 ms | 48 ms | 24 ms | 12 ms |

Measured delay of the H.264 frames beyond the fastest frame of the same
capture (average/maximum), and the CPU time of the driver's receive
thread:

| Case | 64 KiB | 32 KiB | 16 KiB | 8 KiB |
|---|---|---|---|---|
| Composite 576i, 720x576 | 30/58 ms | 21/44 ms | 16/34 ms | 13/29 ms |
| Composite 576i, 480x360 | 37/87 ms | 14/46 ms | 4/8 ms | 2/4 ms |
| HDMI 720p60, 1280x720 | 41/97 ms | 23/77 ms | 20/83 ms | 10/46 ms |
| HDMI 1080p60 (encoded at 30 frames/s) | 58 ms | 60 ms | 48 ms | 56 ms |
| CPU, composite / HDMI 720p | 0.5 / 1.2 % | not recorded | 1.1 / 2.2 % | 1.7 / 3.1 % |

What to expect when changing it:

- **Smaller transfers** deliver frames sooner, most at low data rates
  (small outputs, analog sources), and cost CPU time: the number of
  transfers per second grows in proportion (16 KiB at 27 Mbit/s: about
  210 a second). 4 KiB was not measured; by the fill times it gains at most
  6 ms over 8 KiB, while the frame assembly (one frame period) stays.
- **Larger transfers** (up to 64 KiB) save about 1 % of one CPU core
  and add up to the fill times above. 1080p60 sources (encoded at 30 frames/s with large frames)
  gain nothing from smaller transfers.
- The transfer size does not change the stream: no data is lost at any
  size (the number of transfers kept queued is fixed: 32 for transport
  output 1, 8 for output 2).

#### 3.6.2 MPEG-TS buffers

An MPEG-TS buffer ends before each video frame's first packet, so it
holds one frame with its audio and tables; a frame larger than 348
packets (65 424 bytes, `sizeimage`) is split over several buffers.
Buffers are therefore handed over about one frame period after their
first data (720p60: 11 ms; 576i and 480x360: 26–40 ms), and a program
gets as many buffers a second as frames, or more at high bitrates
(720p60 at 27 Mbit/s: about 90). With `read()` the stream is the same
byte sequence.

#### 3.6.3 Frame buffer (`ring_bytes`)

Frames that no V4L2 buffer is waiting for stay in the ring, in order;
when it is full (128 frames or `ring_bytes`, default 8 MiB), the oldest
frame is dropped. The ring only takes memory for the frames waiting in
it: a program that keeps a buffer queued never lets frames wait there
(measured: 0 ms, at most one frame held), so the limit only matters when
a program pauses.

The limit decides how long a pause a program survives without losing
frames, and how old the video is when it resumes:

| Limit | 60 frames/s | 25 frames/s | 30 Mbit/s | 12 Mbit/s | 5.5 Mbit/s |
|---|---|---|---|---|---|
| 128 frames, 8 MiB (default) | 2.1 s | 5.1 s | about 2 s | about 5.5 s | about 12 s |

The smaller of the two applies. MPEG-TS at 720p60 has about 90 buffers a
second (1.4 s). A larger `ring_bytes` (e.g. for a program that records
to a slow disk) keeps more frames, up to the 128-frame limit; a smaller
one drops sooner. A dropped H.264 frame corrupts the picture until the
next key frame, at most 14 frames later (0.2–0.5 s).

#### 3.6.4 Measuring

With the `timing` parameter the driver logs a `gchd-perf:` line every
5 s while capturing ([`src/driver/README.md`](../src/driver/README.md)):

```sh
echo 1 | sudo tee /sys/module/elgato_gchd/parameters/timing
v4l2-ctl -d /dev/elgato-gchd --stream-mmap --stream-to=/dev/null --stream-count=600
sudo dmesg | grep gchd-perf
```

| Field | Meaning |
|---|---|
| `cpu_permille` | Receive thread's CPU time (per mille of one core) |
| `urbs_per_s`, `kB_per_s`, `urb_kB`, `urb_size_kB` | Transfers with data per second, data rate, data per transfer, transfer size in use |
| `urb_gap_max_ms` | Longest time between two transfers |
| `fill_ms` | From the arrival of a buffer's first data until it is complete (avg/max) |
| `queue_ms` | From then until a V4L2 buffer takes it |
| `age_ms` | Both together |
| `lag_ms` | H.264: delivery time against the frame's timestamp, beyond the fastest frame of the capture |
| `ring_max`, `dropped` | Most frames waiting for a reader, frames dropped |
| `cc_gaps` | Lost transport-stream packets |

The interface is experimental and expected to change.
