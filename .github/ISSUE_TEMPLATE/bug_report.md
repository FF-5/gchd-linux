---
name: Problem report
about: Something does not work as described
labels: bug
---

## System

- Distribution and version:
- Kernel (`uname -r`):
- Driver version (`modinfo -F version elgato_gchd`):
- Device (`lsusb -d 0fd9:`):

## Source

<!-- Input (HDMI, component, composite, S-video), the source and its
mode (for example "component, 720p60 from a game console"), and the
output size and format you chose. Only one source connected. -->

## What happened

<!-- What you did, what you expected, and what happened instead. -->

## Logs

<!-- Required: the kernel log with the debug parameter on while you
repeat the problem:

  echo 1 | sudo tee /sys/module/elgato_gchd/parameters/debug
  # repeat the problem
  sudo dmesg > gchd-dmesg.txt
  echo 0 | sudo tee /sys/module/elgato_gchd/parameters/debug

Attach gchd-dmesg.txt, and the output of
  v4l2-ctl -d /dev/elgato-gchd --log-status
Remove anything personal (user names in paths, the computer's name,
serial numbers). -->
