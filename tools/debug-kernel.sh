#!/bin/bash
# Build and install a debug kernel for the driver's memory and locking
# checks: KASAN (use after free, out of bounds), lockdep (lock order,
# sleeping in atomic context), UBSAN, kmemleak, list and work-object
# debugging. It is installed next to the distribution's kernel, which stays
# the default: the debug kernel is booted once with grub-reboot.
#
#   tools/debug-kernel.sh build     download, configure, build the packages
#   tools/debug-kernel.sh install   install them and boot the debug kernel
#                                   once at the next restart
#   tools/debug-kernel.sh remove    uninstall the debug kernel
#
# Source: kernel.org linux-6.8.12 (the version of Ubuntu 24.04's kernel),
# checked against kernel.org's sha256sums.asc. Configuration: the running
# kernel's, reduced to the modules loaded now (localmodconfig): plug the
# device in and load the driver before "build", and use the computer as
# usual for a while before (network, sound, USB sticks) so that their
# modules are loaded too; what is not loaded then is missing in the debug
# kernel (the usual kernel is not changed). Work directory: ~/gchd-debug-kernel (about 25 GB
# during the build; "remove" deletes it). The build takes 20 to 90 minutes.
#
# Secure Boot: the debug kernel is not signed by the distribution. With
# Secure Boot on, "install" signs it with the machine owner key (MOK) that
# DKMS created (/var/lib/shim-signed/mok), if there is one; otherwise turn
# Secure Boot off in the firmware settings for the test. The usual kernel
# is booted from the boot menu (see "install").
#
# In VirtualBox: the debug kernel does not load the Guest Additions modules
# (vboxguest, vboxsf, vboxvideo; they hang its boot), so shared folders,
# the shared clipboard and window resizing are off while it runs.
#
# Needs: build-essential bc bison flex libssl-dev libelf-dev zstd
# debhelper rsync cpio kmod (asked for), sbsigntool with Secure Boot.

set -eu
VER=6.8.12
NAME=gchd-debug
VBOX_MODULES=vboxguest,vboxsf,vboxvideo
# Built-in command line: no VirtualBox guest modules (see below); every
# KASAN error reported, not only the first of each boot.
CMDLINE="module_blacklist=$VBOX_MODULES kasan_multi_shot"
DIR=$HOME/gchd-debug-kernel
SRC=$DIR/linux-$VER
URL=https://cdn.kernel.org/pub/linux/kernel/v6.x

die() { echo "debug-kernel: $*" >&2; exit 1; }

do_build() {
	local pkgs="build-essential bc bison flex libssl-dev libelf-dev zstd debhelper rsync cpio kmod" missing='' p
	for p in $pkgs; do
		dpkg -s "$p" >/dev/null 2>&1 || missing="$missing $p"
	done
	if [ -n "$missing" ]; then
		read -r -p "Install$missing with apt-get? [y/N] " a
		[[ "$a" == [yY]* ]] || die "needed:$missing"
		# shellcheck disable=SC2086
		sudo apt-get install -y $missing
	fi
	lsmod | grep -q '^elgato_gchd ' ||
		die "load the driver first (plug the device in; sudo modprobe elgato_gchd)"

	mkdir -p "$DIR"
	cd "$DIR"
	[ -f "linux-$VER.tar.xz" ] || curl -fL -o "linux-$VER.tar.xz" "$URL/linux-$VER.tar.xz"
	curl -fsSL -o sha256sums.asc "$URL/sha256sums.asc"
	grep " linux-$VER.tar.xz\$" sha256sums.asc | sha256sum -c - ||
		die "checksum of linux-$VER.tar.xz does not match"
	rm -rf "$SRC"
	tar -xf "linux-$VER.tar.xz"
	cd "$SRC"

	cp "/boot/config-$(uname -r)" .config
	lsmod > "$DIR/lsmod.txt"
	yes '' | make LSMOD="$DIR/lsmod.txt" localmodconfig >/dev/null
	scripts/config \
		--set-str LOCALVERSION "-$NAME" --disable LOCALVERSION_AUTO \
		--set-str SYSTEM_TRUSTED_KEYS "" --set-str SYSTEM_REVOCATION_KEYS "" \
		--disable DEBUG_INFO_DWARF5 --disable DEBUG_INFO_DWARF4 \
		--disable DEBUG_INFO_DWARF_TOOLCHAIN_DEFAULT --disable DEBUG_INFO_BTF \
		--enable DEBUG_INFO_NONE \
		--enable KASAN --enable KASAN_GENERIC --enable KASAN_INLINE \
		--enable KFENCE \
		--enable PROVE_LOCKING --enable DEBUG_ATOMIC_SLEEP --enable DEBUG_MUTEXES \
		--enable DEBUG_SPINLOCK --enable DEBUG_LOCKDEP \
		--enable DEBUG_KMEMLEAK --disable DEBUG_KMEMLEAK_DEFAULT_OFF \
		--set-val DEBUG_KMEMLEAK_MEM_POOL_SIZE 160000 \
		--enable UBSAN --enable UBSAN_BOUNDS --enable UBSAN_SHIFT \
		--enable DEBUG_LIST --enable DEBUG_OBJECTS --enable DEBUG_OBJECTS_WORK \
		--enable DEBUG_OBJECTS_TIMERS --enable DEBUG_OBJECTS_FREE \
		--enable MEDIA_SUPPORT_FILTER --enable MEDIA_USB_SUPPORT \
		--enable MEDIA_CAMERA_SUPPORT --module USB_VIDEO_CLASS \
		--enable CMDLINE_BOOL --disable CMDLINE_OVERRIDE \
		--set-str CMDLINE "$CMDLINE"
	# The VirtualBox guest modules (built by the Guest Additions for every
	# new kernel) leave the interrupt and RCU state wrong when they load on
	# this kernel; a CPU then stalls and the boot hangs. The debug kernel
	# never loads them (its built-in command line); the usual kernel does.
	# The video buffer modules the driver uses (videobuf2) have no menu
	# entry: localmodconfig drops them when no driver of the kernel selects
	# them. The UVC webcam driver (USB_VIDEO_CLASS) selects them.
	make olddefconfig >/dev/null
	for o in KASAN PROVE_LOCKING DEBUG_KMEMLEAK UBSAN DEBUG_OBJECTS_WORK; do
		grep -q "^CONFIG_$o=y" .config || die "CONFIG_$o could not be enabled"
	done
	grep -qF "CONFIG_CMDLINE=\"$CMDLINE\"" .config ||
		die "the built-in command line could not be set"
	for o in VIDEO_DEV VIDEOBUF2_CORE VIDEOBUF2_V4L2 VIDEOBUF2_VMALLOC USB; do
		grep -q "^CONFIG_$o=[ym]" .config || die "CONFIG_$o (needed by the driver) is off"
	done
	# The packages carry no user or computer name.
	export KBUILD_BUILD_USER=gchd KBUILD_BUILD_HOST=debug-kernel
	export DEBFULLNAME="gchd debug kernel" DEBEMAIL=gchd@localhost
	echo "Building (20 to 90 minutes; log: ~/gchd-debug-kernel/build.log)"
	if ! make -j"$(nproc)" bindeb-pkg >"$DIR/build.log" 2>&1; then
		tail -n 15 "$DIR/build.log" | sed "s|$HOME|~|g"
		die "build failed (the end of the log is above)"
	fi
	ls "$DIR/linux-image-$VER-${NAME}"_*.deb "$DIR/linux-headers-$VER-${NAME}"_*.deb
	echo "Built. Next: tools/debug-kernel.sh install"
}

do_install() {
	local img hdr kernel=$VER-$NAME entry
	img=$(find "$DIR" -maxdepth 1 -name "linux-image-${kernel}_*.deb" | head -1)
	hdr=$(find "$DIR" -maxdepth 1 -name "linux-headers-${kernel}_*.deb" | head -1)
	[ -n "$img" ] && [ -n "$hdr" ] || die "no packages; run: tools/debug-kernel.sh build"
	# A DKMS module that does not build for the new kernel makes dpkg fail
	# although the kernel itself is installed: show the driver's build log
	# and go on, so the kernel can still be signed and booted.
	if ! sudo dpkg -i "$img" "$hdr"; then
		[ -f "/boot/vmlinuz-$kernel" ] || die "the kernel package did not install"
		local log
		for log in /var/lib/dkms/elgato-gchd/*/build/make.log; do
			sudo test -f "$log" || continue
			echo "--- end of $log ---"
			sudo tail -n 40 "$log" | sed "s|$HOME|~|g"
			echo "---"
		done
		echo "The kernel is installed, but a DKMS module did not build for it (see above)."
		echo "Once that is fixed: sudo dpkg --configure -a"
	fi

	if mokutil --sb-state 2>/dev/null | grep -q "SecureBoot enabled"; then
		local mok=/var/lib/shim-signed/mok
		if ! sudo test -f "$mok/MOK.priv" || ! sudo test -f "$mok/MOK.der"; then
			die "Secure Boot is on and there is no MOK in $mok: turn Secure Boot off for the test"
		fi
		command -v sbsign >/dev/null || sudo apt-get install -y sbsigntool
		sudo openssl x509 -inform der -in "$mok/MOK.der" -out "$DIR/MOK.pem"
		sudo sbsign --key "$mok/MOK.priv" --cert "$DIR/MOK.pem" \
			--output "$DIR/vmlinuz.signed" "/boot/vmlinuz-$kernel"
		sudo install -m 0600 "$DIR/vmlinuz.signed" "/boot/vmlinuz-$kernel"
		echo "Signed /boot/vmlinuz-$kernel with the MOK."
	fi

	sudo update-grub >/dev/null 2>&1
	entry=$(sudo awk -F"'" -v k="$kernel" '
		/^submenu / { sub_title = $2 }
		/^[ \t]*menuentry / && index($2, k) && $2 !~ /recovery/ { print sub_title ">" $2; exit }
	' /boot/grub/grub.cfg)
	[ -n "$entry" ] || die "no boot entry for $kernel in /boot/grub/grub.cfg"
	if grep -q '^GRUB_DEFAULT=saved' /etc/default/grub; then
		sudo grub-reboot "$entry"
		echo "The next restart boots $kernel once (then the usual kernel again)."
	else
		echo "At the next restart open the boot menu (hold Shift, or press Esc on"
		echo "UEFI computers, while the computer starts) and choose:"
		echo "  ${entry/>/ > }"
		echo "Without a choice the usual kernel starts."
	fi
}

do_remove() {
	local kernel=$VER-$NAME
	[ "$(uname -r)" != "$kernel" ] || die "running the debug kernel: restart into the usual kernel first"
	sudo dpkg -r "linux-image-$kernel" "linux-headers-$kernel" 2>/dev/null || true
	sudo update-grub >/dev/null 2>&1
	rm -rf "$DIR"
	echo "Removed."
}

case "${1:-}" in
build) do_build ;;
install) do_install ;;
remove) do_remove ;;
*) sed -n '2,30p' "$0"; exit 2 ;;
esac
