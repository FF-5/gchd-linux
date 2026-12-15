# RULES — how the project is worked on

**Development file.** `AGENTS.md`, `RULES.md`, `TASK.md` and `tools/` are
on `dev` only; they never reach `master` (rule B2).

These rules apply to everyone, human or AI, who changes the kernel driver
(`src/driver/`), the OBS plugin (`src/obs-plugin/`), the settings programs
(`src/settings/`), the installer or the documentation (`docs/`). Read them
before starting and check them again before every commit.

## A. Starting a piece of work

1. Open work is tracked in the repository's issues. `TASK.md` holds the
   task being worked on now, if any, and the maintainer comments.
2. **Read `TASK.md` completely, including the maintainer comments at the
   bottom.** The comments override the rest of `TASK.md`.
3. **The "Maintainer comments" section belongs to the maintainer.** Never
   add to it. Move what lasts to the right place (`RULES.md` for how to
   work, an issue for open work, `CHANGELOG.md` for what a version
   changes, the task's "Findings"), then **empty the section in the same
   push**, so the next comment can be pasted without deleting the old one.
4. Start from the current `dev`:
   `git fetch origin && git checkout -b <branch> origin/dev`. Branch
   names: `feat/…`, `fix/…`, `docs/…`, `refactor/…`, `ci/…`.
5. State the acceptance criteria in your own words. If you cannot, the
   task is not ready: ask instead of guessing.

## B. Branches and files

1. **Branches:**

   | Branch | Content | Merged into |
   |---|---|---|
   | `master` | Releases. Only the maintainer changes it. | — |
   | `dev` | Integration branch; base of every work branch. | `master`, by the maintainer |
   | work branches | One per task or pull request, from `dev`. | `dev` (`--no-ff`) |
   | `tests` | The hardware test suite (separate history). | never |

2. **Development files never reach `master`:** `AGENTS.md`, `RULES.md`,
   `TASK.md` and `tools/`. A release is prepared on a branch
   `release/<version>` made from `master`, which merges `dev` without
   them, and goes to `master` through a pull request that the maintainer
   merges:

   ```sh
   git checkout -B release/<version> origin/master
   git merge --no-ff --no-commit origin/dev   # conflicts on development files are expected
   git rm -rqf --ignore-unmatch AGENTS.md RULES.md TASK.md tools && rm -rf AGENTS.md RULES.md TASK.md tools
   git status --short                         # no other conflicts may be left
   git commit -m "gchd-linux <version>"
   git ls-tree -r --name-only HEAD | grep -E '^(AGENTS|RULES|TASK)\.md$|^tools/' && echo "ERROR: development file in the release"
   git push -u origin release/<version>
   ```

   The `grep` must print nothing. When `dev` changed a development
   file, the merge reports a modify/delete conflict for it; the `git rm`
   line resolves it. Any other conflict is a real one and is resolved by
   hand. Because the branch starts from `master`, the pull request itself
   has no conflicts. Before the branch, the
   version is set on `dev` (`dkms.conf`, `CHANGELOG.md`). After the
   merge, the release workflow (`.github/workflows/release.yml`) creates
   the tag `v<version>` and the GitHub release, with the version's
   section of `CHANGELOG.md` as the notes. The build workflow checks
   `master` and pull requests to it for development files. `master` holds the product
   (driver, OBS plugin, settings programs, installer, udev rules,
   firmware script, `docs/`, READMEs, changelog, credits, licenses),
   `CONTRIBUTING.md` and `.github/` (GitHub reads them from the default
   branch). Nothing shipped refers to the development files, except
   `CONTRIBUTING.md`, which points contributors to them on `dev`.
3. The test suite lives on `tests` and is never merged. It has its own
   README and version.
4. **Files from the original project** may be edited. Keep the credits to
   the original authors (`CREDITS.md`, README) and the original MIT
   copyright and permission notice (`LICENSE.MIT`): the MIT license
   requires them.
5. Never commit directly to `master`. Never force-push `dev` or `master`.
   Never rewrite published history.
6. One work branch per task. Merge into `dev` only when the task is done
   (section F). Before merging, read the diff of the whole branch against
   `dev` again.
7. Delete a work branch once it is merged or abandoned. If you cannot
   delete remote branches, list them for the maintainer in `TASK.md`.

## C. Documentation

The documentation (`docs/`, `src/*/README.md`, `README.md`,
`CONTRIBUTING.md`) is product documentation.

1. **The documentation is the reference** for the device protocol and the
   driver. It describes the device's communication protocol (every
   command and register and what it does) and what the driver's code
   does. Only what is verified on the device or in the driver source is
   documented; an operation whose effect is not known is named as such,
   not guessed.
2. Neutral, third-person, factual wording: no first person, no
   recommendations, no opinions.
3. It does not describe how results were found: no development history,
   branches, tasks, analysis process, other drivers or applications, or
   statements from discussions.
4. No links to development files.
5. Register, command and constant names match the driver
   (`gchd_protocol.h`, `gchd_mailbox.h`, `gchd_transcoder_fields.h`).
6. Open questions go to issues, not to the documentation.
7. **American English (en-US) everywhere:** driver source (comments, log
   messages), programs, documentation, development files, the test suite,
   tools, commit messages and issues (color, gray, behavior, license,
   analyze, initialize, signaled, canceled, labeled). Names from
   standards keep the standard's spelling (H.264 syntax elements such as
   `colour_primaries`).
8. **Sequences are named after what the driver does**, never after a user
   action or a situation: a sequence is named after the driver step that
   writes it (input selection, source detection, capture start) and its
   function.
9. **Tables where they read better.** A sequence of commands or register
   writes is a table (step, register or command, value, purpose). A
   paragraph with many values becomes a table only where that is easier
   to read.
10. **Each fact in one place.** `docs/README.md` is short: what the
    documents are, the notation, an index. Shared material (transport,
    SCMD, enable register, front end, encoder fields) has one page and is
    linked from the input pages.
11. **The top-level `README.md` is for users:** what the repository is
    and how to install and use it. It keeps its structure, has no
    "Status" section, and gives no setting details (values, sizes, rates)
    that the programs show themselves, except where a terminal command
    needs them.
12. **Help texts and labels say what a setting does**, nothing else: no
    sources, devices or users it is meant for, no conditions, no reasons.
    Window and menu titles name the window ("Settings"). The OBS plugin,
    the settings window and the text menu use the same text.

## D. Changes to how the driver talks to the device

1. **Every protocol operation is backed by evidence from the device:**
   register values read back, the stream it sends, or a log taken with
   the driver's `trace_mailbox` parameter. Do not invent register
   writes, values, delays or orderings. Name the evidence in the commit
   message or pull request, never in code comments.
2. **Do not "simplify" sequences.** Repeated writes, reads whose values
   are not used, unusual orderings and transitions that differ by
   direction (for example 480i → 240p and 240p → 480i) stay as they are
   unless the device shows that a change works.
3. Change one protocol detail at a time, and keep a capture from before
   and after the change.
4. **Refactors do not change behavior.** Prove it with the tools in
   `tools/`: `compare-objs` (identical machine code and data) or, when
   a change of idiom changes the machine code, `compare-mailbox-ops`
   (identical USB operations per function). Name the tool and its result
   in the commit message.
5. Session values (`0900:0014`, `0900:001C`, `0900:01B0`) are read and
   restored, never hard-coded.
6. **Order of work across inputs:** composite and S-video first (480i,
   240p, 576i, 288p), then component (all resolutions), HDMI last; within
   an input, 480i first. A mode is debugged only when the simpler modes
   before it work. Resolution changes (480i ↔ 240p, 576i ↔ 288p, HDMI mode
   changes) are tested as soon as the modes on both sides work.

## E. Kernel code

1. The module builds **without warnings** with `W=1` against the Linux 6.8
   headers (Ubuntu 24.04) and the current distribution kernels:
   `make -C <kernel headers> M=$PWD/src/driver modules W=1`.
2. No H.264 decoding, scaling or deinterlacing in the kernel.
3. No `msleep()` or blocking USB calls in URB completion handlers or while
   a spinlock is held. Control transfers only from process context.
4. Every wait on the device has a timeout and an error message naming the
   step.
5. Unplugging the device at any time must not cause an oops.
6. **No magic numbers in protocol code.** Requests, banks, registers,
   ports, devices, SCMD values and bit masks are named in
   `gchd_protocol.h`; encoder fields in `gchd_transcoder_fields.h`.
   Device registers without a known role stay hex literals behind the
   device access macro; never add names that only restate a number. Names
   follow `docs/commands.md` and never encode guesses.
7. Repeated USB operations go through `gchd_mailbox.h`. Macros may return
   from the caller only if they belong to its documented family
   (`GCHD_*_W`, `GCHD_*_R`, `GCHD_*_RX`, `GCHD_BRIDGE_*`, `GCHD_TC_SET`,
   `GCHD_TRY`). No local helper macros in `.c` files.
8. Diagnostics stay behind module parameters (`debug`, `trace_mailbox`)
   or `dev_dbg`. With `debug` off, a working driver logs only its start
   and stop.
9. `PACKAGE_VERSION` in `src/driver/dkms.conf` follows the release
   version (`MAJOR.MINOR.PATCH`); the maintainer sets it for a release.
10. **Code comments describe only the code and what it does.** Sources
    and reasons for protocol details go in commit messages (D1).

## F. Definition of done

A task or pull request is merged into `dev` only when:

1. The module builds cleanly (E1), the OBS plugin builds, and changed
   scripts pass `shellcheck`.
2. The acceptance criteria are met on the device, or the task is marked
   "build-only" or "docs-only". Hardware results come from people with the
   device (section H) and are shown by logs: the suite's summary and log
   (or the commands and their output) and the kernel log with `debug` on.
   A result without a log does not count.
3. A change to the streamed data has a TS sample that decodes with
   `ffmpeg -v error -i sample.ts -f null -` without errors, and `ffprobe`
   reports the expected size, frame rate and field order.
4. The documentation matches the code (section C).
5. User-visible changes have an entry in `CHANGELOG.md` under
   "Unreleased".
6. The issue is updated or closed, and `TASK.md` is emptied for the next
   task (keeping the maintainer comments section).

## G. Installer and programs

1. **Distribution independent:** the installer and the programs work on
   any common distribution. Use only tools that exist everywhere (bash,
   coreutils, udev, DKMS where present, the distribution's package
   manager); name packages per package manager (apt, dnf, pacman, zypper)
   and say which package is missing when it cannot be installed
   automatically; no hard-coded paths or versions of one distribution.
2. The firmware is not distributed with the project. The installer and
   the documentation only describe how a user obtains it.

## H. Tests

1. **Hardware tests are run by people who have the device**, with the
   suite on the `tests` branch (or a test written for one issue). Agents
   cannot test on the device: give the exact steps in the issue or pull
   request and wait for the result.
2. **The suite tests correct function**, not bugs: what the driver and
   the programs must do, for every user.
   - **Features only:** a case checks what a feature does (a setting
     changes the stream or the picture, a program sets the value), never
     how it looks or feels (layout, window sizes, wording, how quickly a
     slider reacts).
   - **Fast and deep:** the fast test checks the driver only (its core
     and capture on every input) with `debug` off and expects no driver
     messages besides start and stop. The deep test also checks the
     programs (settings window, text menu, OBS plugin, installer), with
     `debug` on; checks that read debug messages SKIP without them.
3. **A reported problem is a bug.** Its fix is checked with a test of only
   that problem; no suite case is added for it. Do not ask a tester to run
   parts of the suite again (also not with `--only`); the full suite runs
   again when the code stops changing.
4. **A test never bends to a result.** It states what the feature must do.
   A failing check is a finding to investigate in the driver, not in the
   expectation. An expectation changes only when it was wrong (a misread
   specification), and the commit says why. What cannot be measured (an
   unsuitable source) is SKIP with the reason, never PASS. Tests work on
   any machine (locale, distribution).
5. **One source connected at a time.** More than one connected source can
   corrupt captures. Every test asks the tester to unplug the previous
   source and connect the next before it selects another input; an input
   without a source is tested with nothing connected.
6. **One action per prompt:** unplug or connect one cable, change one
   setting on the source, press one button, plug the device in again. A
   change of source is two prompts. Several actions in one prompt only
   when they cannot be separated, and then numbered. After each prompt
   the test checks what it can (the device disconnected, a signal
   present). Each prompt says when to act ("now") and what the test does
   next (waits N s, opens or closes a window). A test that waits shows a
   countdown.

## I. Working practice

1. Small commits, each with a clear "why" in the message.
2. If an assumption turns out to be wrong, stop and write it down in the
   task's "Findings" before continuing.
3. If a task grows beyond its acceptance criteria, split it: open an
   issue for the rest instead of widening the branch.
4. Do not copy statements from task descriptions or discussions into the
   documentation; verify them on the device or in the code first.
5. No personal details (user names, home paths, computer names, serial
   numbers) in code, documentation, logs or commits.
