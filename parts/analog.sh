# SPDX-License-Identifier: GPL-2.0
# shellcheck shell=bash
# Cases of the analog SD inputs (composite, S-video): AIN is the input
# number, ANAME its name; the part files set them in their setup.

AIN=2
ANAME=Composite
BASE=		# 480i (NTSC source) or 576i (PAL source)
SRC=		# the source's mode as last asked for
CBR_KBPS=0

# Stream of a source mode at the standard size: "WIDTH HEIGHT RATE FIELD".
a_expect() {
	case "$1" in
	480i|240p) echo "720 480 60000/1001 tt" ;;
	576i|288p) echo "720 576 50/1 tt" ;;
	esac
}
# Frame rate of the scaled sizes (640x480, 480x360).
a_rate() { case "$BASE" in 480i) echo 30000/1001 ;; *) echo 25/1 ;; esac; }

# source_mode MODE: ask the tester to set the source to MODE (once), with
# a window showing the source's picture to do it (a mode of the round's
# TV system: 480i/240p or 576i/288p).
source_mode() {
	[ "$SRC" = "$1" ] && return 0
	viewer_start "Elgato $ANAME"
	prompt "A window 'Elgato $ANAME' shows the source. Set the source to $1, then keep a bright, colorful picture on screen (e.g. a game's title screen; not a dark menu). The window closes when you press Enter."
	viewer_stop
	SRC=$1
}

# Default settings of the input (the bitrate: CBR at the output's highest).
a_defaults() {
	local top
	ctl brightness=0,contrast=0,saturation=0,hue=0,analog_audio_gain_db=0,stretch_sd_input=0
	size 720 480
	top=$(ctl_range video_bitrate | awk '{ print $3 }')
	ctl "video_bitrate_mode=1,video_bitrate=${top:-11250000}"
}

a_setup() {
	# The sources and modes are asked again for each analog input.
	local k
	for k in ntsc pal p240 sw240 p288 sw288; do unset "HAVE[$k]"; done
	input $AIN
	have ntsc "Do you have an NTSC (60 Hz, 480i) source for $ANAME?"
	have pal "Do you have a PAL (50 Hz, 576i) source for $ANAME (another device or a setting of the same one)?"
	if [ "$MODE" = deep ]; then
		[ "${HAVE[ntsc]}" = 1 ] && have p240 "Can the NTSC source output 240p (e.g. older consoles in games)?"
		[ "${HAVE[p240]:-0}" = 1 ] && have sw240 "Does it change between 480i and 240p by itself or while you use it (e.g. a game's menu in one, the game in the other)?"
		[ "${HAVE[pal]}" = 1 ] && have p288 "Can the PAL source output 288p?"
		[ "${HAVE[p288]:-0}" = 1 ] && have sw288 "Does it change between 576i and 288p by itself or while you use it?"
		have tone "Can you play a steady sound (a constant tone, e.g. from a phone with a 3.5 mm to RCA cable) into the red/white audio input for the audio level test?"
	fi
	BASE=
	SRC=
	a_defaults
	[ "${HAVE[ntsc]}" = 1 ] || [ "${HAVE[pal]}" = 1 ] ||
		say "${R}No NTSC or PAL source for $ANAME: its cases are skipped.${N}"
}

# The rounds: one per TV system the tester has (NTSC first); all cases of
# a TV system run before the next source is connected.
a_rounds() {
	local r=
	[ "${HAVE[ntsc]:-0}" = 1 ] && r="480i"
	[ "${HAVE[pal]:-0}" = 1 ] && r="$r 576i"
	echo "$r"
}

# a_round MODE NUMBER: connect the source of the round. From the second
# round on, the deep test changes the source while capturing (the 60/50 Hz
# change), the fast test just asks for it.
a_round() {
	local prev=$BASE
	BASE=$1
	a_defaults
	if [ "$2" -gt 1 ] && [ "$MODE" = deep ]; then
		case_start "TV system change $prev -> $1 while capturing"
		kmark
		viewer_start "Elgato $ANAME"
		prompt "A window 'Elgato $ANAME' shows the $prev source. Unplug the $prev source from the Elgato's $ANAME input. (If one device gives both, change its setting to $1 instead.)"
		prompt "Connect the $1 source to the Elgato's $ANAME input and wait until its picture is in the window. (One device for both: just press Enter.)"
		SRC=$1
		sleep 5
		kexpect "change to $1 followed" "analog mode now $1|signal detected: input=$AIN mode=720x${1%i}" kmsg
		viewer_stop
		# shellcheck disable=SC2046
		capture 8 $(a_expect $1)
		confirm "The window showed the new source's picture after the change (perhaps reopened)?"
		case_end
	else
		local sys=NTSC
		[ "$1" = 576i ] && sys=PAL
		prompt "Unplug every source from the Elgato (one source at a time)."
		prompt "Connect the $sys source to the Elgato's $ANAME input (video, and the red/white audio)."
		viewer_start "Elgato $ANAME"
		prompt "Switch the $sys source on. A window 'Elgato $ANAME' shows its picture."
		prompt "Set the source to $1 and keep a bright, colorful picture on screen (e.g. a game's title screen; not a dark menu). The window closes when you press Enter."
		viewer_stop
		SRC=$1
	fi
}

# needs_base: a source the cases can use.
needs_base() { [ -n "$BASE" ] || { result SKIP "no NTSC or PAL source"; return 1; }; }

# ------------------------------------------------------------ cases

a_capture() {
	needs_base || return
	source_mode $BASE
	size 720 480
	# shellcheck disable=SC2046
	capture 8 $(a_expect $BASE)
	case $BASE in
	480i) expect "standard NTSC" "NTSC" v4l2-ctl -d "$DEV" --get-standard ;;
	576i) expect "standard PAL" "PAL" v4l2-ctl -d "$DEV" --get-standard ;;
	esac
}

a_modes() {
	local m k n=0
	local ms="480i 240p"
	[ "$BASE" = 576i ] && ms="576i 288p"
	for m in $ms; do
		case $m in 480i) k=ntsc ;; 576i) k=pal ;; 240p) k=p240 ;; 288p) k=p288 ;; esac
		[ "${HAVE[$k]:-0}" = 1 ] || continue
		n=$((n + 1))
		source_mode $m
		kmark
		# shellcheck disable=SC2046
		capture 8 $(a_expect $m)
		kexpect "$m detected" "configuring $m|analog mode now $m" kmsg
	done
	[ $n -gt 0 ] || result SKIP "no source mode"
}

# Mode changes while capturing: the source changes between the
# interlaced and the progressive mode as it does in use; the test watches
# the driver follow it (no window, nothing to set).
a_mode_change() {
	local p k up=0 down=0 f gp _
	case $BASE in
	480i) p=240p; k=sw240 ;;
	576i) p=288p; k=sw288 ;;
	*) needs_base; return ;;
	esac
	needs $k || return
	prompt "Get the source ready to change between $BASE and $p (e.g. a game's start screen). After Enter the test captures for up to 90 s: let the source change both ways in that time (e.g. start the game, go back to the menu)."
	kmark
	f="$WORK/$PART-mode-change-$BASE.ts"
	timeout 95 head -c 400000000 < "$DEV" > "$f" 2>/dev/null &
	gp=$!
	say "watching for changes between $BASE and $p (up to 90 s) ..."
	for _ in $(seq 1 45); do
		sleep 2
		up=$(kcount "analog mode now $p")
		down=$(kcount "analog mode now $BASE")
		[ "$up" -ge 1 ] && [ "$down" -ge 1 ] && break
	done
	sleep 3
	kill $gp 2>/dev/null
	wait $gp 2>/dev/null
	check "followed $BASE -> $p and back while capturing" "$up >= 1 && $down >= 1" "to $p: $up, to $BASE: $down"
	if [ -s "$f" ]; then
		expect "the stream went on at 720x${BASE%i}" "^720,${BASE%i}" \
			ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0 "$f"
	else
		result FAIL "no data while the source changed"
	fi
	SRC=	# the source's mode is unknown now
}

a_sizes() {
	needs_base || return
	source_mode $BASE
	size 640 480
	capture 8 640 480 "$(a_rate)" progressive
	size 480 360
	capture 8 480 360 "$(a_rate)" progressive
	size 720 480
}

a_stretch() {
	needs_base || return
	source_mode $BASE
	local a
	ctl stretch_sd_input=0
	capture 6
	a=$(aspect "$CAP")
	check "stretch off: 4:3 picture (display aspect about 1.33-1.37)" "$(aspect_value "$a") < 1.5" "$a"
	ctl stretch_sd_input=1
	# shellcheck disable=SC2046
	capture 6 $(a_expect $BASE)
	a=$(aspect "$CAP")
	check "stretch on: widened (display aspect about 1.78-1.82)" "$(aspect_value "$a") > 1.7" "$a"
	ctl stretch_sd_input=0
}

a_bitrate_cbr() {
	local top
	needs_base || return
	source_mode $BASE
	size 720 480
	top=$(ctl_range video_bitrate | awk '{ print $3 }')
	ctl "video_bitrate_mode=1,video_bitrate=$top"
	capture 12
	CBR_KBPS=$CAP_KBPS
	check "CBR $((top / 1000)) kbit/s measured" "$CAP_KBPS >= 0.8 * $top / 1000 && $CAP_KBPS <= 1.3 * $top / 1000" "$CAP_KBPS kbit/s"
}

a_bitrate_more() {
	local r min max top
	needs_base || return
	source_mode $BASE
	size 720 480
	r=$(ctl_range video_bitrate); min=${r%% *}; max=$(echo "$r" | awk '{ print $2 }'); top=${r##* }
	# VBR at the lowest: the average (half the control value) is lower.
	ctl "video_bitrate_mode=0,video_bitrate=$min"
	capture 12
	[ "$CBR_KBPS" -gt 0 ] || CBR_KBPS=$((top / 1000))
	check "VBR at the lowest: lower than CBR at the highest" "$CAP_KBPS < 0.8 * $CBR_KBPS" "VBR $CAP_KBPS, CBR $CBR_KBPS kbit/s"
	# Outside the range: refused (the value stays) or limited to the range.
	local prev
	ctl "video_bitrate_mode=1,video_bitrate=$top"
	prev=$(v video_bitrate)
	v4l2-ctl -d "$DEV" -c "video_bitrate=$((max + 5000000))" >/dev/null 2>&1
	expect "above the highest: refused or limited" "^($prev|$max)$" v video_bitrate
	v4l2-ctl -d "$DEV" -c "video_bitrate=1000" >/dev/null 2>&1
	expect "below the lowest: refused or limited" "^($prev|$min)$" v video_bitrate
	# Each output mode keeps its own bitrate (480x360 and 720x480; 640x480
	# shares the mode of 480i/576i).
	size 480 360
	ctl "video_bitrate_mode=0,video_bitrate=8000000"
	size 720 480
	ctl "video_bitrate_mode=1,video_bitrate=$((top - 250000))"
	size 480 360
	expect "480x360 kept its bitrate" "^8000000$" v video_bitrate
	size 720 480
	expect "720x480 kept its bitrate" "^$((top - 250000))$" v video_bitrate
	# A change while capturing (encoder restart), the stream goes on.
	ctl "video_bitrate=$top"
	kmark
	capture 14 "during=5:v4l2-ctl -d $DEV -c video_bitrate=10000000"
	expect "bitrate changed while capturing" "^10000000$" v video_bitrate
	kexpect "encoder restarted for it" "encoder restart" kmsg
	ctl "video_bitrate=$top"
}

# pic_base: the picture at the neutral settings into P0 (Y0, S0). A
# picture too dark or without color cannot show the settings' effects:
# the tester is asked once for a brighter, more colorful screen; if it
# stays so, PIC_OK=0 and the checks that need it are SKIP (never PASS).
P0=; Y0=; S0=; PIC_OK=0
pic_base() {
	pic brightness=0,contrast=0,saturation=0,hue=0; P0=$PS
	Y0=$(pstat 1 "$P0"); S0=$(pstat 2 "$P0")
	if [ -n "$Y0" ] && awk "BEGIN { exit !($Y0 < 30 || $S0 < 5) }"; then
		viewer_start "Elgato $ANAME"
		prompt "The picture is too dark or has too little color to measure (Y $Y0, saturation $S0). Show a bright, colorful screen (the window shows it); the window closes when you press Enter."
		viewer_stop
		pic brightness=0,contrast=0,saturation=0,hue=0; P0=$PS
		Y0=$(pstat 1 "$P0"); S0=$(pstat 2 "$P0")
	fi
	PIC_OK=0
	[ -n "$Y0" ] && awk "BEGIN { exit !($Y0 >= 30 && $S0 >= 5) }" && PIC_OK=1
	[ -n "$Y0" ] || result FAIL "no picture to measure"
	[ "$PIC_OK" = 1 ] || [ -z "$Y0" ] || result SKIP "picture too dark or colorless to measure (Y $Y0, saturation $S0)"
}

# pic SETTINGS: capture with the picture settings, stats into PS.
PS=
pic() {
	ctl "$1"
	capture 7 >/dev/null
	PS=$(pic_stats "$CAP")
	log "picture $1: $PS"
	say "  picture $1: Y $(pstat 1 "$PS"), saturation $(pstat 2 "$PS"), hue $(pstat 3 "$PS"), Y 10-90% $(pstat 4 "$PS")-$(pstat 5 "$PS")"
}

a_picture() {
	local y0 s0
	needs_base || return
	source_mode $BASE
	size 720 480
	pic_base
	[ "$PIC_OK" = 1 ] || return
	y0=$Y0; s0=$S0
	pic brightness=100
	check "brightness +100: brighter" "$(pstat 1 "$PS") > $y0 + 10" "Y $y0 -> $(pstat 1 "$PS")"
	pic brightness=-100
	check "brightness -100: darker" "$(pstat 1 "$PS") < $y0 - 10" "Y $y0 -> $(pstat 1 "$PS")"
	pic brightness=0,saturation=-100
	check "saturation -100: no color" "$(pstat 2 "$PS") < 3 || $(pstat 2 "$PS") < 0.2 * $s0" "saturation $s0 -> $(pstat 2 "$PS")"
	ctl saturation=0
}

a_picture_more() {
	local p0 sp0 s0 sp
	needs_base || return
	source_mode $BASE
	size 720 480
	pic_base
	[ "$PIC_OK" = 1 ] || return
	p0=$P0
	sp0=$(awk -v a="$(pstat 4 "$p0")" -v b="$(pstat 5 "$p0")" 'BEGIN { print b - a }')
	s0=$S0
	pic contrast=100
	check_contrast_up "$p0" "$PS"
	pic contrast=-100
	sp=$(awk -v a="$(pstat 4 "$PS")" -v b="$(pstat 5 "$PS")" 'BEGIN { print b - a }')
	check "contrast -100: narrower luma spread" "$sp < 0.85 * $sp0" "spread $sp0 -> $sp"
	pic contrast=0,saturation=100
	check "saturation +100: more color" "$(pstat 2 "$PS") > 1.2 * $s0" "saturation $s0 -> $(pstat 2 "$PS")"
	ctl brightness=0,contrast=0,saturation=0,hue=0
	# Changed while capturing: no encoder restart, applied.
	kmark
	capture 10 "during=4:v4l2-ctl -d $DEV -c saturation=-100"
	kexpect "no encoder restart for a picture change" "^0$" kcount "encoder restart"
	# After the change (at 4 s): decoded from the start.
	PS=$(ffmpeg -v error -i "$CAP" -an -vf "trim=start=7,signalstats,metadata=print:file=-" -f null - 2>/dev/null |
		awk -F= '/signalstats.SATAVG=/ { s += $2; n++ } END { if (n) printf "0 %.1f\n", s / n }')
	check "saturation -100 applied while capturing" "$(pstat 2 "$PS") < 3 || $(pstat 2 "$PS") < 0.2 * $s0" "saturation at the end $(pstat 2 "$PS")"
	ctl saturation=0
}

# Hue (each TV system). NTSC: +90 and -90 degrees shift the picture's
# colors. PAL: the device's decoder has no hue; the driver marks the
# control inactive.
a_hue() {
	local h0 h1 h2
	needs_base || return
	source_mode $BASE
	size 720 480
	if [ "$BASE" = 576i ]; then
		capture 4 >/dev/null
		expect "PAL: hue control inactive" "flags=[^ ]*inactive" sh -c "v4l2-ctl -d $DEV -l | grep -E '^ *hue '"
		return
	fi
	expect "NTSC: hue control active" "^ *hue " sh -c "v4l2-ctl -d $DEV -l | grep -E '^ *hue ' | grep -v inactive"
	pic_base
	[ "$PIC_OK" = 1 ] || return
	h0=$(pstat 3 "$P0")
	pic hue=90; h1=$(pstat 3 "$PS")
	pic hue=-90; h2=$(pstat 3 "$PS")
	ctl hue=0
	check "hue +90: colors shifted" "$(hue_diff "$h0" "$h1") >= 10" "hue $h0 -> $h1"
	check "hue -90: colors shifted" "$(hue_diff "$h0" "$h2") >= 10" "hue $h0 -> $h2"
}

a_audio() {
	local l0 l
	needs_base || return
	needs tone || return
	source_mode $BASE
	prompt "Start the steady sound now (medium volume) and leave it on until asked."
	ctl analog_audio_gain_db=0; capture 8 >/dev/null; l0=$(level "$CAP")
	for g in -6 -12 6 12; do
		ctl analog_audio_gain_db=$g; capture 8 >/dev/null; l=$(level "$CAP")
		if [ $g = 12 ]; then
			check "gain +12 dB measured (10-14; less if the sound clips)" "$l - $l0 >= 8 && $l - $l0 <= 14" "$l0 -> $l dB"
		else
			check "gain $g dB measured" "$l - $l0 >= $g - 2 && $l - $l0 <= $g + 2" "$l0 -> $l dB"
		fi
	done
	ctl analog_audio_gain_db=0
	prompt "Stop the steady sound."
}

a_h264() {
	needs_base || return
	source_mode $BASE
	size 720 480 H264
	capture 6 noaudio
	expect "H.264 format" "^h264$" ffprobe -v error -select_streams v:0 -show_entries stream=codec_name -of csv=p=0 "$CAP"
	size 720 480 MPEG
}

a_reopen() {
	needs_base || return
	source_mode $BASE
	capture 4 >/dev/null && result PASS "first capture"
	capture 4 >/dev/null && result PASS "second capture right after"
	sleep 1
	capture 4 >/dev/null && result PASS "third capture"
}

# A program that stops reading for a while (busy, paused) gets the stream
# again when it reads on: the driver keeps the frames that come meanwhile
# (about 5 s) and the stream goes on.
a_pause() {
	needs_base || return
	source_mode $BASE
	local before after
	if ! exec 7<"$DEV"; then result FAIL "device not opened"; return; fi
	before=$(timeout 3 cat <&7 | wc -c)
	sleep 3
	after=$(timeout 3 cat <&7 | wc -c)
	exec 7<&-
	log "pause in reading: $before bytes before, $after bytes after a 3 s pause"
	if [ "${before:-0}" -gt 0 ] && [ "${after:-0}" -gt 0 ]; then
		result PASS "a program that pauses reading for 3 s gets the stream again"
	else
		result FAIL "pause in reading: $before bytes before, $after bytes after the pause"
	fi
}

a_signal() {
	needs_base || return
	source_mode $BASE
	viewer_start "Elgato $ANAME"
	say "A window 'Elgato $ANAME' shows the source."
	prompt "Pull the video cable out of the Elgato's $ANAME input now and leave it out."
	say "Waiting 5 s..."
	sleep 5
	kexpect "signal lost logged" "signal lost" kmsg
	expect "input reports no signal" "no signal" v4l2-ctl -d "$DEV" --list-inputs
	prompt "Plug the video cable back in now."
	say "Waiting 6 s for the picture..."
	sleep 6
	kexpect "source found again after the loss" "signal lost.*(signal detected: input=$AIN|analog mode now)" kmsg_line
	confirm "The window shows the moving picture again?"
	viewer_stop
}

a_unplug() {
	needs_base || return
	source_mode $BASE
	local back=0
	unplug_viewing "Elgato $ANAME" && back=1
	if [ $back = 1 ]; then result PASS "device back after the replug"; else result FAIL "device not back"; return; fi
	expect "device ready logged" "Elgato Game Capture HD ready as /dev/video[0-9]+" kmsg
	expect "input kept after the replug" "^$AIN$" cur_input
	capture 6 >/dev/null && result PASS "capture after the replug"
}

a_persist() {
	needs_base || return
	ctl brightness=20,saturation=-30,analog_audio_gain_db=-3,stretch_sd_input=1
	size 640 480
	replug_usb || { result FAIL "device not back"; return; }
	expect "kept after a replug" "input=$AIN 640x480 20 -30 -3 1" a_state
	if sudo modprobe -r elgato_gchd 2>>"$LOG" && sudo modprobe elgato_gchd && wait_dev 20; then
		sleep 2
		expect "kept after the driver was loaded again" "input=$AIN 640x480 20 -30 -3 1" a_state
	else
		result FAIL "the driver could not be loaded again (in use?)"
	fi
	a_defaults
}
a_state() { echo "input=$(cur_input) $(cur_size) $(v brightness) $(v saturation) $(v analog_audio_gain_db) $(v stretch_sd_input)"; }

a_compliance() {
	command -v v4l2-compliance >/dev/null || { result SKIP "v4l2-compliance not installed (package v4l-utils)"; return; }
	v4l2-compliance -d "$DEV" > "$WORK/compliance-$PART.txt" 2>&1
	grep -E "fail|FAIL" "$WORK/compliance-$PART.txt" | head -10 | tee -a "$LOG"
	expect "v4l2-compliance: 0 failures" "Failed: 0" grep -E "^Total" "$WORK/compliance-$PART.txt"
}

# analog_cases PART: the cases of an analog input (tag, title, function).
analog_cases() {
	tcase "$1" fast "capture at the source's mode" a_capture
	tcase "$1" deep "every source mode" a_modes
	tcase "$1" deep "source mode change while capturing" a_mode_change
	tcase "$1" fast "output sizes 640x480 and 480x360" a_sizes
	tcase "$1" deep "stretch SD input" a_stretch
	tcase "$1" fast "bitrate: CBR measured" a_bitrate_cbr
	tcase "$1" fast "picture: brightness and saturation measured" a_picture
	tcase "$1" deep "picture: hue measured" a_hue
	# Once (in the last TV system's round): independent of the TV system.
	tcase "$1" deep "bitrate: VBR, limits, per output size, change while capturing" a_bitrate_more once
	tcase "$1" deep "picture: contrast, saturation, change while capturing" a_picture_more once
	tcase "$1" deep "audio gain measured" a_audio once
	tcase "$1" fast "H.264 format" a_h264 once
	tcase "$1" deep "close and reopen" a_reopen once
	tcase "$1" deep "a program that pauses reading" a_pause once
	tcase "$1" deep "signal lost and back while capturing" a_signal once
	tcase "$1" deep "USB unplugged while capturing" a_unplug once
	tcase "$1" deep "settings kept after a replug and a driver reload" a_persist once
	tcase "$1" fast "v4l2-compliance" a_compliance once
}
