# SPDX-License-Identifier: GPL-2.0
obj-m += elgato_gchd.o
elgato_gchd-objs := core.o v4l2.o settings.o stream.o worker.o ctrls.o usb.o transcoder.o input.o hdmi.o component.o analog.o picture.o
# Module version: PACKAGE_VERSION of dkms.conf.
# The directory of this Makefile: $(src) is empty when make is called with
# KERNELRELEASE set (DKMS does) before kbuild takes over.
GCHD_DIR := $(dir $(realpath $(lastword $(MAKEFILE_LIST))))
GCHD_VERSION := $(shell sed -n 's/^PACKAGE_VERSION="\(.*\)"/\1/p' $(GCHD_DIR)dkms.conf)
ccflags-y += -DGCHD_VERSION='"$(GCHD_VERSION)"'
KDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)
all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
