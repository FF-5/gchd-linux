# SPDX-License-Identifier: GPL-2.0
# shellcheck shell=bash
# S-video input (input 3): the analog cases (analog.sh), as composite.

svideo_setup() { AIN=3; ANAME=S-video; a_setup; }
part svideo "S-video" svideo_setup a_rounds a_round "TV system"
analog_cases svideo
