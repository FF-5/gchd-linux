# tools

**Development files** (on `dev` only, RULES B2). Run them from the root of
a checkout. Scripts that build the driver need kernel headers (`KDIR`,
default: the running kernel's, else the newest
`/usr/src/linux-headers-*-generic`).

| Script | Purpose |
|---|---|
| `compare-objs.sh [--relaxed] [--alias old=new] [OLD] [NEW\|WORKTREE]` | Builds the driver at two revisions (default: `origin/dev` and the working tree) and compares machine code and data. Identical output proves a refactor does not change behavior. `--relaxed` compares only call targets and constants per function. |
| `compare-mailbox-ops.py [--alias old=new] [OLD] [NEW\|WORKTREE]` | Compares the mailbox and USB operations of every function from the preprocessed source, for changes of idiom where the machine code differs. |
| `fuzz/run.sh REPO [SECONDS] [small\|full]` | Fuzzes the transport-stream parser (`gchd_ts()`, `gchd_ts_out()`, the frame buffer) in user space with libFuzzer, AddressSanitizer and UndefinedBehaviorSanitizer. `small` (default) uses a 64 KiB frame limit and a 4-frame buffer so the limits are reached; `full` uses the driver's sizes. Needs clang with libFuzzer (`libclang-rt-18-dev` on Ubuntu 24.04). |
| `debug-kernel.sh build\|install\|remove` | Builds a debug kernel (kernel.org 6.8.12 with the running kernel's configuration; KASAN, lockdep, UBSAN, kmemleak, object debugging), installs it next to the usual kernel and boots it once; `remove` uninstalls it. |
| `stream-restart.c DEVICE ROUNDS BUFFERS` | Starts streaming, dequeues BUFFERS buffers and stops, ROUNDS times on one open file handle (mmap I/O). Build: `gcc -O2 -o stream-restart tools/stream-restart.c`. |
