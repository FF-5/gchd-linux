# Changelog

Changes of the `elgato_gchd` driver, its settings programs and OBS plugin,
newest first. Versions are the driver's (`PACKAGE_VERSION` in
`src/driver/dkms.conf`).

## 1.0.2 — 2026-12-15

### Changed
- README: "Support the project" section; GitHub Sponsors button
  (`.github/FUNDING.yml`).

## 1.0.1 — 2026-12-15

### Changed
- The installer is now `setup` (was `install-driver.sh`); its options are
  unchanged.
- The driver's author (`modinfo`) is the maintainer's name.
- Internal: the 480 × 360 output is named by its size in the code
  (`GCHD_OUT_480X360`), like the other outputs; no change in behavior.
- `CREDITS.md` and the README describe the original project as what it
  was: a Linux program, not a driver.
- The documentation lists the tested HDMI modes and the HDMI and
  component modes that are not tested (720p30, 720p25, 24 Hz sources).
- Contributing: pull requests that change the driver, the programs or
  the installer come with test logs from the device; templates for
  problem reports and pull requests.

## 1.0.0 — 2026-12-09

First release. The driver supports the Elgato Game Capture HD
(`0fd9:005d`) on all four inputs: HDMI (480p, 576p, 720p, 1080p),
component (480i, 576i, 480p, 576p, 720p, 1080i, 1080p), composite and
S-video (NTSC and PAL, including 240p and 288p sources), with H.264 or an
MPEG transport stream with audio, output sizes, bitrate and picture
settings, remembered settings, the settings programs, the OBS plugin and
the installer.

### Changed
- The OBS plugin's sources are in `src/obs-plugin/` (one folder level
  less); build commands are unchanged.
- README: how to download the release, the test suite, the issue
  tracker; `CONTRIBUTING.md` describes reports, testing and pull
  requests.
- Documentation: the register block after the encoder start, the
  transport-stream tables, start and stop durations, and what is known
  about the commands whose effect is not documented.

## 0.6.21 — 2026-12-09

### Fixed
- Composite and S-video: while capturing, the input reports no signal
  (`V4L2_IN_ST_NO_SIGNAL`) when the source is gone; the encoder goes on
  sending pictures, so the input reported a signal before.
- HDMI: a source unplugged while capturing is detected: the input
  reports no signal and the capture starts again when the source is
  back.
- The device start is no longer interrupted when the program that
  started it is closed while the firmware file is read; the device could
  not be started again until it was unplugged.

### Changed
- Settings help for "Stretch SD input": "Widens the picture to 16:9."
  (OBS plugin, settings window, text menu).
- The installer checks for the SIMD Everywhere headers before building
  the OBS plugin and offers to install them (Ubuntu 24.04 and Mint 22
  install OBS's development files without them; the build stopped with
  "Could NOT find SIMDe").
- The text menu fits a terminal of 80 × 24 characters (its left edge was
  cut off); its title is "Settings".

## 0.6.20 — 2026-12-09

### Fixed
- Queuing a capture buffer no longer writes past the end of the buffer's
  memory: the buffer queue allocates the driver's buffer structure, not
  only the V4L2 core's part of it (found by KASAN).

## 0.6.19 — 2026-12-09

### Fixed
- The driver build no longer prints `sed: can't read /dkms.conf` when
  DKMS builds it (the version was set correctly all the same).

## 0.6.18 — 2026-12-08

### Fixed
- Unplugging the device wakes programs that wait for a frame (`read()`,
  `VIDIOC_DQBUF`) or an event: their next call fails instead of waiting
  until they are stopped.

### Changed
- `firmware/extract_firmware_windows` checks the four firmware files
  against the SHA-256 checksums of the files in Elgato's installer
  3.20.33.1533 (both models); files from another version are installed
  with a note and their checksums.

## 0.6.17 — 2026-12-08

### Fixed
- Unplugging the device while a program opens it, or while a call that
  queues device work is still running, no longer risks using freed
  memory: the device's data is freed after the last user of its video
  node, with its queued work and controls.
- Control and firmware transfers time out after 5 s instead of waiting
  for a device that stopped answering until it is unplugged.
- `signal_active_retries`, `signal_inactive_retries` (1–20) and
  `signal_poll_delay_ms` (0–2000) are kept within their range.

### Changed
- The settings udev rule acts only on the driver's own event and only on
  numeric values (they become module options that modprobe reads as
  root).
- `firmware/extract_firmware_windows` unpacks the installer with the
  user's rights and installs only the four firmware files as root;
  links and missing files are refused.

## 0.6.16 — 2026-12-08

### Changed
- Frame buffer: at most 128 frames and 8 MiB (`ring_bytes`), was 512
  frames and 64 MiB. A program that reads keeps nothing waiting there
  (measured); one that pauses now resumes with video at most about 2 s
  (60 frames/s) to 5 s (25 frames/s) old instead of up to 17 s, and a
  handle that is open without reading holds at most 8 MiB of kernel
  memory.

## 0.6.15 — 2026-12-08

### Added
- `docs/video-output.md` §3.6: latency and buffer sizes: where data
  waits between the device and a program, the measured effect of the
  transfer size (`urb_kb`), MPEG-TS buffers, the frame buffer
  (`ring_bytes`), and how to measure with the `timing` parameter.

### Fixed
- `timing` statistics: `ring_max` counts frames waiting only while a
  program streams (after `VIDIOC_STREAMOFF` nobody reads them).

## 0.6.14 — 2026-12-08

### Changed
- MPEG-TS: a buffer ends before each video frame's first packet (one
  frame per buffer, at most 348 packets as before), instead of only when
  348 packets were collected: buffers are handed over 11 ms (720p60) to
  40 ms (480x360) after their first data, before 43–94 ms. The bytes and
  their order are unchanged.

## 0.6.13 — 2026-12-08

### Fixed
- HDMI and component: setting the DV timings already in use
  (`VIDIOC_S_DV_TIMINGS`, which `v4l2-ctl --stream-mmap` does before
  every capture) changes nothing. Before, it reset the output to the
  source size, so the scaled sizes (1280x720 from 1080 sources, 640x480,
  480x360) were delivered at the source size.

## 0.6.12 — 2026-12-08

### Changed
- Bulk-IN transfers of 16 KiB (were 64 KiB): the device always fills a
  transfer, so data waited until 64 KiB had arrived. Frames are
  delivered 15–33 ms sooner (composite 16 ms instead of 30 ms beyond the
  best frame, 480x360 4 instead of 37, HDMI 720p 20 instead of 41) for
  about 1 % more of one CPU.

### Added
- Parameter `urb_kb`: the bulk-IN transfer size in KiB (4–64, default
  16), read at each capture start.
- With the `timing` parameter, a `gchd-perf` line every 5 s while
  capturing: CPU time of the receive thread, transfers, buffer fill,
  queue and age times, frames waiting, delivery lag, lost packets.

## 0.6.11 — 2026-12-08

### Changed
- Kernel log: errors only when the driver gives up (firmware missing,
  the device does not start, does not respond again, the recovery from
  a failed start fails), warnings only when it recovered but the user
  may notice (the device was reset; a capture that still fails after
  10 s of retries; its recovery is not logged). Steps
  the driver retries (detection, configuration, capture start, mode
  changes, an input switch), a back-end that settles late, stream data
  dropped and receive errors of an unplugged device are debug messages.

### Fixed
- Initialization: the configuration memory is read with the device's
  sequence, 73 reads of 56 bytes and the 8-byte read (before, one 56-byte
  read too many).

## 0.6.10 — 2026-12-08

### Changed
- Kernel log: without the `debug` parameter the driver logs only
  warnings, errors and the device being ready or disconnected; source
  detection, lost signals and mode changes are debug messages.
- The OBS plugin installs for the OBS Flatpak too (built with the
  Flatpak's SDK); profiles and the remembered bitrates work there. It
  builds with OBS 28 to 33 without deprecated functions; the installer
  checks that the development files match the installed OBS. It finds
  the OBS installs first and builds the plugin for each one found.
- `README.md`: the manual DKMS command takes the version from
  `src/driver/dkms.conf`; authors and credits.

### Added
- `VIDIOC_LOG_STATUS` (`v4l2-ctl --log-status`): logs the input, the
  source, the output and the controls once.

## 0.6.9 — 2026-12-08

### Changed
- Documentation (`docs/`): a reference of the device's protocol and of
  what the driver does, without status labels; the HDMI and component
  pages describe the set-up before the source detection and the HDMI
  receiver lock. Reorganized: shared blocks in `front-end.md`, encoder
  values in `encoder.md`, command sequences as tables, each fact in one
  place; the configuration memory and the EDID read are described.
- `README.md`: the status section is replaced by a short note on the
  supported device; "Use" is shorter and lists the `v4l2-ctl` commands
  for settings and output sizes.
- The error message for a missing bulk-IN endpoint `0x84`.

## 0.6.8 — 2026-12-08

### Fixed
- HDMI after composite or S-video: the capture waits until the HDMI
  receiver has locked (the start could time out and was retried).

## 0.6.7 — 2026-12-08

### Fixed
- The input's signal status for programs that open the device only to
  read it (v4l2-ctl, the settings programs): it shows the source once
  detected; it was "no signal" until a program kept the device open.

## 0.6.6 — 2026-12-08

### Fixed
- Every input change without a replug: HDMI and component set up their
  input before looking for the source (HDMI after component could find
  no signal or measure the component's).

## 0.6.5 — 2026-12-08

### Fixed
- Component after another input without a replug: the source is
  detected (the input reported no signal).

## 0.6.4 — 2026-12-08

### Changed
- The driver's source split into files by function; no change in
  behavior.

## 0.6.3 — 2026-12-07

### Fixed
- A program that only reads the settings (the settings window, every
  1.5 s) no longer makes the driver configure and start the source: the
  settings window reacts at once again.
- Settings window: the picture and audio sliders apply their value when
  released, as the bitrate slider.

### Changed
- Text menu: bitrates are shown and typed with a decimal point whatever
  the language setting; the main screen shows the bitrate as entered
  (e.g. 6.00 Mbit/s VBR).
- Help of the audio gain: "the analog audio input".

## 0.6.2 — 2026-11-30

### Fixed
- HDMI 720p with "H.264 Level 3.1": the frame rate reported to programs
  is half the source's, as encoded (component keeps the source's rate).
  The help says so.

## 0.6.1 — 2026-11-30

### Fixed
- The bitrate control returned an out-of-range value after a set on some
  inputs (v4l2-compliance failure after some driver loads).

## 0.6.0 — 2026-11-30

### Changed
- "Allow 50/60 fps" is now "H.264 Level 3.1", with the inverse sense (on:
  a stream within H.264 level 3.1 for older players, at a lower bitrate).
  It is hidden for sources it does not change. Settings files, profiles
  and OBS scenes of 0.5 keep their meaning.
- Every setting has a short help: the tooltip in the settings window, the
  help in OBS's properties, the menu text in the text menu.
- American English spelling throughout.

## 0.5.25 — 2026-11-29

### Fixed
- The bitrate control's range follows every source detection (also
  without a capture, e.g. after an input change).

## 0.5.20 – 0.5.24 — 2026-11-29

### Fixed
- Component and HDMI: the range of the bitrate control after setting DV
  timings (v4l2-compliance).
- Component: a cable pulled while capturing is detected; the driver logs
  "signal lost", reports no signal on the input (the OBS source shows
  black) and starts again by itself when the source is back.

## 0.5.19 — 2026-11-29

### Added
- A stream stop that does not complete logs the state it ended in.

## 0.5.18 — 2026-11-28

### Changed
- The device stays initialized between captures (stream stopped,
  encoder loaded); it is shut down only when the driver releases it.
- The hue is hidden for PAL sources on composite and S-video (the device
  does not apply it there).

### Fixed
- "signal lost" is logged when the analog signal is gone.

## 0.5.17 — 2026-11-28

### Added
- A device that stops responding is reset on the USB bus (as a replug),
  at most once a minute.

## 0.5.16 — 2026-11-28

### Changed
- Quiet logging: warnings, errors and the main events (device ready,
  signal detected, signal lost, mode changes); the detailed messages
  behind the `debug` module parameter.

## 0.5.15 — 2026-11-28

### Changed
- Uninstalling removes the extracted firmware; stale user menu entries of
  the settings window are removed.

## 0.5.14 — 2026-11-28

### Added
- Profiles: named sets of all settings, saved, loaded and deleted in the
  settings window, the text menu and the OBS plugin (`gchd-profile`).
- The settings window in the system settings menu (Preferences >
  Hardware).

## 0.5.13 — 2026-11-27

### Added
- Picture settings (brightness, contrast, saturation, hue) on every input
  and the analog audio gain (−12 … +12 dB), changed live while capturing.

## 0.5.12 — 2026-11-27

### Added
- HDMI input: 480p, 576p, 720p50/60, 1080p25/30/50/60, mode changes while
  capturing, output sizes, color range (Standard, Expanded).

### Changed
- The bitrate as one slider: below 10.00 Mbit/s variable (VBR, the
  average shown), from 10.00 constant (CBR).

## 0.5.11 — 2026-11-26

### Added
- Component input: 480i, 480p, 576i, 576p, 720p, 1080i, 1080p30, mode
  changes while capturing, output sizes.

## 0.5.10 — 2026-11-25

### Changed
- Installer: the driver always; the settings programs and the OBS plugin
  optional.
- Stretch SD input: the picture size is kept and the stream is marked
  16:9.

## 0.5.9 — 2026-11-19

### Added
- OBS plugin (source "Elgato Game Capture HD" with the device's settings
  as properties), settings window, text menu, the device name
  `/dev/elgato-gchd`.

## 0.5.8 — 2026-11-18

### Fixed
- v4l2-compliance: 0 failures.

## 0.5.7 — 2026-11-18

### Added
- Installer (firmware extraction, DKMS build, udev rules).

## 0.5.0 – 0.5.6 — 2026-11-18

### Added
- MPEG transport stream with audio; PAL start-up.
- Close and reopen; the format reported to programs (standard, size,
  frame rate, field order).
- Output sizes 640 × 480 and 480 × 360.
- Bitrate, its mode and stretch as controls, changed while capturing.
- Settings remembered across replug, driver reload and reboot.
- Robust analog capture: console swaps, source off and on, TV system
  changes while capturing.

## 0.4.0 – 0.4.1 — 2026-11-17

### Added
- Composite PAL (576i/288p); S-video; composite after S-video.

## 0.2.0 – 0.3.0 — 2026-11-16

### Added
- The kernel driver: composite NTSC 480i, and 480i ↔ 240p changes while
  capturing.
