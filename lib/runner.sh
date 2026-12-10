# SPDX-License-Identifier: GPL-2.0
# shellcheck shell=bash
# Runner of the test suite: output and log, results, questions to the
# tester, the device, captures, the kernel log. Sourced by gchd-test.

# Numbers with a decimal point (measurements, comparisons) in any locale:
# awk and printf would otherwise write and expect "4,0" on machines that
# use a decimal comma.
export LC_ALL=C

B=$'\e[1m'; R=$'\e[31m'; G=$'\e[32m'; Y=$'\e[33m'; C=$'\e[36m'; N=$'\e[0m'

RESULTS=()	# "PASS|FAIL|WARN|SKIP | part | case | text"
PART=		# part running
CASE=		# case running
MODE=fast	# fast or deep
DEBUG=0	# 1: the driver's debug messages on, and the checks that read them (deep test, --debug)
DEV=
LOG=/dev/null
WORK=

log()  { printf '%s\n' "$*" >> "$LOG"; }
say()  { printf '%s\n' "$*"; log "$*"; }

# result PASS|FAIL|WARN|SKIP TEXT
result() {
	local c=$G
	case "$1" in FAIL) c=$R ;; WARN|SKIP) c=$Y ;; esac
	printf '%s[%s]%s %s\n' "$c" "$1" "$N" "$2"
	log "[$1] $2"
	RESULTS+=("$1 | $PART | $CASE | $2")
}

# ------------------------------------------------------------ the tester

# prompt TEXT: an action of the tester (cable, source, program); Enter.
prompt() {
	printf '\n%s>>> %s%s\n    Press Enter when done.' "$B" "$*" "$N"
	read -r _
	log "PROMPT: $*"
	debug_on
}

# replug_usb: the device unplugged and plugged in again, one prompt each
# (one action per prompt); true when it is back.
replug_usb() {
	local t=20
	prompt "Unplug the Elgato's USB cable from the computer now."
	while [ -e "$DEV" ] && [ $t -gt 0 ]; do sleep 0.5; t=$((t - 1)); done
	[ -e "$DEV" ] && result WARN "the device is still there after the unplug prompt"
	prompt "Plug the Elgato's USB cable in again now. The test then waits up to 20 s for the device."
	wait_dev 20
}

# unplug_viewing TITLE: the USB cable pulled while a window shows the
# source; the window is closed before the cable goes back in, and a new
# one opened once the device is back. True when the device is back.
unplug_viewing() {
	local t=20
	viewer_start "$1"
	say "A window '$1' shows the source."
	prompt "Unplug the Elgato's USB cable from the computer now. The window closes."
	while [ -e "$DEV" ] && [ $t -gt 0 ]; do sleep 0.5; t=$((t - 1)); done
	[ -e "$DEV" ] && result WARN "the device is still there after the unplug prompt"
	viewer_stop
	prompt "Plug the Elgato's USB cable in again now. The test then waits up to 20 s for the device and opens a new window."
	wait_dev 20 || return 1
	sleep 2
	viewer_start "$1"
	confirm "A window '$1' shows the source again?"
	viewer_stop
}

# confirm QUESTION: what only the tester can see; y/n and a note.
confirm() {
	local a note
	while :; do
		printf '\n%s??? %s [y/n]%s ' "$B" "$*" "$N"
		read -r a
		case "$a" in y|Y|n|N) break ;; esac
	done
	printf '    Note (optional, Enter to skip): '
	read -r note
	case "$a" in
	y|Y) result PASS "$*${note:+ -- $note}" ;;
	*) result FAIL "$*${note:+ -- $note}" ;;
	esac
}

# ask_yn QUESTION: true for yes (no result recorded).
ask_yn() {
	local a
	while :; do
		printf '%s%s [y/n]%s ' "$C" "$*" "$N"
		read -r a
		case "$a" in y|Y) log "ASKED: $* -> yes"; return 0 ;;
		n|N) log "ASKED: $* -> no"; return 1 ;; esac
	done
}

# Sources and equipment the tester has: have KEY QUESTION (asked once per
# run), needs KEY...: false (and the case SKIP) when one is missing.
declare -A HAVE
have() {
	[ -n "${HAVE[$1]:-}" ] && return 0
	if ask_yn "$2"; then HAVE[$1]=1; else HAVE[$1]=0; fi
}
needs() {
	local k
	for k in "$@"; do
		if [ "${HAVE[$k]:-0}" != 1 ]; then
			result SKIP "needs: $k"
			return 1
		fi
	done
}

# ------------------------------------------------------------ commands

# run COMMAND...: command and output into the log, output on the screen.
run() {
	local r
	log "\$ $*"
	"$@" 2>&1 | tee -a "$LOG"
	r=${PIPESTATUS[0]}
	debug_on
	return "$r"
}

# expect DESCRIPTION REGEX COMMAND...: PASS when the output matches.
expect() {
	local desc=$1 re=$2 out
	shift 2
	log "\$ $*"
	out=$("$@" 2>&1)
	printf '%s\n' "$out" >> "$LOG"
	if printf '%s\n' "$out" | grep -qE "$re"; then
		result PASS "$desc"
	else
		result FAIL "$desc (expected /$re/, got: $(printf '%s' "$out" | tr '\n' ' ' | cut -c1-160))"
	fi
}

# kexpect DESCRIPTION REGEX COMMAND...: expect on the driver's debug
# messages; SKIP without them (fast test, --no-debug).
kexpect() {
	if [ "$DEBUG" != 1 ]; then
		result SKIP "$1 (reads debug messages: deep test or --debug)"
		return 0
	fi
	expect "$@"
}

# check DESCRIPTION CONDITION [VALUES]: PASS when the awk condition holds
# (numbers measured by the suite); VALUES go into the result.
check() {
	if awk "BEGIN { exit !($2) }" 2>/dev/null; then
		result PASS "$1${3:+ ($3)}"
	else
		result FAIL "$1${3:+ ($3)}"
	fi
}

# v CONTROL: a control's value (number only).
v() { v4l2-ctl -d "$DEV" -C "$1" 2>/dev/null | sed -n 's/^[^:]*: \(-\{0,1\}[0-9]*\).*/\1/p'; }
# ctl NAME=VALUE[,...]: set controls (logged).
ctl() { run v4l2-ctl -d "$DEV" -c "$1"; }
# ctl_range CONTROL: "min max default" of a control.
ctl_range() {
	v4l2-ctl -d "$DEV" -l 2>/dev/null | sed -n "s/^ *$1 .*min=\(-\{0,1\}[0-9]*\) max=\(-\{0,1\}[0-9]*\).*default=\(-\{0,1\}[0-9]*\).*/\1 \2 \3/p"
}
# size WIDTH HEIGHT [PIXFMT]: the output size (and format).
size() { run v4l2-ctl -d "$DEV" -v "width=$1,height=$2,pixelformat=${3:-MPEG}"; }
# input N: select an input (0 HDMI, 1 component, 2 composite, 3 S-video).
input() { run v4l2-ctl -d "$DEV" -i "$1"; }
cur_input() { v4l2-ctl -d "$DEV" -I 2>/dev/null | sed -n 's/^Video input *: *\([0-9]\).*/\1/p'; }
cur_size() { v4l2-ctl -d "$DEV" -V 2>/dev/null | sed -n 's#.*Width/Height *: *\([0-9]*\)/\([0-9]*\).*#\1x\2#p'; }

# ------------------------------------------------------------ driver

DEBUG_P=/sys/module/elgato_gchd/parameters/debug
# The driver's debug messages (debug parameter) only with --debug (for
# development): on whenever the driver may have been loaded again; off at
# the end. Without it the driver runs as installed, and every case checks
# that it logged nothing besides its own start and stop.
debug_on() {
	[ "$DEBUG" = 1 ] || return 0
	[ -e $DEBUG_P ] && [ "$(cat $DEBUG_P)" != Y ] && echo 1 | sudo tee $DEBUG_P >/dev/null
	return 0
}
debug_off() {
	[ -e $DEBUG_P ] && echo 0 | sudo tee $DEBUG_P >/dev/null
	return 0
}

# find_dev: the driver's video device into DEV: GCHD_DEV, else the
# installer's link /dev/elgato-gchd, else the first video device of the
# driver (any name).
find_dev() {
	local v
	[ -n "${GCHD_DEV:-}" ] && { DEV=$GCHD_DEV; return 0; }
	[ -e /dev/elgato-gchd ] && { DEV=/dev/elgato-gchd; return 0; }
	for v in /sys/class/video4linux/video*; do
		[ -e "$v/name" ] || continue
		[ "$(basename "$(readlink -f "$v/device/driver")")" = elgato_gchd ] || continue
		DEV=/dev/$(basename "$v")
		return 0
	done
	return 1
}

# wait_dev [SECONDS]: wait for the device (after a replug or reload).
wait_dev() {
	local _
	for _ in $(seq 1 $((${1:-15} * 2))); do
		find_dev && [ -e "$DEV" ] && return 0
		sleep 0.5
	done
	return 1
}

# The device's USB product ID (005d, 0044, 004e, 0051).
# Other Elgato devices (same vendor ID) may be connected: the one the
# driver is bound to, else the first with a Game Capture HD product ID.
usb_id() {
	local d p
	for d in /sys/bus/usb/drivers/elgato_gchd/*:*; do
		[ -e "$d" ] || continue
		cat "$(readlink -f "$d")/../idProduct" 2>/dev/null && return 0
	done
	for d in /sys/bus/usb/devices/*; do
		[ "$(cat "$d/idVendor" 2>/dev/null)" = 0fd9 ] || continue
		p=$(cat "$d/idProduct" 2>/dev/null)
		case "$p" in 005d|0044|004e|0051) echo "$p"; return 0 ;; esac
	done
	echo none
}

driver_version() { modinfo -F version elgato_gchd 2>/dev/null || echo "not installed"; }

# The kernel log: while the suite runs, "dmesg --follow" writes every new
# kernel message to $WORK/kernel.log as it appears (the kernel's buffer
# only has to hold them for a moment, whatever its size); KMARK is a line
# number in that file ("@N"), ksince prints what came after it. The file
# is kept next to the log. Where dmesg cannot follow (very old or minimal
# systems) the kernel log is read directly: by time stamp, or by line
# count ("#N") when it has none (both lose messages once its buffer is
# full). The log is never cleared.
KLOG=
KLOG_PID=
klog_start() {
	local f=$WORK/kernel.log p=$WORK/kernel.pid
	sudo sh -c 'echo $$ > "$1"; exec stdbuf -oL dmesg --follow' sh "$p" > "$f" 2>/dev/null &
	sleep 1
	if [ -s "$f" ] && [ -s "$p" ]; then
		KLOG=$f
		KLOG_PID=$(cat "$p")
	else
		KLOG=
		log "dmesg --follow not available: the kernel log is read directly"
	fi
}
klog_stop() {
	[ -n "$KLOG_PID" ] && sudo kill "$KLOG_PID" 2>/dev/null
	KLOG_PID=
}
# redact_logs: the device's serial number and the home directory are left
# out of the logs and the files next to them (they are pasted publicly).
redact_logs() {
	local f h
	h=$(printf '%s' "$HOME" | sed 's/[]\/$*.^|[]/\\&/g')
	for f in "$LOG" "$WORK"/*; do
		[ -f "$f" ] && [ -w "$f" ] && grep -Iq . "$f" 2>/dev/null || continue
		sed -i -e 's/\(SerialNumber: \).*/\1(removed)/' -e "s|$h|~|g" "$f"
	done
}
KMARK=0
kmark() {
	local l
	if [ -n "$KLOG" ]; then
		sleep 0.3
		KMARK="@$(wc -l < "$KLOG")"
		return
	fi
	l=$(sudo dmesg | tail -1)
	case "$l" in
	\[*\]*) KMARK=$(echo "$l" | sed -n 's/^\[ *\([0-9.]*\)\].*/\1/p'); KMARK=${KMARK:-0} ;;
	*) KMARK="#$(sudo dmesg | wc -l)" ;;
	esac
}
ksince() {
	case "$KMARK" in
	@*) sleep 0.3; tail -n +$((${KMARK#@} + 1)) "$KLOG" ;;
	\#*) sudo dmesg | tail -n +$((${KMARK#\#} + 1)) ;;
	*) sudo dmesg | awk -v t="$KMARK" 'match($0, /^\[ *[0-9.]+\]/) {
		ts = substr($0, 2, RLENGTH - 2) + 0; if (ts > t + 0) print }' ;;
	esac
}
# klast N: the driver's last N kernel messages.
klast() {
	if [ -n "$KLOG" ]; then cat "$KLOG"; else sudo dmesg; fi |
		grep elgato_gchd | grep -v "bulk-IN stats" | tail -"$1"
}
# kmsg: the driver's kernel messages since the mark.
kmsg() { ksince | grep elgato_gchd | sed 's/^\[[^]]*\] //'; }
# kcount REGEX: how many of them match.
kcount() { kmsg | grep -cE "$1"; }
# kmsg_line: the same on one line (a pattern over several messages, in order).
kmsg_line() { kmsg | tr '\n' ' '; }

# Flagged: the driver's warnings and errors (from driver 0.6.11 on, retried
# steps and signal loss are debug messages: normal operation), kernel
# faults and lost stream data in the debug statistics.
DMESG_BAD='keeps failing|could not be started|not responding|recovery to stopped state failed|firmware .*(unavailable|missing|failed)|endpoint 0x8[14] is missing|resubmit failed|V4L2 buffer error|hardware shutdown failed|update failed|ring_dropped=[1-9]|urb_errors=[1-9]|BUG|Oops|WARNING|Call Trace'

# The driver's messages without debug in normal operation: its start and
# stop, the timing parameter's lines; the VIDIOC_LOG_STATUS block (v4l2-ctl
# --log-status, v4l2-compliance) is left out before.
KMSG_QUIET='Elgato Game Capture HD (ready as|released|disconnected)|gchd-(timing|perf|diag)'

# ------------------------------------------------------------ cases

# case_start TITLE / case_end: a case is one step of the log; its kernel
# messages are kept, errors among them flagged.
case_start() {
	CASE=$1
	printf '\n%s=== %s: %s%s\n' "$B" "$PART" "$CASE" "$N"
	log ""
	log "=== $PART: $CASE"
	debug_on
	kmark
	CASE_KMARK=$KMARK
}
case_end() {
	local d bad
	KMARK=$CASE_KMARK
	d=$(ksince)
	log "--- kernel messages"
	printf '%s\n' "$d" | grep -vE "bulk-IN stats|firmware chunk|SCMD (write|interrupt)" >> "$LOG"
	bad=$(printf '%s\n' "$d" | grep -E "$DMESG_BAD" | head -1 | sed 's/^\[[^]]*\] //')
	[ -n "$bad" ] && result WARN "kernel log: $bad"
	# Without debug a working driver writes nothing else.
	if [ "$DEBUG" != 1 ] && [ -z "$bad" ]; then
		bad=$(printf '%s\n' "$d" | awk '/START STATUS/ { st = 1 } !st { print } /END STATUS/ { st = 0 }' | grep -E 'elgato_gchd [0-9]' | grep -vE "$KMSG_QUIET" | head -1 | sed 's/^\[[^]]*\] //')
		[ -n "$bad" ] && result WARN "kernel log without debug: $bad"
	fi
	return 0
}

# ------------------------------------------------------------ captures

# grab FILE SECONDS: read the stream into FILE (no checks).
grab() {
	timeout -k 5 $(($2 + 20)) bash -c \
		"head -c \$(( $2 * 5000000 )) < '$DEV' > '$1' & p=\$!; sleep $2; kill \$p 2>/dev/null; wait \$p" 2>/dev/null
	[ -s "$1" ]
}

# capture SECONDS [WIDTH HEIGHT RATE FIELD] [noaudio] [during=S:COMMAND]
# (RATE: an extended regular expression, e.g. "(60/1|60000/1001)")
# Captures into CAP (file), checks data, audio, decoding, and with the
# numbers the stream (FIELD: tt, progressive, or - for any); CAP_KBPS is
# the measured bitrate.
CAP=
CAP_KBPS=0
capture() {
	local secs=$1 info errs during='' audio=1 a
	shift
	local args=()
	for a in "$@"; do
		case "$a" in
		noaudio) audio=0 ;;
		during=*) during=${a#during=} ;;
		*) args+=("$a") ;;
		esac
	done
	CAP="$WORK/$(echo "$PART-$CASE" | tr -c 'A-Za-z0-9-' '_' | cut -c1-60)-$RANDOM.ts"
	say "capturing ${secs}s"
	local dp=
	if [ -n "$during" ]; then
		( sleep "${during%%:*}"; log "during capture: ${during#*:}"; eval "${during#*:}" >> "$LOG" 2>&1 ) &
		dp=$!
	fi
	grab "$CAP" "$secs"
	# Only this capture's helper (other background jobs, e.g. the kernel
	# log follower, run until the end).
	[ -n "$dp" ] && wait "$dp"
	if [ ! -s "$CAP" ]; then
		say "  no data; once more (the source may still be starting)"
		grab "$CAP" $((secs + 10))
	fi
	if [ ! -s "$CAP" ]; then
		result FAIL "capture: no data"
		CAP_KBPS=0
		# What the driver says (also when the test is stopped later).
		log "--- no data: device state and the driver's last messages"
		v4l2-ctl -d "$DEV" -I -V -C video_bitrate,video_bitrate_mode,stretch_sd_input >> "$LOG" 2>&1
		klast 40 >> "$LOG"
		return 1
	fi
	info=$(ffprobe -v error -select_streams v:0 -show_entries \
		stream=codec_name,width,height,field_order,r_frame_rate,display_aspect_ratio \
		-of default=nw=1 "$CAP" | head -6 | tr '\n' ' ')
	errs=$(ffmpeg -v error -i "$CAP" -f null - 2>&1 | wc -l)
	# Bitrate over the stream's own duration (the capture's first second
	# is the device starting, without data).
	CAP_KBPS=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$CAP" |
		awk -v b="$(stat -c %s "$CAP")" -v s="$secs" '{ d = $1 + 0 } END { if (d < 1) d = s; printf "%d", b * 8 / 1000 / d }')
	log "capture: $(stat -c %s "$CAP") bytes, ~$CAP_KBPS kbit/s; $info; decode errors $errs"
	say "  $info ~$CAP_KBPS kbit/s, decode errors $errs"
	if [ $audio = 1 ]; then
		ffprobe -v error -select_streams a:0 -show_entries stream=codec_name -of csv=p=0 "$CAP" |
			grep -q mp2 || result FAIL "capture: no audio stream"
	fi
	if [ ${#args[@]} -ge 4 ]; then
		local ok=1
		# The frame rate may be a pattern, e.g. (60/1|60000/1001).
		echo "$info" | grep -q "width=${args[0]} " || ok=0
		echo "$info" | grep -q "height=${args[1]} " || ok=0
		echo "$info" | grep -qE "r_frame_rate=${args[2]} " || ok=0
		[ "${args[3]}" = - ] || echo "$info" | grep -q "field_order=${args[3]}" || ok=0
		if [ $ok = 1 ]; then
			result PASS "stream ${args[0]}x${args[1]} ${args[2]} ${args[3]}"
		else
			result FAIL "stream: expected ${args[0]}x${args[1]} ${args[2]} ${args[3]}, got: $info"
		fi
	fi
	[ "$errs" -gt 20 ] && result WARN "capture: $errs decode errors"
	return 0
}

# viewer_start TITLE / viewer_stop: a window with the stream, reopened when
# the capture restarts.
VSTOP=
VIEWER=
# ffplay reads up to 5 MB to analyze the stream before it shows anything
# and then plays from the start of that data: at 11 Mbit/s the picture
# stays about 3.5 s behind. With a short analysis (1 MB, 1 s) and no
# extra buffering it follows the source within about a second.
VIEWER_OPTS="-probesize 1000000 -analyzeduration 1000000 -fflags nobuffer -flags low_delay -framedrop"
viewer_start() {
	VSTOP=$WORK/viewer-stop
	rm -f "$VSTOP"
	( while [ ! -e "$VSTOP" ]; do
		# shellcheck disable=SC2086
		ffplay -loglevel error -autoexit $VIEWER_OPTS -window_title "$1" -f mpegts "$DEV" >/dev/null 2>&1
		sleep 1
	  done ) &
	VIEWER=$!
	sleep 3
}
# The window is closed; a viewer that does not end within 3 s (seen after
# the stream restarted) is killed, so the test never waits for it.
viewer_stop() {
	local t=6
	[ -n "$VIEWER" ] || return 0
	touch "$VSTOP"
	pkill -f "ffplay .*-window_title" 2>/dev/null
	while pgrep -f "ffplay .*-window_title" >/dev/null && [ $t -gt 0 ]; do
		sleep 0.5; t=$((t - 1))
	done
	pkill -KILL -f "ffplay .*-window_title" 2>/dev/null
	wait "$VIEWER" 2>/dev/null
	VIEWER=
	sleep 2
}

# ------------------------------------------------------------ report

# summary: the results and the system, to paste into an issue.
summary() {
	local p f w s
	p=$(printf '%s\n' "${RESULTS[@]}" | grep -c '^PASS')
	f=$(printf '%s\n' "${RESULTS[@]}" | grep -c '^FAIL')
	w=$(printf '%s\n' "${RESULTS[@]}" | grep -c '^WARN')
	s=$(printf '%s\n' "${RESULTS[@]}" | grep -c '^SKIP')
	{
		echo
		echo "=== gchd-test summary"
		echo "test: $RUN_NAME ($MODE)${ONLY:+, only \"$ONLY\"}"
		echo "device: USB 0fd9:$(usb_id); driver: $(driver_version)"
		echo "system: $(. /etc/os-release 2>/dev/null; echo "${PRETTY_NAME:-unknown}"), kernel $(uname -r) $(uname -m)"
		echo "suite: $SUITE_VERSION"
		[ -n "${BUILT:-}" ] && echo "built: $BUILT"
		printf '%s\n' "${RESULTS[@]}"
		echo "PASS: $p  FAIL: $f  WARN: $w  SKIP: $s"
	} | tee -a "$LOG"
	echo
	echo "Log: $LOG"
	[ -n "$KLOG" ] && echo "Kernel messages of the whole test: $KLOG"
	return 0
}

# installer_in DIR: the installer of a driver checkout or download
# (setup; install-driver.sh up to 1.0.0); nothing when there is none.
installer_in() {
	local f
	for f in setup install-driver.sh; do
		[ -f "$1/$f" ] && { echo "$1/$f"; return 0; }
	done
	return 1
}
