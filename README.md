# Elgato Game Capture HD — test suite

Hardware tests of the `elgato_gchd` driver and its programs. This branch
holds only the tests; the driver is on the repository's other branches.

## What it does

`gchd-test` runs parts (one per input or program) as a **fast test**
(the driver: its core and capture on every input, a few minutes per
input) or a **deep test** (everything each part can test, the programs
included). It checks what it can by itself: the
captured stream (size, frame rate, field order, audio, bitrate), the
picture settings (measured on captured frames), the audio gain (measured
with a steady sound), the driver's kernel messages, `v4l2-compliance`. It
asks you only for what needs hands or eyes: connect a cable, set the
source to a mode, unplug the device, look at a window: one action at a
time, each with its own prompt.

Parts: the inputs **composite**, **S-video**, **component**, **HDMI**, and
the programs **settings window**, **text menu**, **OBS plugin**,
**installer**. In a program part you use the program as told (choose an
input, move a slider, save a profile) and the suite checks the result
through the driver. The programs are tested in the deep test only.

The fast test uses the driver as installed, with its detailed messages
(its `debug` parameter) off: a working driver writes nothing to the
kernel log besides its start and stop, and every case checks that (WARN
otherwise). The deep test switches the detailed messages on while the
suite runs (off at the end) and adds the checks that read them: the
source and mode changes the driver followed, encoder restarts, signal
loss. `--debug` and `--no-debug` choose otherwise. While the suite runs, the
kernel's messages are written to a file next to the log as they appear
(`dmesg --follow`); the system's kernel log is never cleared.

## What you need

- The driver installed (see the repository's README) and the device
  plugged in.
- `v4l-utils` (`v4l2-ctl`, `v4l2-compliance`), `ffmpeg` (`ffmpeg`,
  `ffprobe`, `ffplay`), `sudo`.
- Any Linux distribution (bash 4 or later, the usual command-line tools)
  and any language setting: the suite works with decimal points
  internally, also where the system writes decimal commas.
- A source for the part: for composite a console or player with a
  composite (yellow) cable and its audio (red/white); for S-video an
  S-video cable and the audio; for component a source with a component
  (green/blue/red) cable and its audio. For HDMI a source without copy
  protection (HDCP), for example a computer's HDMI output; the color
  range case needs an RGB source (a computer). The suite asks which TV
  systems you have: a 60 Hz (NTSC) and a 50 Hz (PAL) source, often two
  devices. For composite and S-video it asks whether they output
  240p / 288p; for component and HDMI which modes each outputs (60 Hz:
  480i, 480p, 720p60, 1080i, 1080p60, HDMI also 1080p30; 50 Hz: 576i,
  576p, 720p50, 1080i50, 1080p50, HDMI also 1080p25; 480i/576i component
  only), and runs the cases for each mode. All cases of the 60 Hz source
  run before you are asked to connect the 50 Hz source; cases for what
  you do not have are skipped (SKIP), not failed.
- Only one source connected to the device at a time (Elgato does not
  recommend more: captures can be corrupted). The suite asks you to unplug
  the previous source before you connect the next.
- For the deep test's audio case (composite, S-video, component): a
  steady sound (a constant tone), for example a phone with a 3.5 mm to
  RCA cable. Without it that case is skipped.
- For the program parts: the program installed (the repository's
  installer: `--settings` for the settings window and the text menu,
  `--obs` for the OBS plugin, and OBS itself); a source on composite for
  the OBS picture cases. The installer part needs the driver's source
  folder (`~/gchd-linux`, `~/elgato-gchd`, or `--repo DIR`); its deep case uninstalls
  everything and installs it again, which needs Elgato's
  `GameCaptureSetup*.msi` in the source folder's `firmware/` (to extract
  the firmware again), and is skipped without it.
- A desktop session: a window shows the picture whenever you are asked to
  set the source or watch a change.

## Run it

Get the suite (only this branch):

```sh
git clone --branch tests --single-branch https://github.com/FF-5/gchd-linux.git gchd-tests
```

Then the menu:

```sh
bash gchd-tests/gchd-test
```

or a part directly:

```sh
bash gchd-tests/gchd-test composite fast
bash gchd-tests/gchd-test composite deep
bash gchd-tests/gchd-test all fast
bash gchd-tests/gchd-test composite fast --debug
bash gchd-tests/gchd-test --list
bash gchd-tests/gchd-test all deep --only "signal lost,unplugged while"
```

`--only TEXT,TEXT...` runs only the cases whose title contains one of the
texts (as `--list` shows them; upper and lower case alike); parts and
source modes without such a case are skipped.

## Report

At the end the suite prints a summary: the device (USB ID), driver
version, distribution, kernel, and PASS / FAIL / WARN / SKIP for each
case. Post it in an issue (also when everything passes, for models and
sources the developers cannot test). The full log is in
`~/gchd-test-logs/`, the kernel messages of the whole test in the same
folder (`kernel.log`); attach both when something failed. At the end the
device's serial number and the home directory are removed from both.

## Equipment the developers do not have

Two cases cannot be tested by the developers. If you have the equipment,
the menu item **o** ("Cases that need other testers") explains each one,
links its issue and starts the right test:

- **Original Game Capture HD** (USB `0fd9:0044`, `004e`, `0051`; the
  newer model is `005d`): the deep test of the input your source is on.
- **HDMI 1080i** (a source that outputs 1080i over HDMI without copy
  protection): the HDMI deep test; answer yes to 1080i.

Post the summary in the case's issue, also when everything passes. Other
open test requests (modes, distributions, kernels, OBS versions) are the
repository's issues labeled `needs testing`
(<https://github.com/FF-5/gchd-linux/issues>); each says which part of
the suite to run.

## For development

`--repo DIR [--branch NAME]` installs the driver of a checkout (its
installer, core part) before testing.

`--debug` (the default of the deep test) runs the driver with its
detailed messages (`debug` parameter) and adds the checks that read
them. `--no-debug` (the default of the fast test): those checks are SKIP
and the kernel log is checked for silence instead.
