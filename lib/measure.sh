# SPDX-License-Identifier: GPL-2.0
# shellcheck shell=bash
# Measurements on captured streams. Sourced by gchd-test.

# pic_stats FILE: the picture's average over its frames after the first
# 2.5 seconds (the device starts with dark pictures), from ffmpeg's
# signalstats: "YAVG SATAVG HUE YLOW YHIGH"
# (luma average, saturation average, hue average in degrees, luma 10th
# and 90th percentile).
pic_stats() {
	# Decoded from the start (seeking into the stream loses the reference
	# pictures), the first 2.5 seconds dropped by the filter. The hue is
	# the direction of the average color (atan2 of the average V and U
	# around 128): a hue rotation turns it by the rotation, also in a
	# picture with little color (the average of each pixel's hue does
	# not: nearly gray pixels have random hues).
	ffmpeg -v error -i "$1" -an -vf "trim=start=2.5,signalstats,metadata=print:file=-" \
		-f null - 2>/dev/null |
	awk -F= '
		/signalstats.YAVG=/   { y += $2; n++ }
		/signalstats.SATAVG=/ { s += $2 }
		/signalstats.UAVG=/   { u += $2 }
		/signalstats.VAVG=/   { v += $2 }
		/signalstats.YLOW=/   { lo += $2 }
		/signalstats.YHIGH=/  { hi += $2 }
		END {
			if (!n) exit
			h = atan2(v / n - 128, u / n - 128) * 180 / 3.14159265
			if (h < 0) h += 360
			printf "%.1f %.1f %.1f %.1f %.1f\n", y / n, s / n, h, lo / n, hi / n
		}'
}

# pstat N "STATS": field N of pic_stats (1 YAVG, 2 SATAVG, 3 HUEAVG, 4 YLOW,
# 5 YHIGH).
pstat() { echo "$2" | awk -v n="$1" '{ print $n }'; }

# hue_diff A B: the smaller angle between two hue averages (degrees).
hue_diff() { awk -v a="$1" -v b="$2" 'BEGIN { d = a - b; if (d < 0) d = -d; d = d % 360; if (d > 180) d = 360 - d; printf "%.1f", d }'; }

# level FILE: mean audio volume in dB (ffmpeg volumedetect), after the
# first second.
level() {
	ffmpeg -hide_banner -i "$1" -map 0:a -af "atrim=start=1,volumedetect" -f null - 2>&1 |
		sed -n 's/.*mean_volume: \(-*[0-9.]*\) dB.*/\1/p'
}

# aspect FILE: the stream's display aspect ratio (e.g. 4:3, 16:9).
# aspect_value RATIO: as a number (20:11 -> 1.82).
aspect_value() { echo "$1" | awk -F: '{ if ($2 > 0) printf "%.2f", $1 / $2; else print 0 }'; }
aspect() {
	ffprobe -v error -select_streams v:0 -show_entries stream=display_aspect_ratio \
		-of default=nw=1:nk=1 "$1" | head -1
}

# frame_rate FILE: the video frames per second in the stream, counted
# from the frames' time stamps (not the rate the stream signals: 720p
# with "H.264 Level 3.1" signals 60000/1001, by H.264 30 frames per
# second, and carries 60).
frame_rate() {
	ffprobe -v error -select_streams v:0 -show_entries packet=pts_time -of csv=p=0 "$1" |
	awk -F, '$1 != "" && $1 != "N/A" { t = $1 + 0; if (!n || t < lo) lo = t; if (!n || t > hi) hi = t; n++ }
		END { if (n > 1 && hi > lo) printf "%.1f\n", (n - 1) / (hi - lo) }'
}

# picture_rate FILE: "FRAMES PICTURES" per second, after the first 2
# seconds (the encoder settling): every video frame, and those that carry
# a picture of their own (not a repeat: a frame under a tenth of the 75th
# percentile of the frame sizes is the encoder repeating the previous
# picture; a real picture of a video source, with its noise, is ten times
# larger and more).
picture_rate() {
	local d sel t0 n p75
	# Any awk (mawk on Debian/Ubuntu/Mint): no gawk functions.
	d=$(ffprobe -v error -select_streams v:0 -show_entries packet=pts_time,size -of csv=p=0 "$1" |
		awk -F, '$1 != "" && $1 != "N/A" { print $1 + 0, $2 + 0 }')
	[ -n "$d" ] || return 0
	t0=$(printf '%s\n' "$d" | sort -g | head -1 | cut -d' ' -f1)
	sel=$(printf '%s\n' "$d" | awk -v t0="$t0" '$1 >= t0 + 2')
	n=$(printf '%s\n' "$sel" | grep -c .)
	[ "$n" -ge 2 ] || return 0
	p75=$(printf '%s\n' "$sel" | cut -d' ' -f2 | sort -n | sed -n "$((n * 3 / 4 + 1))p")
	printf '%s\n' "$sel" | awk -v p="$p75" '
		NR == 1 { lo = hi = $1 }
		{ if ($1 < lo) lo = $1; if ($1 > hi) hi = $1; n++; if ($2 >= p / 10) k++ }
		END { if (hi > lo) printf "%.1f %.1f\n", (n - 1) / (hi - lo), (k - 1) / (hi - lo) }'
}

# check_contrast_up "STATS NEUTRAL" "STATS +100": contrast +100 measured.
# The levels are scaled away from black (16): a wider luma spread, or,
# when the scaled picture reaches the top (90th percentile 250 or more, a
# bright picture), the dark end (10th percentile) further from black: the
# top is cut off there, so the spread cannot show the gain.
check_contrast_up() {
	local lo0 hi0 lo hi
	lo0=$(pstat 4 "$1"); hi0=$(pstat 5 "$1"); lo=$(pstat 4 "$2"); hi=$(pstat 5 "$2")
	if awk -v h="$hi" 'BEGIN { exit !(h >= 250) }'; then
		check "contrast +100: levels further from black (bright picture, the top clipped)" \
			"$lo - 16 > 1.15 * ($lo0 - 16)" "10% $lo0 -> $lo, 90% $hi0 -> $hi"
	else
		check "contrast +100: wider luma spread" \
			"$hi - $lo > 1.15 * ($hi0 - $lo0)" "spread $(awk -v a="$lo0" -v b="$hi0" 'BEGIN { print b - a }') -> $(awk -v a="$lo" -v b="$hi" 'BEGIN { print b - a }')"
	fi
}
