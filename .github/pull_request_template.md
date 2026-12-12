## What and why

<!-- What the change does and why. Link the issue: "Fixes #N". -->

## How it was tested

<!-- Device revision (lsusb), input, source and mode, output size;
distribution and kernel (uname -r). Or "build only". -->

## Test logs

<!-- Attach or paste:
- the test suite's summary and log (the parts the change affects), or
  the commands you ran and their output;
- the kernel log with the debug parameter on;
- for a change to the stream: the ffprobe output of a recorded sample.
A pull request without logs counts as "build only" (CONTRIBUTING.md). -->

## Checklist

- [ ] The driver builds without warnings (`W=1`)
- [ ] Changed scripts pass `shellcheck`
- [ ] `docs/` matches the change
- [ ] `CHANGELOG.md` has an entry under "Unreleased" (user-visible changes)
