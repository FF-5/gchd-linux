# SPDX-License-Identifier: GPL-2.0
# shellcheck shell=bash
# The HD inputs: component (input 1) and, with the same cases, HDMI
# (input 0, parts/hdmi.sh). The cases run in rounds, one per source mode
# the tester's sources can output: first every mode of the 60 Hz (NTSC)
# source, then every mode of the 50 Hz (PAL) source, so the tester swaps
# sources once (a console outputs one TV system). The mode-independent
# cases run once, in the last round. Mode names: 480i, 480p, 720p60,
# 1080i, 1080p60, 1080p30 (60 Hz); 576i, 576p, 720p50, 1080i50, 1080p50,
# 1080p25 (50 Hz).

CMODE=		# the round's source mode
CSRC=		# the source's mode as last asked for
CMODES60=	# the 60 Hz modes this part asks about
CMODES50=	# the 50 Hz modes
CSWAP=0		# the next c_mode starts with the 50 Hz source
CCABLE=		# the cable to pull for the signal-loss case

# The stream at the source size for a mode: "WIDTH HEIGHT RATE FIELD"
# (RATE a pattern: 60 or 50 Hz sources).
c_expect() {
	case "$1" in
	480i) echo "720 480 (60000/1001|30000/1001) tt" ;;
	576i) echo "720 576 (50/1|25/1) tt" ;;
	480p) echo "720 480 (60/1|60000/1001) progressive" ;;
	576p) echo "720 576 (50/1) progressive" ;;
	720p60) echo "1280 720 (60/1|60000/1001) progressive" ;;
	720p50) echo "1280 720 (50/1) progressive" ;;
	1080i) echo "1920 1080 (60000/1001|30000/1001) tt" ;;
	1080i50) echo "1920 1080 (50/1|25/1) tt" ;;
	# 1080p at 50/60 Hz is encoded at 25/30 frames per second.
	1080p60|1080p30) echo "1920 1080 (30/1|30000/1001) progressive" ;;
	1080p50|1080p25) echo "1920 1080 (25/1) progressive" ;;
	esac
}
# c_sys MODE: its TV system (60 or 50 Hz); c_sysname: "60 Hz (NTSC)".
c_sys() { case "$1" in 576*|*50|*25) echo 50 ;; *) echo 60 ;; esac; }
c_sysname() { if [ "$1" = 50 ]; then echo "50 Hz (PAL)"; else echo "60 Hz (NTSC)"; fi; }
# Frame rate of the scaled outputs (640x480, 480x360, 1280x720) for a mode.
c_scaled_rate() { if [ "$(c_sys "$1")" = 50 ]; then echo "(25/1)"; else echo "(30/1|30000/1001)"; fi; }
# The scaled sizes a mode offers besides the source size.
c_sizes_of() {
	case "$1" in
	1080*) echo "1280x720 640x480 480x360" ;;
	*) echo "640x480 480x360" ;;
	esac
}

# c_mode MODE: ask the tester to set the source to MODE, with a window.
# The first time, and when the 60 Hz modes are done, it asks to connect
# the source of that TV system.
c_mode() {
	local sys
	[ "$CSRC" = "$1" ] && return 0
	sys=$(c_sysname "$(c_sys "$1")")
	if [ "$CSWAP" = 1 ]; then
		prompt "The $(c_sysname 60) modes are done. Unplug the 60 Hz source from the Elgato's $ANAME input. (If one device gives both, switch it to 50 Hz instead.)"
		prompt "Connect the $sys source to the Elgato's $ANAME input. (One device for both: just press Enter.)"
	elif [ -z "$CSRC" ]; then
		prompt "Unplug every source from the Elgato (one source at a time)."
		prompt "Connect the $sys source to the Elgato's $ANAME input."
		prompt "Switch the $sys source on."
	fi
	CSWAP=0
	size 1920 1080
	viewer_start "Elgato $ANAME"
	prompt "A window 'Elgato $ANAME' shows the source. Set the $sys source's output to $1 and keep a bright, colorful picture on screen. If the picture freezes, close the window (it reopens). The window closes when you press Enter."
	viewer_stop
	CSRC=$1
}

c_defaults() {
	local top
	ctl brightness=0,contrast=0,saturation=0,hue=0,analog_audio_gain_db=0,h_264_level_3_1=0
	size 1920 1080
	top=$(ctl_range video_bitrate | awk '{ print $3 }')
	[ -n "$top" ] && ctl "video_bitrate_mode=1,video_bitrate=$top"
	return 0
}

component_setup() {
	AIN=1; ANAME=Component; CCABLE="the green (Y) component cable"
	CMODES60="480i 480p 720p60 1080i 1080p60 1080p30"
	CMODES50="576i 576p 720p50 1080i50 1080p50 1080p25"
	hd_setup
}
# The tester's sources: a 60 Hz and a 50 Hz one (or one source that
# outputs both), and the modes of each.
hd_setup() {
	local m sys modes other=
	input $AIN
	[ "$AIN" = 0 ] && other=", or a computer"
	for sys in 60 50; do
		unset "HAVE[c$sys]"
		modes=$CMODES60; [ $sys = 50 ] && modes=$CMODES50
		for m in $modes; do unset "HAVE[c$m]"; done
		have "c$sys" "Do you have a $(c_sysname $sys) source for $ANAME (a console or player of that TV system$other)?"
		[ "${HAVE[c$sys]}" = 1 ] || continue
		for m in $modes; do
			have "c$m" "Can the $(c_sysname $sys) source output $m?"
		done
	done
	# The analog audio case is component's (HDMI carries its own sound).
	if [ "$MODE" = deep ] && [ "$AIN" = 1 ]; then
		have tone "Can you play a steady sound (a constant tone, e.g. from a phone with a 3.5 mm to RCA cable) into the red/white audio input for the audio level test?"
	fi
	CMODE=; CSRC=; CSWAP=0
	c_defaults
}

# The rounds: the 60 Hz modes, then the 50 Hz modes.
c_rounds() {
	local m r=
	for m in $CMODES60 $CMODES50; do
		[ "${HAVE[c$(c_sys $m)]:-0}" = 1 ] && [ "${HAVE[c$m]:-0}" = 1 ] && r="$r $m"
	done
	echo "$r"
}
c_round() {
	local prev=$CMODE
	CMODE=$1
	c_defaults
	[ -n "$prev" ] && [ "$(c_sys "$prev")" != "$(c_sys "$1")" ] && CSWAP=1
	c_mode "$1"
}
needs_cmode() { [ -n "$CMODE" ] || { result SKIP "no component source mode"; return 1; }; }

# ------------------------------------------------------------ per mode

c_capture() {
	local h i
	needs_cmode || return
	c_mode $CMODE
	size 1920 1080
	# shellcheck disable=SC2046
	capture 8 $(c_expect $CMODE)
	# The pictures per second in the stream (logged: the rate above is the
	# one the stream signals).
	log "frames/s and pictures/s (not repeats): $(picture_rate "$CAP")"
	h=${CMODE%%[ip]*}
	i=0; case $CMODE in *i*) i=1 ;; esac
	if [ $i = 1 ]; then
		expect "DV timings: $h lines, interlaced" "Active height: $h.*[Ii]nterlaced" sh -c "v4l2-ctl -d $DEV --get-dv-timings | tr '\n' ' '"
	else
		expect "DV timings: $h lines, progressive" "Active height: $h.*[Pp]rogressive" sh -c "v4l2-ctl -d $DEV --get-dv-timings | tr '\n' ' '"
	fi
}

c_sizes() {
	local s w h
	needs_cmode || return
	c_mode $CMODE
	for s in $(c_sizes_of $CMODE); do
		expect "$s offered" "Discrete $s" v4l2-ctl -d "$DEV" --list-framesizes MPEG
		w=${s%x*}; h=${s#*x}
		size "$w" "$h"
		capture 8 "$w" "$h" "$(c_scaled_rate $CMODE)" progressive
	done
	size 1920 1080
}

# H.264 Level 3.1 (driver 0.6): the encoding of progressive
# 480p/576p/720p sources. Off: 720p up to 26.25 Mbit/s, H.264 level 4.0,
# 480p/576p level 3.0; on: 720p up to 15 Mbit/s, level 3.1 for all three.
# The frame rate stays the source's, except HDMI 720p with level 3.1 on:
# half (the device's encoder timing for HDMI; on component the stream
# keeps 60). Counted from the time stamps (neither input sends repeated
# frames; a picture count would take the small frames of a still
# computer desktop for repeats). For other sources the
# control is inactive.
c_level() { ffprobe -v error -select_streams v:0 -show_entries stream=level -of csv=p=0 "$CAP" | head -1; }
c_l31_inactive() { v4l2-ctl -d "$DEV" -l | grep -E '^ *h_264_level_3_1 ' | grep -q 'flags=[^ ]*inactive' && echo inactive || echo active; }
c_l31_one() {	# c_l31_one 0|1 TOP_KBIT LEVEL FPS RATE_PATTERN
	local f p top
	ctl h_264_level_3_1=$1
	top=$(ctl_range video_bitrate | awk '{ print $3 }')
	check "level 3.1 $1: highest bitrate $2 kbit/s" "${top:-0} == $2 * 1000" "$((${top:-0} / 1000)) kbit/s"
	ctl "video_bitrate_mode=1,video_bitrate=${top:-$(( $2 * 1000 ))}"
	# shellcheck disable=SC2046
	capture 10 $(c_expect $CMODE | awk -v r="$5" '{ print $1, $2, r, $4 }')
	expect "level 3.1 $1: H.264 level $3" "^$3\$" c_level
	check "level 3.1 $1: CBR $2 kbit/s measured" "$CAP_KBPS >= 0.75 * $2 && $CAP_KBPS <= 1.3 * $2" "$CAP_KBPS kbit/s"
	read -r f p <<< "$(picture_rate "$CAP")"
	log "frames/s ${f:-none}, pictures/s (not repeats) ${p:-none}"
	check "level 3.1 $1: $4 frames per second" "${f:-0} >= $4 - 3 && ${f:-0} <= $4 + 2" "${f:-none} frames/s"
}
c_level31() {
	local full
	needs_cmode || return
	c_mode $CMODE
	size 1920 1080
	case $CMODE in
	720p*|480p|576p) ;;
	*)	expect "inactive for $CMODE (no effect)" "^inactive$" c_l31_inactive
		return ;;
	esac
	expect "active for $CMODE" "^active$" c_l31_inactive
	local rate half hrate on onrate
	rate=$(c_expect $CMODE | awk '{ print $3 }')
	full=60; [ "$(c_sys $CMODE)" = 50 ] && full=50
	half=$((full / 2)); hrate=$(c_scaled_rate $CMODE)
	case $CMODE in
	720p*)	# HDMI: half the source rate with level 3.1.
		on=$full; onrate=$rate
		[ "$AIN" = 0 ] && { on=$half; onrate=$hrate; }
		c_l31_one 1 15000 31 $on "$onrate"
		c_l31_one 0 26250 40 $full "$rate" ;;
	*)	c_l31_one 1 15000 31 $full "$rate"
		c_l31_one 0 15000 30 $full "$rate" ;;
	esac
}

c_bitrate_cbr() {
	local top
	needs_cmode || return
	c_mode $CMODE
	size 1920 1080
	top=$(ctl_range video_bitrate | awk '{ print $3 }')
	ctl "video_bitrate_mode=1,video_bitrate=$top"
	capture 12
	check "CBR $((top / 1000)) kbit/s measured" "$CAP_KBPS >= 0.75 * $top / 1000 && $CAP_KBPS <= 1.3 * $top / 1000" "$CAP_KBPS kbit/s"
}

# ------------------------------------------------------------ once

c_picture() {
	local y0 s0 h0 h1 sp0 sp
	needs_cmode || return
	c_mode $CMODE
	size 1920 1080
	pic_base
	[ "$PIC_OK" = 1 ] || return
	y0=$Y0; s0=$S0; h0=$(pstat 3 "$P0")
	sp0=$(awk -v a="$(pstat 4 "$P0")" -v b="$(pstat 5 "$P0")" 'BEGIN { print b - a }')
	pic brightness=100
	check "brightness +100: brighter" "$(pstat 1 "$PS") > $y0 + 10" "Y $y0 -> $(pstat 1 "$PS")"
	pic brightness=-100
	check "brightness -100: darker" "$(pstat 1 "$PS") < $y0 - 10" "Y $y0 -> $(pstat 1 "$PS")"
	pic brightness=0,saturation=-100
	check "saturation -100: no color" "$(pstat 2 "$PS") < 3 || $(pstat 2 "$PS") < 0.2 * $s0" "saturation $s0 -> $(pstat 2 "$PS")"
	[ "$MODE" = deep ] || { ctl saturation=0; return; }
	pic saturation=100
	check "saturation +100: more color" "$(pstat 2 "$PS") > 1.2 * $s0" "saturation $s0 -> $(pstat 2 "$PS")"
	pic saturation=0,contrast=100
	check_contrast_up "$P0" "$PS"
	pic contrast=-100
	sp=$(awk -v a="$(pstat 4 "$PS")" -v b="$(pstat 5 "$PS")" 'BEGIN { print b - a }')
	check "contrast -100: narrower luma spread" "$sp < 0.85 * $sp0" "spread $sp0 -> $sp"
	expect "hue control active" "^ *hue " sh -c "v4l2-ctl -d $DEV -l | grep -E '^ *hue ' | grep -v inactive"
	pic contrast=0,hue=90; h1=$(pstat 3 "$PS")
	check "hue +90: colors shifted" "$(hue_diff "$h0" "$h1") >= 10" "hue $h0 -> $h1"
	pic hue=-90; h1=$(pstat 3 "$PS")
	check "hue -90: colors shifted" "$(hue_diff "$h0" "$h1") >= 10" "hue $h0 -> $h1"
	ctl hue=0
	kmark
	capture 10 "during=4:v4l2-ctl -d $DEV -c saturation=-100"
	kexpect "no encoder restart for a picture change" "^0$" kcount "encoder restart"
	ctl saturation=0
}

c_bitrate_more() {
	local r min max top prev cbr
	needs_cmode || return
	c_mode $CMODE
	size 1920 1080
	r=$(ctl_range video_bitrate); min=${r%% *}; max=$(echo "$r" | awk '{ print $2 }'); top=${r##* }
	ctl "video_bitrate_mode=1,video_bitrate=$top"
	capture 10; cbr=$CAP_KBPS
	ctl "video_bitrate_mode=0,video_bitrate=$min"
	capture 10
	check "VBR at the lowest: lower than CBR at the highest" "$CAP_KBPS < 0.8 * $cbr" "VBR $CAP_KBPS, CBR $cbr kbit/s"
	ctl "video_bitrate_mode=1,video_bitrate=$top"
	prev=$(v video_bitrate)
	v4l2-ctl -d "$DEV" -c "video_bitrate=$((max + 5000000))" >/dev/null 2>&1
	expect "above the highest: refused or limited" "^($prev|$max)$" v video_bitrate
	v4l2-ctl -d "$DEV" -c "video_bitrate=1000" >/dev/null 2>&1
	expect "below the lowest: refused or limited" "^($prev|$min)$" v video_bitrate
	# The source size and 480x360 keep their own bitrates.
	size 480 360
	ctl "video_bitrate_mode=0,video_bitrate=8000000"
	size 1920 1080
	ctl "video_bitrate_mode=1,video_bitrate=$((top - 1000000))"
	size 480 360
	expect "480x360 kept its bitrate" "^8000000$" v video_bitrate
	size 1920 1080
	expect "source size kept its bitrate" "^$((top - 1000000))$" v video_bitrate
	ctl "video_bitrate=$top"
	kmark
	capture 14 "during=5:v4l2-ctl -d $DEV -c video_bitrate=$((top - 2000000))"
	expect "bitrate changed while capturing" "^$((top - 2000000))$" v video_bitrate
	kexpect "encoder restarted for it" "encoder restart" kmsg
	ctl "video_bitrate=$top"
}

# The source changes its mode while capturing (e.g. the console's video
# output setting): the driver follows it. The other mode is one of the
# same source (TV system).
c_mode_change() {
	local other m
	needs_cmode || return
	other=
	for m in $(c_rounds); do
		[ "$m" != "$CMODE" ] && [ "$(c_sys $m)" = "$(c_sys $CMODE)" ] && other=$m
	done
	[ -n "$other" ] || { result SKIP "only one mode of the $(c_sysname "$(c_sys $CMODE)") source"; return; }
	c_mode $CMODE
	size 1920 1080
	kmark
	viewer_start "Elgato $ANAME"
	prompt "A window 'Elgato $ANAME' shows the source in $CMODE. Change the source's output to $other while it shows, and wait until the picture is back in $other (close the window if it freezes; it reopens)."
	sleep 3
	kexpect "change to $other followed" "source mode changed while capturing|signal detected: input=$AIN" kmsg
	viewer_stop
	CSRC=$other
	# shellcheck disable=SC2046
	capture 8 $(c_expect $other)
	c_mode $CMODE
}

c_audio() {
	local l0 l g
	needs_cmode || return
	needs tone || return
	c_mode $CMODE
	prompt "Start the steady sound now (medium volume) into the red/white audio input and leave it on until asked."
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

c_h264() {
	needs_cmode || return
	c_mode $CMODE
	size 1920 1080 H264
	capture 6 noaudio
	expect "H.264 format" "^h264$" ffprobe -v error -select_streams v:0 -show_entries stream=codec_name -of csv=p=0 "$CAP"
	size 1920 1080 MPEG
}

c_reopen() {
	needs_cmode || return
	c_mode $CMODE
	capture 4 >/dev/null && result PASS "first capture"
	capture 4 >/dev/null && result PASS "second capture right after"
	sleep 1
	capture 4 >/dev/null && result PASS "third capture"
}

c_signal() {
	needs_cmode || return
	c_mode $CMODE
	kmark
	viewer_start "Elgato $ANAME"
	say "A window 'Elgato $ANAME' shows the source."
	prompt "Pull $CCABLE now and leave it out."
	say "Waiting 5 s..."
	sleep 5
	kexpect "signal lost logged" "signal lost" kmsg
	expect "input reports no signal" "no signal" v4l2-ctl -d "$DEV" --list-inputs
	prompt "Plug the cable back in now."
	say "Waiting 8 s for the picture..."
	sleep 8
	kexpect "source found again after the loss" "signal lost.*signal detected: input=$AIN" kmsg_line
	confirm "The window shows the moving picture again (if it stays frozen, close it: it reopens)?"
	viewer_stop
}

c_unplug() {
	needs_cmode || return
	c_mode $CMODE
	kmark
	local back=0
	unplug_viewing "Elgato $ANAME" && back=1
	if [ $back = 1 ]; then result PASS "device back after the replug"; else result FAIL "device not back"; return; fi
	expect "input kept after the replug" "^$AIN$" cur_input
	capture 6 >/dev/null && result PASS "capture after the replug"
}

c_state() { echo "input=$(cur_input) level31=$(v h_264_level_3_1) $(v brightness) $(v saturation) $(v analog_audio_gain_db)"; }
c_persist() {
	needs_cmode || return
	# The analog audio gain is kept too (also while HDMI is selected).
	GAIN_KEPT=-3
	ctl h_264_level_3_1=1,brightness=20,saturation=-30,analog_audio_gain_db=-3
	replug_usb || { result FAIL "device not back"; return; }
	expect "kept after a replug" "input=$AIN level31=1 20 -30 $GAIN_KEPT" c_state
	if sudo modprobe -r elgato_gchd 2>>"$LOG" && sudo modprobe elgato_gchd && wait_dev 20; then
		sleep 2
		expect "kept after the driver was loaded again" "input=$AIN level31=1 20 -30 $GAIN_KEPT" c_state
	else
		result FAIL "the driver could not be loaded again (in use?)"
	fi
	c_defaults
}

part component "Component" component_setup c_rounds c_round "source mode"
tcase component fast "capture at the source size, DV timings" c_capture
tcase component fast "output sizes" c_sizes
tcase component deep "H.264 Level 3.1" c_level31
tcase component fast "bitrate: CBR measured" c_bitrate_cbr
tcase component fast "picture settings measured" c_picture once
tcase component deep "bitrate: VBR, limits, per output size, change while capturing" c_bitrate_more once
tcase component deep "source mode change while capturing" c_mode_change once
tcase component deep "audio gain measured" c_audio once
tcase component fast "H.264 format" c_h264 once
tcase component deep "close and reopen" c_reopen once
tcase component deep "signal lost and back while capturing" c_signal once
tcase component deep "USB unplugged while capturing" c_unplug once
tcase component deep "settings kept after a replug and a driver reload" c_persist once
tcase component fast "v4l2-compliance" a_compliance once
