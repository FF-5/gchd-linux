# SPDX-License-Identifier: GPL-2.0
cmake_minimum_required(VERSION 3.16)
project(obs-elgato-gchd C CXX)

find_package(PkgConfig REQUIRED)
# OBS 28 or later (Qt 6); the code uses no function deprecated up to OBS 33.
# OBS's CMake package, not its pkg-config file: from OBS 31 on libobs.pc
# carries the compile options of OBS's own build (-std=gnu17 also for C++,
# -Werror).
# (Its version file accepts only the same major version: checked here.)
find_package(libobs REQUIRED)
if(libobs_VERSION VERSION_LESS 28)
	message(FATAL_ERROR "libobs ${libobs_VERSION}: the plugin needs OBS 28 or later")
endif()
message(STATUS "Building for libobs ${libobs_VERSION}")
find_package(obs-frontend-api REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
# Question boxes (profiles) with the Qt of OBS's user interface.
find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_library(obs-elgato-gchd MODULE gchd-source.c gchd-dialog.cpp)
set_target_properties(obs-elgato-gchd PROPERTIES PREFIX "" CXX_STANDARD 17)
target_compile_options(obs-elgato-gchd PRIVATE -Wall -Wextra)
target_link_libraries(obs-elgato-gchd PRIVATE OBS::libobs PkgConfig::FFMPEG
	OBS::obs-frontend-api Qt6::Widgets)

# Per-user plugin folder of OBS (no administrator rights needed), in OBS's
# configuration folder: $XDG_CONFIG_HOME, inside the OBS Flatpak
# ~/.var/app/com.obsproject.Studio/config.
if(DEFINED ENV{XDG_CONFIG_HOME} AND NOT "$ENV{XDG_CONFIG_HOME}" STREQUAL "")
	set(OBS_USER_PLUGINS "$ENV{XDG_CONFIG_HOME}/obs-studio/plugins")
else()
	set(OBS_USER_PLUGINS "$ENV{HOME}/.config/obs-studio/plugins")
endif()
install(TARGETS obs-elgato-gchd
	LIBRARY DESTINATION "${OBS_USER_PLUGINS}/obs-elgato-gchd/bin/64bit")
