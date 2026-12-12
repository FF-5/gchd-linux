# AGENTS.md — instructions for coding agents

**Development file** (on `dev` only, RULES B2).

This repository develops `elgato_gchd`, a Linux V4L2 kernel driver (C,
DKMS, `src/driver/`) for the Elgato Game Capture HD, an OBS source
plugin (`src/obs-plugin/`), settings programs (`src/settings/`), an
installer (`setup`) and the product documentation (`docs/`).
The documentation is the reference for the device protocol and the
driver.

## Start of every session

1. `git fetch origin`, then check out the branch named in `TASK.md`, or
   `origin/dev` if none. The maintainer may edit `TASK.md` on GitHub;
   pull before working.
2. Read, in this order:
   1. **`RULES.md`** — binding; check it again before every commit.
   2. **`TASK.md`** — the current task, its acceptance criteria, and at
      the end the **maintainer comments**, which override the rest.
   3. The open issues of the repository, for context and priorities.
3. Act on the maintainer comments first, then empty that section in the
   same push (RULES A3).

## Branches

| Branch | Content |
|---|---|
| `master` | Releases; maintainer only |
| `dev` | Integration branch; development files (`AGENTS.md`, `RULES.md`, `TASK.md`, `tools/`) |
| work branches | One per task, from `dev`, merged back with `--no-ff` |
| `tests` | Hardware test suite (separate history, never merged) |

## Checks before every commit

```sh
# driver: no warnings
make -C /lib/modules/$(uname -r)/build M=$PWD/src/driver modules W=1
make -C /lib/modules/$(uname -r)/build M=$PWD/src/driver clean

# scripts
shellcheck setup firmware/extract_firmware_windows src/settings/gchd-settings src/settings/gchd-profile

# OBS plugin (needs the libobs development files)
cmake -S src/obs-plugin -B /tmp/obs-build && cmake --build /tmp/obs-build
```

Without the running kernel's headers, use any installed
`/usr/src/linux-headers-*` directory (Ubuntu:
`apt-get install linux-headers-<version>-generic`).

Refactors are proven identical with `tools/compare-objs` or
`tools/compare-mailbox-ops` (see `tools/README.md`, RULES D4).

## Hardware tests

Agents cannot run the device. Testing is done by the maintainer or by
contributors, with the suite on the `tests` branch or with steps written
for one issue (RULES H). Write those steps exactly: every command, the
expected result, one physical action per prompt. Results come back in
the maintainer comments of `TASK.md`, in the issue or in the pull
request. Accept a hardware result only with its logs (RULES F2) and ask
for them when they are missing. Read all of it, including kernel log
lines.

## Never

- Commit to `master`, force-push, rewrite published history, or merge
  development files into `master`.
- Add to the maintainer comments in `TASK.md`.
- Invent protocol operations or values without evidence from the device
  (RULES D1).
- Put personal details (names, home paths, computer names, serial
  numbers) in code, docs, logs or commits.
- Distribute the device firmware.
- Open pull requests, issues or comments unless the maintainer asks.
