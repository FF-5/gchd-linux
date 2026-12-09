# SPDX-License-Identifier: GPL-2.0
# shellcheck shell=bash
# HDMI input (input 0): the HD cases of component.sh in rounds per source
# mode, the color range of RGB sources; no analog audio gain (HDMI
# carries its audio).

hdmi_setup() {
	AIN=0; ANAME=HDMI; CCABLE="the HDMI cable from the Elgato's HDMI input"
	CMODES60="480p 720p60 1080i 1080p60 1080p30"
	CMODES50="576p 720p50 1080i50 1080p50 1080p25"
	unset "HAVE[rgb]"
	have rgb "Is the HDMI source a computer (it sends RGB, e.g. a laptop's HDMI output)?"
	hd_setup
}

# Color range of an RGB source: Expanded stretches the levels (darker
# blacks, brighter whites: a wider luma spread than Standard), applied
# while capturing without an encoder restart.
h_range() {
	local sp0 sp1
	needs_cmode || return
	needs rgb || return
	c_mode $CMODE
	size 1920 1080
	ctl hdmi_color_range=0
	pic brightness=0,contrast=0,saturation=0,hue=0
	sp0=$(awk -v a="$(pstat 4 "$PS")" -v b="$(pstat 5 "$PS")" 'BEGIN { print b - a }')
	ctl hdmi_color_range=1
	pic hdmi_color_range=1
	sp1=$(awk -v a="$(pstat 4 "$PS")" -v b="$(pstat 5 "$PS")" 'BEGIN { print b - a }')
	check "Expanded: wider luma spread than Standard" "$sp1 > 1.05 * $sp0" "spread $sp0 -> $sp1"
	kmark
	capture 8 "during=4:v4l2-ctl -d $DEV -c hdmi_color_range=0"
	kexpect "no encoder restart for a range change" "^0$" kcount "encoder restart"
	ctl hdmi_color_range=0
}

part hdmi "HDMI" hdmi_setup c_rounds c_round "source mode"
tcase hdmi fast "capture at the source size, DV timings" c_capture
tcase hdmi fast "output sizes" c_sizes
tcase hdmi deep "H.264 Level 3.1" c_level31
tcase hdmi fast "bitrate: CBR measured" c_bitrate_cbr
tcase hdmi deep "color range (RGB source) measured" h_range once
tcase hdmi fast "picture settings measured" c_picture once
tcase hdmi deep "bitrate: VBR, limits, per output size, change while capturing" c_bitrate_more once
tcase hdmi deep "source mode change while capturing" c_mode_change once
tcase hdmi fast "H.264 format" c_h264 once
tcase hdmi deep "close and reopen" c_reopen once
tcase hdmi deep "signal lost and back while capturing" c_signal once
tcase hdmi deep "USB unplugged while capturing" c_unplug once
tcase hdmi deep "settings kept after a replug and a driver reload" c_persist once
tcase hdmi fast "v4l2-compliance" a_compliance once
