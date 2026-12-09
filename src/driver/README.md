# elgato_gchd — V4L2 driver for the Elgato Game Capture HD

Linux kernel driver for the Elgato Game Capture HD (`0fd9:0044`,
`0fd9:004e`, `0fd9:0051`, `0fd9:005d`). The USB protocol is described in
[`../../docs`](../../docs).

## Firmware

The device needs two firmware files, loaded through the kernel firmware
loader from `/lib/firmware/gchd/`:

| Model | Files |
|---|---|
| `0044`, `004e`, `0051` | `gchd/MB86H57_H58_IDLE`, `gchd/MB86H57_H58_ENC_H` |
| `005d` | `gchd/MB86M01_ASSP_NSEC_IDLE`, `gchd/MB86M01_ASSP_NSEC_ENC_H` |

The files are not distributed with the driver. `../firmware/`
contains a script that extracts them from the vendor installer.

## Build and install

Direct build:

```sh
make -C /lib/modules/$(uname -r)/build M=$PWD modules
sudo insmod elgato_gchd.ko
```

DKMS:

```sh
sudo dkms add ./src/driver
VER=$(sed -n 's/^PACKAGE_VERSION="\(.*\)"/\1/p' src/driver/dkms.conf)   # the driver's version
sudo dkms install elgato-gchd/$VER
```

## Module parameters

| Parameter | Default | Meaning |
|---|---|---|
| `debug` | `N` | Log detailed messages (source detection, signal lost, mode changes, every step of a capture start and stop, steps that failed and are retried, encoder restarts, transfer statistics) for troubleshooting; can be changed while the driver is loaded (`/sys/module/elgato_gchd/parameters/debug`). Without it the driver logs the device being ready or disconnected, errors when it gives up and warnings when it recovered from something the user may notice (a device reset, a capture that keeps failing while it retries); `VIDIOC_LOG_STATUS` (`v4l2-ctl --log-status`) logs the current state once. |
| `trace_mailbox` | `N` | Log every mailbox transfer. |
| `ring_bytes` | 8 MiB | Maximum size of the frame buffer (also at most 128 frames): frames a program has not read yet wait there, the oldest is dropped when it is full ([latency and buffer sizes](../../docs/video-output.md#36-latency-and-buffer-sizes)). |
| `urb_kb` | 16 | Size of the USB receive transfers in KiB (4–64), applied at the next capture start. The device fills every transfer, so data waits in one until it is full: smaller transfers lower the latency and cost a little CPU time (measurements and what to expect: [latency and buffer sizes](../../docs/video-output.md#36-latency-and-buffer-sizes)). |
| `signal_active_retries` | 3 | Signal measurement retries when timing is detected (1–20). |
| `signal_inactive_retries` | 1 | Signal measurement retries when no timing is detected (1–20). |
| `signal_poll_delay_ms` | 200 | Delay between signal measurement batches, in milliseconds (0–2000). |
| `timing` | `N` | Log latency marks (`gchd-timing: <µs> <event>`): requests, device commands and their completion, source changes, first stream data and first buffer after START; and every 5 s while capturing a data-path statistic (`gchd-perf:`): the receive thread's CPU time, the USB transfers (rate, size, longest gap, delay until parsed), and per delivered buffer the time from its first data's arrival until it is complete, until a V4L2 buffer takes it, and in all (average/maximum), the lag (delivery time against the frame's timestamp, beyond the best frame of the capture), the most frames waiting, frames dropped and continuity gaps (lost transport-stream packets). Can be changed while the driver is loaded. |
| `input` | 0 | Input at load: 0 HDMI, 1 component, 2 composite, 3 S-video. |
| `output` | 0 | Composite/S-video output size: 0 source size (720 × 480 or 720 × 576), 1 640 × 480, 2 480 × 360. |
| `format` | 0 | Pixel format: 0 H.264, 1 MPEG transport stream. |
| `out_bitrate_mode` | `0,1,1,1,1,1` | Bitrate mode per output mode (0 VBR, 1 CBR), in the order of the table below. |
| `out_bitrate_cbr` | `0,0,0,0,0,0` | Last CBR bitrate per output mode (same order) in kbit/s, 0 automatic. |
| `out_bitrate_vbr` | `0,0,0,0,0,0` | Last VBR bitrate per output mode (same order) in kbit/s (the control value, twice the average), 0 automatic. |
| `hd_output` | 0 | HDMI/component output size: 0 source size, 1 640 × 480, 2 480 × 360, 3 1280 × 720 (1080 sources only; other sources give the source size). |
| `level31` | 0 | HDMI/component: 1 encodes 480p/576p/720p sources within H.264 level 3.1 (for older players): 720p up to 15 Mbit/s with GOP 8 (HDMI at half the frame rate, 30 or 25), 480p/576p with the long GOP; otherwise the frame rate stays the source's. 0 the higher levels (720p 4.0, 480p/576p 3.0). Settings files of 0.5 give `allow_5060` instead, the inverse. |
| `hdmi_range` | 0 | HDMI color range of RGB sources: 0 standard, 1 expanded (the RGB values scaled by 255/219). |
| `picture` | `0,0,0,0` | Brightness, contrast, saturation (−100 … 100) and hue (−180 … 180 degrees). |
| `audio_gain` | 0 | Analog audio gain in dB (−12 … 12; component, composite, S-video). |
| `stretch` | 0 | Stretch standard-definition input (composite/S-video). |
| `std_composite` | 0 | Last standard detected on composite: 0 unknown, 1 NTSC (60 Hz), 2 PAL (50 Hz); sets the format before the first detection. |
| `std_svideo` | 0 | The same for S-video. |
| `h264_profile`, `h264_level`, `hd_h264_profile`, `hd_h264_level` | | Older settings files: ignored (H.264 High profile, the level of each output). |
| `bitrate`, `bitrate_mode`, `bitrate_cbr`, `bitrate_vbr`, `bitrate_small`, `hd_bitrate_mode`, `hd_bitrate_cbr`, `hd_bitrate_vbr` | | Older settings files (bitrate settings per group): read only when no `out_bitrate_*` parameter is given; composite/S-video values for 480 × 360 and 640 × 480 / 480i / 576i, HDMI/component values for the other output modes. |

### Settings per output mode

Each output mode (the picture encoded) keeps its own bitrate mode and the
last bitrate of each mode, the same for every input. The `out_bitrate_*`
parameters list them in this order:

| # | Output mode |
|---:|---|
| 1 | 480 × 360 (VBR only) |
| 2 | 640 × 480; 720 × 480i/576i |
| 3 | 720 × 480p/576p |
| 4 | 1280 × 720 at 60 frames per second |
| 5 | 1280 × 720 at 30 (level 3.1) and scaled from 1080 |
| 6 | 1920 × 1080i/1080p |

The output mode follows the input, the output size, the source mode and
"H.264 Level 3.1"; on a change the controls show that mode's settings.

`video_bitrate` covers both bitrate modes, as one slider shows it: VBR
(`video_bitrate_mode` 0) below 10 Mbit/s shown, where the slider shows the
average, half of `video_bitrate`; CBR (`video_bitrate_mode` 1) from 10
Mbit/s. Its default is the highest bitrate of the output; a bitrate
outside the range of its mode gives the top of that range. Ranges and
highest bitrates: [`../../docs/encoder.md`](../../docs/encoder.md#4-bitrate).

The stream is H.264 High profile at the level of each output (no
controls). Stretch applies to composite and
S-video; "H.264 Level 3.1" to HDMI and component with a 480p, 576p or
720p source (inactive otherwise); "HDMI Color Range" to
HDMI (changed while capturing without an encoder restart).

Picture settings (`brightness`, `contrast`, `saturation`, `hue`; every
input) and the analog audio gain (`analog_audio_gain_db`; component,
composite, S-video) are changed while capturing without an encoder restart.
HDMI and component apply them in the color conversion of the input front
end ([`hdmi.md`](../../docs/hdmi.md#5-color-conversion)), composite and
S-video in the analog decoder
([`composite.md`](../../docs/composite.md#9-picture-settings)). The `hue`
control is inactive (`V4L2_CTRL_FLAG_INACTIVE`) while composite or S-video
has a PAL source; its value is kept for NTSC.

## Remembered settings

The parameters from `input` to `hdmi_range` (except the older-file ones) hold the settings in use. When
an application changes one of them (or a new standard is detected), the
driver updates the parameters and sends a `change` uevent with all values. The udev rule
[`../../udev-rules/56-elgato-gchd-settings.rules`](../../udev-rules/56-elgato-gchd-settings.rules)
writes them to `/etc/modprobe.d/elgato-gchd-settings.conf`, so the next load
(unplug and replug, module reload, reboot) starts with the same settings.
The rule takes only the driver's own event and only numeric values.
Without settings (first use) the driver starts with HDMI and the defaults.

```sh
sudo cp ../../udev-rules/56-elgato-gchd-settings.rules /etc/udev/rules.d/
sudo udevadm control --reload
```

Delete `/etc/modprobe.d/elgato-gchd-settings.conf` to return to the
defaults. `modprobe` applies the file; with `insmod` pass the options by
hand.

## Video device

Inputs: HDMI (0), Component (1), Composite (2), S-Video (3). The hardware is
initialized on `VIDIOC_STREAMON`. Who may open the device is set by the
distribution, as for every video device (on most distributions the
members of the `video` group and the user logged in at the screen); the
udev rule `55-elgato-gchd-device.rules` only adds the name
`/dev/elgato-gchd`. The output format is described in
[`../../docs/video-output.md`](../../docs/video-output.md).

## Source layout

| File | Contents |
|---|---|
| `gchd_protocol.h` | Protocol constants: USB requests, register banks and registers, enable bits, SCMD commands and states, mailbox ports and devices, bridge commands, device registers, TS PIDs. |
| `gchd_mailbox.h` | Device access macros: `GCHD_FE_W/_R/_RX` (front end `0x9C`), `GCHD_DEC_*` (decoder `0x88`), `GCHD_BE_*` (back end `0x98`), `GCHD_AUX_W` (`0x94`), `GCHD_BRIDGE_W/_R/_SKIP`, `GCHD_TC_SET` (encoder field), `GCHD_SEQ_*` (table entries). These macros return from the calling function on error. |
| `gchd_transcoder_fields.h` | Encoder register fields, `GCHD_TC_<FIELD>` = `address, lsb, bits`. |
| `elgato_gchd.h` | Driver structures, configuration and prototypes. |
| `usb.c` | Control transfers, mailbox transport, SCMD and state completion, enable bits, firmware loading, initialization and shutdown. |
| `gchd_input.h` | Shared by the input files below: includes, the color conversion table type, the functions they call in each other. |
| `input.c` | Encoder start, source detection, configuration and start of every input. |
| `hdmi.c` | HDMI: receiver setup, signal measurement, modes, color conversion window. |
| `component.c` | Component: signal flags and timing, mode configuration. |
| `analog.c` | Composite and S-video: decoder, back end, standards, mode and TV system changes. |
| `picture.c` | Picture settings and audio gain: color conversion, decoder picture, analog audio. |
| `transcoder.c` | Encoder defaults and per-mode configuration. |
| `gchd_core.h` | Shared by the files below: includes, private control IDs, the functions they call in each other. |
| `core.c` | Module and USB driver: probe, disconnect, shutdown, the device reference. |
| `v4l2.c` | V4L2 interface: modes and formats, buffer queue, ioctls, file operations, registration. |
| `ctrls.c` | Controls: the bitrate range and value, H.264 Level 3.1, the control handler. |
| `settings.c` | Remembered settings: module parameters, bitrate settings per output mode. |
| `stream.c` | Data path: bulk-IN receive thread, transport stream, ring of encoded frames. |
| `worker.c` | Workers: capture stop, source detection, mode and setting changes while capturing. |

Example of the access macros:

```c
GCHD_FE_W(d, GCHD_FE_REG_INPUT_SEL, GCHD_FE_SEL_HDMI);   /* 0x9C:51 = 45 */
GCHD_DEC_R(d, GCHD_DEC_REG_LOCK, v);                     /* read 0x88:CA */
GCHD_TC_SET(d, GCHD_TC_V_HSIZE_OUT, 720);
```
