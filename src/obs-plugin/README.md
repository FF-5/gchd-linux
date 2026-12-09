# OBS source "Elgato Game Capture HD"

An OBS Studio source for the Elgato Game Capture HD with the `elgato_gchd`
driver. It finds the device by itself, captures video and audio from the
driver's video device and offers the device settings in the source
properties.

## Behavior

- **Device:** the first video device of the `elgato_gchd` driver; found
  again after unplugging and plugging in.
- **Video and audio:** the MPEG transport stream of the device is decoded
  with FFmpeg (H.264 video, MPEG audio) and passed to OBS with common
  timestamps. Size changes of the source (for example between NTSC and
  PAL) are followed without a restart.
- **Deinterlacing:** OBS deinterlacing, set to Yadif 2x, top field first
  when the source is created (Deinterlacing in the source's context menu).
- **Properties:** input (HDMI, component, composite, S-video), output
  size (composite and S-video: 720x480 NTSC / 720x576 PAL, 640 × 480,
  480 × 360; HDMI and component: the sizes the source allows, as the
  driver lists them, source size first), bitrate, stretch of SD input
  (composite and S-video), "H.264 Level 3.1" (HDMI and component, with a
  480p, 576p or 720p source), HDMI
  color range (Standard, Expanded), brightness, contrast, saturation, hue,
  audio gain (analog inputs, −12 … +12 dB); each with a short help (the
  icon next to its name). The H.264 profile and level are otherwise
  automatic (the driver's default). They are the driver's settings, shared with the
  settings window and other programs: the properties show the device's
  values when they open and follow changes made elsewhere (checked every
  1.5 s). A change in the dialog is applied to the device 0.5 s after the
  last edit, so the preview shows it while the dialog is open (a moved
  slider is applied once it rests for 0.5 s; OBS does not tell a plugin
  when a slider is released); Cancel sets the values from before the
  dialog again. Changes are remembered by the driver. Only values that
  differ from the device are sent, so values the dialog still shows from
  before never overwrite a change made elsewhere. A change of input
  shows the output size the driver keeps for it; a change of output size,
  input, source mode or "H.264 Level 3.1" shows the bitrate the driver
  keeps for that output mode (the picture encoded; read from its module
  parameters, the source mode from `VIDIOC_G_DV_TIMINGS`); it is not sent:
  the driver loads it itself.
- **Profiles:** the "Profiles" group of the properties loads, saves and
  deletes profiles (named sets of all settings, shared with the settings
  window and text menu; the driver's `gchd-profile` command, installed
  with the core). In the Profile field choose a saved profile or type a
  new name; Load applies the profile at once, Save saves the current
  settings under the name, Delete removes the profile. Replacing a saved
  profile and deleting ask first; an error is shown in a message box.
- **Bitrate:** one slider in Mbit/s: below 10.00 variable (VBR, shown as
  the average, half the bitrate), from 10.00 constant (CBR), up to the
  highest bitrate of the output mode
  ([`docs/encoder.md`](../../docs/encoder.md#4-bitrate)). 480 × 360 is VBR
  only. The mode follows the slider and is sent with the bitrate.
- **No signal:** when no pictures arrive for 0.5 s and the driver reports
  no signal on the selected input (another input chosen, the source
  switched off), the source shows a black picture of the last size
  instead of the last picture. A setting change (encoder restart) keeps
  the last picture.
- **Stretch SD input** (widens the picture to 16:9):
  the device keeps the picture size and stores a 16:9 sample aspect ratio
  in the stream; players that
  follow it show the picture stretched. OBS does not use the aspect ratio,
  so the source widens a stretched picture itself (720 × 480 → 872 × 480,
  720 × 576 → 1048 × 576). Other pictures are passed as they are.
- **Log:** the picture size, the stream's sample aspect ratio and the size
  shown are logged when they change (`[gchd] picture ...`).
- **Capture device on/off:** the device captures while the source is shown
  anywhere in OBS: in the program or preview, in a projector or multiview,
  in another scene that is shown, or in the preview of its properties
  window. It switches off when none of them shows it.

The source uses the video device exclusively while it captures; other
programs cannot capture from the device at the same time.

## Build and install

The plugin needs OBS 28 or later. The installer of the repository
installs it (`./install-driver.sh --obs`) for each OBS install it finds:
OBS from the distribution, the OBS Flatpak, or both (the OBS Snap cannot
load plugins from outside). It shows the OBS version it builds for, stops
when the development files belong to another OBS version than the
installed OBS (a plugin built for another version does not load), and
reports functions the build finds deprecated in that OBS.

### OBS from the distribution

The development files of the installed OBS (the same version), of OBS (libobs, the frontend API), FFmpeg
(libavformat, libavcodec, libavutil), the SIMD Everywhere headers
(needed by OBS's development files) and Qt 6 Widgets (the profile
question boxes, the Qt of OBS), a C and C++ compiler, `cmake` and
`pkg-config` (Debian and Ubuntu: `libobs-dev`, `libsimde-dev`,
`libavformat-dev`, `libavcodec-dev`, `libavutil-dev`, `qt6-base-dev`,
`g++`; other distributions have equivalent packages).

```sh
cmake -S src/obs-plugin -B build/obs-plugin -DCMAKE_BUILD_TYPE=Release
cmake --build build/obs-plugin
cmake --install build/obs-plugin
```

The plugin is installed for the current user in
`~/.config/obs-studio/plugins/obs-elgato-gchd/bin/64bit/`.

### OBS Flatpak

The plugin is built inside the Flatpak, with its SDK, so that it uses the
Flatpak's libraries. Install the SDK the OBS Flatpak names (once):

```sh
flatpak install flathub runtime/$(flatpak info -m com.obsproject.Studio | sed -n 's/^sdk=//p')
```

Build and install, from the repository's folder:

```sh
flatpak run --devel --command=sh --filesystem="$PWD" com.obsproject.Studio -c '
  export PKG_CONFIG_PATH=/app/lib/pkgconfig:/app/share/pkgconfig
  cmake -S src/obs-plugin -B build/obs-plugin-flatpak -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/app &&
  cmake --build build/obs-plugin-flatpak && cmake --install build/obs-plugin-flatpak'
```

The plugin is installed in
`~/.var/app/com.obsproject.Studio/config/obs-studio/plugins/obs-elgato-gchd/bin/64bit/`.
In the Flatpak the plugin runs `gchd-profile` and reads the driver's
settings on the host (`flatpak-spawn --host`), so the driver's core part
must be installed on the system as usual.

Restart OBS and add the source "Elgato Game Capture HD".
