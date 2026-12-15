# elgato_gchd — Linux driver for the Elgato Game Capture HD

A Linux kernel driver (V4L2, installable with DKMS) for the Elgato Game
Capture HD. The device appears as a standard video capture device
(`/dev/videoN`) that delivers H.264 video, or an MPEG transport stream with
H.264 video and MPEG audio. This is an unofficial driver, not supported by
Elgato.

It supports the Elgato Game Capture HD (USB `0fd9:005d`; the older
revisions `0fd9:0044`, `0fd9:004e` and `0fd9:0051` are recognized but not
tested) with its four inputs: HDMI, component, composite and S-video. The
Game Capture HD60, HD60 S and HD60 Pro are not supported. Tested on Ubuntu
24.04 (kernel 6.8, x86-64).

## Requirements

- Linux with the kernel headers of the running kernel, `make`, `gcc`
- `dkms` (recommended, rebuilds the driver after kernel updates)
- Elgato's "Game Capture" installer for Windows, for the firmware (see Install)
- For viewing and recording: `v4l-utils`, `ffmpeg` (`ffplay`)

## Install

Download the latest release from
<https://github.com/FF-5/gchd-linux/releases> (the source code archive)
and unpack it, or clone the repository:

```sh
git clone https://github.com/FF-5/gchd-linux.git
cd gchd-linux
```

Keep this folder in a location whose path has no spaces (for example
`~/gchd-linux`, not `~/My Files/gchd-linux`): the kernel's build system
cannot build the driver there and stops with "building multiple external
modules is not supported".

1. Download Elgato's "Game Capture" software for Windows
   (`GameCaptureSetup*.msi`) and put the file into the `firmware/`
   folder. The driver needs firmware from it that cannot be distributed
   with the driver.
2. Run the installer (double-click `setup` in the file manager, or in a
   terminal):

   ```sh
   ./setup
   ```

   It always installs the core (the kernel driver) and asks for each
   optional part: the settings programs and the OBS plugin. Without
   asking: `--core` (the core only), `--settings`, `--obs` (the core and
   that part; both may be given), `--all` (everything).

   - **Core (kernel driver):** checks for the firmware in
     `/lib/firmware/gchd/` and extracts it from the installer file when
     missing (it stops if that fails), builds the driver in `build/`,
     installs it with DKMS (when available; the driver is then rebuilt
     after kernel updates), installs the udev rules (remembered settings,
     device name `/dev/elgato-gchd`) and the profile command
     `gchd-profile`, and loads the driver.
   - **Settings programs (optional):** the settings window ("Elgato Game
     Capture HD" among the system settings of the application
     menu, for example *System > Preferences > Hardware*) and the text menu
     `gchd-settings`. Without them the settings are changed with
     `v4l2-ctl` (or in the OBS plugin's properties).
   - **OBS plugin (optional, OBS 28 or later):** looks for the OBS
     installs of the system first and lists them; builds the plugin and
     installs it for the current user, for each one found: OBS from the
     distribution
     (`~/.config/obs-studio/plugins`) and for the OBS Flatpak
     (`com.obsproject.Studio`; built with the Flatpak's SDK, which is
     downloaded once, and installed in
     `~/.var/app/com.obsproject.Studio/config/obs-studio/plugins`).
     Without an OBS it skips the plugin (install OBS, then
     `./setup --obs`); the OBS Snap cannot load it.

   Missing packages (kernel headers, compiler, `dkms`, `7z`, `whiptail`,
   `v4l-utils`, the GTK 3 Python bindings,
   the OBS and FFmpeg development packages, `cmake`) are named and can be
   installed on request.

Remove everything with `./setup --uninstall` (the extracted
firmware too; saved profiles are kept), or one optional part with
`--uninstall --settings` or `--uninstall --obs`.

### Manual installation

Firmware (needs `7z`; the installer is unpacked with your rights, only the
firmware files are installed with `sudo`):

```sh
firmware/extract_firmware_windows path/to/GameCaptureSetup.msi
```

Driver with DKMS, and the udev rule:

```sh
sudo dkms add ./src/driver
VER=$(sed -n 's/^PACKAGE_VERSION="\(.*\)"/\1/p' src/driver/dkms.conf)   # the driver's version
sudo dkms install elgato-gchd/$VER
sudo modprobe elgato_gchd
sudo cp udev-rules/55-elgato-gchd-device.rules udev-rules/56-elgato-gchd-settings.rules /etc/udev/rules.d/
sudo udevadm control --reload
```

OBS plugin: see [`src/obs-plugin/README.md`](src/obs-plugin/README.md).

Firmware files and a build without DKMS: see [`src/driver/README.md`](src/driver/README.md).

## Use

### OBS Studio

Add the source "Elgato Game Capture HD" ([`src/obs-plugin`](src/obs-plugin)),
in OBS from the distribution or the OBS Flatpak. It finds the device by
itself and offers the input, output size and encoder settings in its
properties; *Stretch SD Input* widens the picture to 16:9.

Without the plugin, use OBS's *Media Source*: untick *Local File*, input
`/dev/elgato-gchd`, input format `mpegts`; deinterlacing is in the
source's context menu. The Media Source shows a stretched picture
unstretched (4:3); widen the source in the scene instead.

### Settings

"Elgato Game Capture HD" in the system settings of the application menu
([`src/settings/gchd-settings-gui`](src/settings/gchd-settings-gui))
changes the input, output size, bitrate, picture and audio settings. The
driver remembers them, and changes apply at once, also to a running
capture. Each setting has a short help (the icon next to its name).

Without a desktop, use the text menu
[`src/settings/gchd-settings`](src/settings/gchd-settings) or `v4l2-ctl`
(below).

### Profiles

A profile is a named set of all settings, for example one per console. The
settings window, the text menu and the OBS plugin save, load and delete
profiles (kept per user in `~/.config/elgato-gchd/profiles/`). From a
terminal, with [`gchd-profile`](src/settings/gchd-profile):

```sh
gchd-profile save "PS3 component"     # the current settings
gchd-profile list                     # name and input of each profile
gchd-profile load "PS3 component"
gchd-profile delete "PS3 component"
```

### Command line

Select the input (0 HDMI, 1 component, 2 composite, 3 S-video) and watch
the transport stream with audio:

```sh
v4l2-ctl -d /dev/elgato-gchd -i 2
v4l2-ctl -d /dev/elgato-gchd -v pixelformat=MPEG
ffplay -f mpegts /dev/elgato-gchd
```

Record it:

```sh
ffmpeg -f mpegts -i /dev/elgato-gchd -c copy capture.ts
```

List the settings and the output sizes of the current source, then change
them:

```sh
v4l2-ctl -d /dev/elgato-gchd -l
v4l2-ctl -d /dev/elgato-gchd --list-framesizes=H264
v4l2-ctl -d /dev/elgato-gchd -v width=640,height=480
v4l2-ctl -d /dev/elgato-gchd -c video_bitrate=8000000
```

The bitrate is in bit/s. Interface details:
[`docs/video-output.md`](docs/video-output.md).

### Troubleshooting

The driver logs to the kernel log (`sudo dmesg`) when the device is ready
or disconnected, and otherwise only what it cannot recover from by
itself: an error when it gives up (for example the firmware is missing,
or the device does not start and has to be plugged in again), a warning
when it recovered but you may notice it (the device was reset, or a
capture keeps failing while the driver retries). Losing the signal,
switching sources and mode changes are normal and not logged. To log the
current input, source, output and settings once:

```sh
v4l2-ctl -d /dev/elgato-gchd --log-status
```

For a detailed log (source detection, signal lost, mode changes, every
step of a capture and the steps the driver retried), switch the `debug` parameter on, repeat what went
wrong, and look at `sudo dmesg` (or attach it to a report at
<https://github.com/FF-5/gchd-linux/issues>):

```sh
echo 1 | sudo tee /sys/module/elgato_gchd/parameters/debug
echo 0 | sudo tee /sys/module/elgato_gchd/parameters/debug    # off again
```

If the device stops responding (a capture ends with "device not
responding; resetting it"), the driver resets it on the USB bus, as if it
had been unplugged; the next capture starts it again with the remembered
settings. If it stops responding again within a minute, unplug it and
plug it in again.

## Testing

The repository's `tests` branch holds a hardware test suite: it guides
you through each input (and, in its deep test, the programs), checks the
captured streams and the driver's messages by itself, and writes a
summary to paste into a report. Modes and systems that have not been
tested yet are listed as issues labeled `needs testing`
(<https://github.com/FF-5/gchd-linux/issues>); a report from a device that
can test them is welcome. How to get and run the suite: its README
(`git clone --branch tests --single-branch https://github.com/FF-5/gchd-linux.git gchd-tests`).

How to report a problem and how to contribute:
[`CONTRIBUTING.md`](CONTRIBUTING.md).

## Support the project

Support for more models (the original Game Capture HD revisions and the
Game Capture HD60) needs the devices. Sponsorships through GitHub
Sponsors go towards them and towards test equipment:
<https://github.com/sponsors/FF-5>. Test reports for the modes and
systems labeled `needs testing`, and spare devices on loan, help as
much.

## Documentation

- [`src/driver/README.md`](src/driver/README.md): build, module parameters, remembered
  settings
- [`docs/`](docs/): video output, the device protocol per input

## Authors and credits

Written and maintained by Felipe Fuentes (<https://github.com/FF-5>). The driver,
the programs, the OBS plugin and the documentation were created with the
assistance of AI (Claude by Anthropic) and tested on the device by me.

This driver grew out of the original Game Capture HD project for Linux by
Tolga Cakir and contributors (<https://github.com/tolga9009/elgato-gchd>),
a Linux program that captured from the device and is no longer developed.
Its research into the device and its firmware made this driver possible;
see [`CREDITS.md`](CREDITS.md). That program is not part of this
repository; it remains in the original one.

## Changes

What each version changed: [`CHANGELOG.md`](CHANGELOG.md).

## License

The repository has two license files:

- [`LICENSE`](LICENSE): the GNU General Public License, version 2. The
  kernel driver and everything else in this repository are released under
  it (`MODULE_LICENSE("GPL")`).
- [`LICENSE.MIT`](LICENSE.MIT): the MIT License of the original project
  (copyright Tolga Cakir). Parts of the driver are derived from the
  original project's research and code; the MIT license allows this and
  requires that its copyright and permission notice stay with them.
