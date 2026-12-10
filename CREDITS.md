# Credits

People and projects whose work this driver builds on. The driver grew out
of the original Game Capture HD project for Linux
(<https://github.com/tolga9009/elgato-gchd>), a Linux program that
captured from the device; its research into the device made this driver
possible.


## Persons

* Tolga Cakir [@tolga9009](https://github.com/tolga9009)  
Started the original project and wrote its program: the USB protocol of
the device, loading its firmware, the encoder setup and the first
supported inputs. That program was the starting point for this kernel
driver; parts of this driver are derived from its
research and code (MIT license, [`LICENSE.MIT`](LICENSE.MIT)).

* Scott Dossey [@seveirein](https://github.com/seveirein)  
Overhauled the original program and added support for the newer Game Capture
HD revision (`0fd9:005d`), the model this driver supports, together with
the detection of the input source and its mode, component and composite
capture, 1080i and the color space detection. His work on the internal
structure of the device, and his firmware extraction script (the origin of
`firmware/extract_firmware_windows`), are the base of this driver's support
for these inputs.

* Stian Øby Johansen [@StianOby](https://github.com/StianOby)  
Spread the word about the original project and wrote guides for it,
helping it reach the Linux users of the device.


## Projects

* Project: gamecapture <https://github.com/elgatosf/gamecapture>  
Copyright (c) 2012-14, Elgato Systems. All Rights Reserved.  
License (MIT) <https://github.com/elgatosf/gamecapture/blob/master/LICENSE>  
Elgato's open-source components for the Game Capture HD (the interface of
its Windows capture filter), listed by the original project among its
influences; this driver contains no code from them.
