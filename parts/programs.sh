# SPDX-License-Identifier: GPL-2.0
# shellcheck shell=bash
# The programs: settings window (gchd-settings-gui), text menu
# (gchd-settings), OBS plugin, installer. The tester uses the program as
# told; the suite checks the result through the driver. They run on the
# composite input (a source there gives the OBS cases a picture; the
# settings themselves need none).

PROFILE_DIR=${XDG_CONFIG_HOME:-$HOME/.config}/elgato-gchd/profiles
PNAME="Suite test"
# The test profile's file (removed before a save case and checked after a
# delete).
pfile() { echo "${PROFILE_DIR:?}/${PNAME:?}.conf"; }
pfile_rm() { rm -f -- "$(pfile)"; }

# A program's start: composite, the settings at their defaults.
p_setup() {
	input 2
	size 720 480
	ctl brightness=0,contrast=0,saturation=0,hue=0,analog_audio_gain_db=0,stretch_sd_input=0
	ctl video_bitrate_mode=1,video_bitrate=11250000
	unset "HAVE[psrc]"
	have psrc "Is a source (switched on) connected to the composite input, and nothing to the other inputs?"
}
# in_range VALUE LO HI: VALUE between LO and HI.
in_range() { awk -v v="$1" -v a="$2" -v b="$3" 'BEGIN { exit !(v >= a && v <= b) }'; }
# vcheck CONTROL LO HI TITLE: the control's value between LO and HI.
vcheck() {
	local x
	x=$(v "$1")
	if [ -n "$x" ] && in_range "$x" "$2" "$3"; then result PASS "$4 ($1 $x)"
	else result FAIL "$4 ($1 ${x:-none}, expected $2 to $3)"; fi
}
# pcheck_deleted: the test profile is gone.
pcheck_deleted() {
	if [ -e "$(pfile)" ]; then result FAIL "profile deleted"; else result PASS "profile deleted"; fi
}

# ------------------------------------------------------------ settings window

w_setup() {
	p_setup
	unset "HAVE[gui]"
	if command -v gchd-settings-gui >/dev/null; then HAVE["gui"]=1; else
		HAVE["gui"]=0; say "${R}The settings window (gchd-settings-gui) is not installed: its cases are skipped.${N}"; fi
	[ "${HAVE["gui"]}" = 1 ] || return 0
	prompt "Open the settings window from the system menu (Preferences > Hardware > Elgato Game Capture HD; in some desktops under Settings). Keep it open for the next steps."
}
w_open() {
	needs gui || return
	confirm "The window 'Elgato Game Capture HD' is open and shows the device and Input: Composite?"
}
w_input() {
	needs gui || return
	prompt "In the window choose Input: S-Video."
	sleep 2
	expect "input S-video set by the window" "^3$" cur_input
	prompt "Choose Input: Composite again."
	sleep 2
	expect "input composite set by the window" "^2$" cur_input
}
w_size() {
	needs gui || return
	prompt "Choose Output size: 640x480."
	sleep 2
	expect "640x480 set by the window" "^640x480$" cur_size
	prompt "Choose the first output size (720x480 NTSC / 720x576 PAL)."
	sleep 2
	expect "720x480/576 set by the window" "^720x(480|576)$" cur_size
}
w_bitrate() {
	needs gui || return
	prompt "Move the Bitrate slider to about 6.00 Mbit/s (it shows VBR)."
	sleep 2
	expect "VBR set by the window" "^0$" v video_bitrate_mode
	vcheck video_bitrate 10000000 14000000 "about 6.00 Mbit/s average (12 Mbit/s)"
	prompt "Move the Bitrate slider to the right end (CBR)."
	sleep 2
	expect "CBR set by the window" "^1$" v video_bitrate_mode
	vcheck video_bitrate 11250000 11250000 "the highest, 11.25 Mbit/s"
}
w_stretch() {
	needs gui || return
	prompt "Switch 'Stretch SD input' on."
	sleep 2
	expect "stretch on" "^1$" v stretch_sd_input
	prompt "Switch it off again."
	sleep 2
	expect "stretch off" "^0$" v stretch_sd_input
}
w_picture() {
	needs gui || return
	prompt "Move Brightness to about +50."
	sleep 2
	vcheck brightness 40 60 "brightness about +50"
	prompt "Move Audio gain to about +6 dB."
	sleep 2
	vcheck analog_audio_gain_db 4 8 "audio gain about +6"
	prompt "Press 'Reset picture'."
	sleep 2
	expect "picture reset" "^0$" v brightness
	ctl analog_audio_gain_db=0
}
w_follow() {
	needs gui || return
	ctl brightness=-40
	sleep 3
	confirm "The window shows Brightness -40 (changed by another program)?"
	ctl brightness=0
}
w_hidden() {
	needs gui || return
	prompt "In the window choose Input: HDMI."
	sleep 2
	expect "input HDMI set by the window" "^0$" cur_input
	confirm "'HDMI color range' appeared and 'Stretch SD input' went away?"
	prompt "Choose Input: Composite again."
	sleep 2
	expect "input composite set by the window" "^2$" cur_input
	confirm "'Stretch SD input' appeared again and 'HDMI color range' went away?"
}
w_help() {
	needs gui || return
	confirm "Resting the mouse on a setting's name, and on its control (slider, list, switch), shows a short help?"
}
w_profiles() {
	needs gui || return
	pfile_rm
	ctl brightness=12
	prompt "Press Save, enter the name '$PNAME' and save."
	sleep 1
	expect "profile saved" "^brightness=12$" grep -x "brightness=12" "$(pfile)"
	ctl brightness=0
	prompt "Choose '$PNAME' in the Profile list and press Load."
	sleep 2
	expect "profile loaded" "^12$" v brightness
	prompt "Choose '$PNAME' and press Delete (answer the question)."
	sleep 1
	pcheck_deleted
	ctl brightness=0
}
w_unplug() {
	needs gui || return
	prompt "Unplug the Elgato's USB cable and look at the window."
	confirm "The window says no device is found, and its settings are grayed out?"
	prompt "Plug the Elgato's USB cable in again."
	wait_dev 20 || { result FAIL "device not back"; return; }
	sleep 3
	confirm "The window shows the device again and its settings can be changed?"
	prompt "Close the window."
}

part window "Settings window" w_setup
tcase window deep "opens with the device" w_open
tcase window deep "input set by the window" w_input
tcase window deep "output size set by the window" w_size
tcase window deep "bitrate set by the window" w_bitrate
tcase window deep "stretch set by the window" w_stretch
tcase window deep "picture and audio gain, reset" w_picture
tcase window deep "follows changes by other programs" w_follow
tcase window deep "settings of the input shown" w_hidden
tcase window deep "help" w_help
tcase window deep "profiles: save, load, delete" w_profiles
tcase window deep "device unplugged and back" w_unplug

# ------------------------------------------------------------ text menu

m_setup() {
	p_setup
	unset "HAVE[tmenu]"
	if command -v gchd-settings >/dev/null; then HAVE["tmenu"]=1; else
		HAVE["tmenu"]=0; say "${R}The text menu (gchd-settings) is not installed: its cases are skipped.${N}"; fi
	[ "${HAVE["tmenu"]}" = 1 ] || return 0
	prompt "Open a second terminal and run: gchd-settings   Keep it open for the next steps."
}
m_input() {
	needs tmenu || return
	prompt "In the text menu choose Input, then S-Video."
	sleep 2
	expect "input S-video set by the menu" "^3$" cur_input
	prompt "Choose Input, then Composite."
	sleep 2
	expect "input composite set by the menu" "^2$" cur_input
}
m_size() {
	needs tmenu || return
	prompt "Choose Output size, then 640x480."
	sleep 2
	expect "640x480 set by the menu" "^640x480$" cur_size
	prompt "Choose Output size, then the first one (720x480 / 720x576)."
	sleep 2
	expect "720x480/576 set by the menu" "^720x(480|576)$" cur_size
}
m_bitrate() {
	needs tmenu || return
	prompt "Choose Bitrate and enter 6.00."
	sleep 2
	expect "VBR set by the menu" "^0$" v video_bitrate_mode
	vcheck video_bitrate 11900000 12100000 "6.00 Mbit/s average (12 Mbit/s)"
	confirm "The main menu shows 'Bitrate: 6.00 Mbit/s (VBR)' (the value you entered, with a decimal point)?"
	ctl video_bitrate_mode=1,video_bitrate=11250000
}
m_settings() {
	needs tmenu || return
	prompt "Choose Stretch SD input, then On."
	sleep 2
	expect "stretch on" "^1$" v stretch_sd_input
	prompt "Choose Picture, Brightness, and enter 25."
	sleep 2
	expect "brightness 25" "^25$" v brightness
	ctl stretch_sd_input=0,brightness=0
	confirm "The Stretch SD input menu has a short help text?"
	prompt "Choose Input, then HDMI."
	sleep 2
	expect "input HDMI set by the menu" "^0$" cur_input
	confirm "The menu now lists 'HDMI color range' and no longer 'Stretch SD input'?"
	prompt "Choose Input, then Composite."
	sleep 2
	expect "input composite set by the menu" "^2$" cur_input
	confirm "The menu lists 'Stretch SD input' again and no longer 'HDMI color range'?"
}
m_profiles() {
	needs tmenu || return
	pfile_rm
	prompt "Choose Picture, Brightness, and enter 12."
	sleep 1
	expect "brightness 12" "^12$" v brightness
	prompt "Choose Profiles, Save, a new profile, name '$PNAME'."
	sleep 1
	expect "profile saved" "^brightness=12$" grep -x "brightness=12" "$(pfile)"
	prompt "Choose Picture, then 'Reset (all 0)'."
	sleep 1
	expect "picture reset by the menu" "^0$" v brightness
	prompt "Choose Profiles, Load, '$PNAME'."
	sleep 2
	expect "profile loaded" "^12$" v brightness
	prompt "Choose Profiles, Delete, '$PNAME' (answer the question)."
	sleep 1
	pcheck_deleted
	prompt "Quit the menu."
	ctl brightness=0
}

part menu "Text menu" m_setup
tcase menu deep "input set by the menu" m_input
tcase menu deep "output size set by the menu" m_size
tcase menu deep "bitrate set by the menu" m_bitrate
tcase menu deep "stretch, picture; settings of the input shown" m_settings
tcase menu deep "profiles: save, load, delete" m_profiles

# ------------------------------------------------------------ OBS plugin

o_setup() {
	p_setup
	unset "HAVE[obs]"
	if command -v obs >/dev/null && [ -e "$HOME/.config/obs-studio/plugins/obs-elgato-gchd" ]; then HAVE["obs"]=1; else
		HAVE["obs"]=0; say "${R}OBS or the plugin (installer: --obs) is not installed: its cases are skipped.${N}"; fi
	[ "${HAVE["obs"]}" = 1 ] || return 0
	prompt "Start OBS and keep it open for the next steps."
	prompt "In OBS add a source 'Elgato Game Capture HD' (or use one you have)."
	prompt "Open the source's properties and choose Input: Composite."
}
o_picture() {
	needs obs psrc || return
	confirm "OBS shows the composite source's picture, with sound?"
}
o_input() {
	needs obs || return
	prompt "In the source's properties choose Input: S-Video, wait 2 s."
	sleep 1
	expect "input S-video set by OBS" "^3$" cur_input
	prompt "Choose Input: Composite again, wait 2 s."
	sleep 1
	expect "input composite set by OBS" "^2$" cur_input
}
o_size() {
	needs obs || return
	prompt "Choose Output size: 640x480, wait 2 s."
	sleep 1
	expect "640x480 set by OBS" "^640x480$" cur_size
	prompt "Choose the first output size (720x480 NTSC / 720x576 PAL), wait 2 s."
	sleep 1
	expect "720x480/576 set by OBS" "^720x(480|576)$" cur_size
}
# A value typed in the number field next to a slider.
o_bitrate() {
	needs obs || return
	prompt "Type 6.00 in the number field next to the Bitrate slider and press Tab."
	sleep 2
	expect "VBR set by the typed value" "^0$" v video_bitrate_mode
	vcheck video_bitrate 11900000 12100000 "6.00 Mbit/s average (12 Mbit/s)"
	prompt "Type 30 in the number field next to the Brightness slider and press Tab."
	sleep 2
	expect "brightness 30 set by the typed value" "^30$" v brightness
	prompt "Type 11.25 next to Bitrate and 0 next to Brightness (Tab after each)."
	sleep 2
	expect "CBR set by the typed value" "^1$" v video_bitrate_mode
	expect "brightness 0 set by the typed value" "^0$" v brightness
}
# A slider moved with the mouse.
o_sliders() {
	needs obs || return
	prompt "Drag the Bitrate slider with the mouse to about the middle and let go."
	sleep 2
	expect "bitrate changed by the slider (VBR)" "^0$" v video_bitrate_mode
	prompt "Drag the Brightness slider with the mouse far to the right and let go."
	sleep 2
	vcheck brightness 30 100 "brightness changed by the slider"
	confirm "OBS's preview got lighter?"
	prompt "Type 11.25 next to Bitrate and 0 next to Brightness (Tab after each)."
	sleep 2
	expect "brightness 0" "^0$" v brightness
}
o_settings() {
	needs obs || return
	prompt "Switch 'Stretch SD input' on."
	sleep 2
	expect "stretch on set by OBS" "^1$" v stretch_sd_input
	prompt "Switch 'Stretch SD input' off."
	sleep 2
	expect "stretch off set by OBS" "^0$" v stretch_sd_input
}
o_follow() {
	needs obs || return
	ctl brightness=-40
	sleep 3
	confirm "The open properties show Brightness -40 (changed by another program)?"
	ctl brightness=0
}
o_help() {
	needs obs || return
	# OBS draws its help icon next to lists and switches only; for number
	# properties (sliders) it shows the help as the number field's tooltip.
	confirm "Lists and switches have OBS's help icon with a short help, and the sliders (bitrate, picture, audio gain) show their help when the mouse rests on the number field next to them?"
}
o_profiles() {
	needs obs || return
	pfile_rm
	prompt "Set Brightness to 12."
	sleep 2
	expect "brightness 12 set by OBS" "^12$" v brightness
	prompt "In 'Profiles' type the name '$PNAME' and press Save."
	sleep 1
	expect "profile saved" "^brightness=12$" grep -x "brightness=12" "$(pfile)"
	prompt "Set Brightness to 0."
	sleep 2
	expect "brightness 0 set by OBS" "^0$" v brightness
	prompt "Choose '$PNAME' and press Load."
	sleep 2
	expect "profile loaded" "^12$" v brightness
	prompt "Choose '$PNAME' and press Delete (answer the question)."
	sleep 1
	pcheck_deleted
	ctl brightness=0
}
o_signal() {
	needs obs psrc || return
	prompt "Pull the yellow video cable from the composite input and look at OBS's preview for 5 s."
	confirm "OBS shows a black picture while the cable is out (not the last picture frozen)?"
	prompt "Put the cable back and wait until the picture is back."
	confirm "The picture came back by itself in OBS?"
	prompt "Close OBS."
}

part obs "OBS plugin" o_setup
tcase obs deep "picture" o_picture
tcase obs deep "input set by OBS" o_input
tcase obs deep "output size set by OBS" o_size
tcase obs deep "bitrate and brightness: value typed" o_bitrate
tcase obs deep "bitrate and brightness: slider moved" o_sliders
tcase obs deep "stretch set by OBS" o_settings
tcase obs deep "follows changes by other programs" o_follow
tcase obs deep "help" o_help
tcase obs deep "profiles: save, load, delete" o_profiles
tcase obs deep "signal lost: black picture, back by itself" o_signal

# ------------------------------------------------------------ installer

INST_DIR=
i_setup() {
	local d
	INST_DIR=
	for d in "${REPO_DIR:-}" "$HOME/gchd-linux" "$HOME/elgato-gchd"; do
		[ -n "$d" ] && [ -f "$d/install-driver.sh" ] && { INST_DIR=$d; break; }
	done
	unset "HAVE[inst]"
	if [ -n "$INST_DIR" ]; then HAVE["inst"]=1; say "installer: $INST_DIR/install-driver.sh"; else
		HAVE["inst"]=0; say "${R}No driver source folder with install-driver.sh (~/gchd-linux, ~/elgato-gchd or --repo DIR): the installer cases are skipped.${N}"; fi
}
inst() { log "\$ bash $INST_DIR/install-driver.sh $*"; bash "$INST_DIR/install-driver.sh" "$@" --in-terminal < /dev/null >> "$LOG" 2>&1; }
src_version() { sed -n 's/^PACKAGE_VERSION="\(.*\)"/\1/p' "$INST_DIR/src/driver/dkms.conf"; }
# i_files: 1 when the files of every part are installed (missing ones
# are logged).
i_files() {
	local f ok=1
	for f in /etc/udev/rules.d/*elgato-gchd*.rules /usr/local/bin/gchd-profile /usr/local/bin/gchd-settings \
		/usr/local/bin/gchd-settings-gui /usr/local/share/applications/elgato-gchd-settings.desktop \
		"$HOME/.config/obs-studio/plugins/obs-elgato-gchd"; do
		[ -e "$f" ] || { ok=0; log "missing: $f"; }
	done
	echo $ok
}
i_update() {
	needs inst || return
	ctl brightness=15
	if inst --all --yes; then result PASS "installer (update, every part): finished"; else result FAIL "installer: failed (see the log)"; return; fi
	expect "driver of the source folder loaded" "^$(src_version)$" driver_version
	expect "files of every part installed" "^1$" i_files
	expect "firmware installed: four files, owned by root, readable by all" "^(root -rw-r--r-- ){4}$" sh -c "stat -c '%U %A' /lib/firmware/gchd/* | tr '\n' ' '"
	expect "menu entry in Preferences > Hardware" "Categories=Settings;HardwareSettings;" cat /usr/local/share/applications/elgato-gchd-settings.desktop
	wait_dev 20 || { result FAIL "device not back after the update"; return; }
	sleep 2
	expect "settings kept by the update" "^15$" v brightness
	ctl brightness=0
}
i_uninstall() {
	needs inst || return
	if ! ls "$INST_DIR"/firmware/GameCaptureSetup*.msi >/dev/null 2>&1; then
		result SKIP "needs Elgato's GameCaptureSetup*.msi in $INST_DIR/firmware (to install the firmware again)"
		return
	fi
	if inst --uninstall --yes; then result PASS "uninstall: finished"; else result FAIL "uninstall: failed (see the log)"; fi
	expect "driver removed" "^0$" sh -c "lsmod | grep -c '^elgato_gchd '"
	expect "firmware removed" "^0$" sh -c "ls /lib/firmware/gchd 2>/dev/null | wc -l"
	expect "programs removed" "^0$" sh -c "ls /usr/local/bin/gchd-* /usr/local/share/applications/elgato-gchd-settings.desktop 2>/dev/null | wc -l"
	expect "OBS plugin removed" "^0$" sh -c "ls -d $HOME/.config/obs-studio/plugins/obs-elgato-gchd 2>/dev/null | wc -l"
	if inst --all --yes; then result PASS "installed again (firmware extracted)"; else result FAIL "install again: failed (see the log)"; return; fi
	expect "files of every part installed" "^1$" i_files
	# wait_dev (in replug_usb) sets DEV (the device name may change with the new udev rule).
	replug_usb || { result FAIL "device not back"; return; }
	input 2
	capture 6 noaudio >/dev/null && result PASS "capture after the new installation"
}

part install "Installer" i_setup
tcase install deep "update: every part, settings kept" i_update
tcase install deep "uninstall (firmware too) and install again" i_uninstall
