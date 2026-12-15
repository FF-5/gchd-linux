# Contributing

Thank you for helping with the driver for the Elgato Game Capture HD.
Reports, test results and pull requests are welcome.

## Reporting a problem

Open an issue at <https://github.com/FF-5/gchd-linux/issues> with:

- the distribution, the kernel (`uname -r`) and the driver's version
  (`modinfo -F version elgato_gchd`);
- the input, the source and its mode (for example "component, 720p60
  from a game console"), and the output size and format you chose;
- what you did, what you expected and what happened;
- the kernel log with the `debug` parameter on while you repeat the
  problem (see "Troubleshooting" in the [README](README.md)):

  ```sh
  echo 1 | sudo tee /sys/module/elgato_gchd/parameters/debug
  # repeat the problem
  sudo dmesg > gchd-dmesg.txt
  echo 0 | sudo tee /sys/module/elgato_gchd/parameters/debug
  ```

Remove anything personal from logs before you attach them (user names in
paths, the computer's name, serial numbers).

Security problems: report them privately through the repository's
"Security" tab, not in a public issue.

## Testing

Issues labeled `needs testing` list modes, models and systems that have
not been tested. The hardware test suite on the `tests` branch runs the
checks and writes a summary; paste the summary (and the log, when a case
fails) into the issue. How to run it: the suite's README.

## Pull requests

- To work on an issue, say so in a comment on it; the maintainer assigns
  it to you. This avoids two people working on the same change.
- Make pull requests against the `dev` branch; `master` holds the
  releases. `AGENTS.md` and `RULES.md` on `dev` describe how the project
  is worked on.
- One change per pull request, with a description of what it changes
  and why, and how it was tested (on the device, or "build only").
- A change to the driver, the programs or the installer comes with the
  logs of its test on the device, so that the result can be checked:
  - the summary and the log of the test suite (the parts the change
    affects; see "Testing" above), or the commands you ran and their
    output;
  - the kernel log with the `debug` parameter on (see "Reporting a
    problem");
  - for a change to the stream, the `ffprobe` output of a recorded
    sample.

  A pull request without logs counts as "build only": it is merged only
  after someone with the device has tested it.
- The driver must build without warnings:

  ```sh
  make -C /lib/modules/$(uname -r)/build M=$PWD/src/driver modules W=1
  make -C /lib/modules/$(uname -r)/build M=$PWD/src/driver clean
  ```

- Scripts must pass `shellcheck`.
- Follow the style of the file you change (the driver uses the kernel's
  C style with the existing indentation).
- A change to how the driver talks to the device describes what the
  device does in return: register values read back, the stream it
  sends, or a log with the `trace_mailbox` parameter. Update the
  matching page in [`docs/`](docs/) in the same pull request; the
  documentation describes what the driver does and must stay true.
- User-visible changes get an entry in [`CHANGELOG.md`](CHANGELOG.md)
  under "Unreleased".
- Documentation is plain, neutral product documentation in US English.

## License

The project is released under the GNU General Public License, version 2
([`LICENSE`](LICENSE)). By contributing you agree that your contribution
is released under the same license. Parts derived from the original
project also carry its MIT notice ([`LICENSE.MIT`](LICENSE.MIT)).
