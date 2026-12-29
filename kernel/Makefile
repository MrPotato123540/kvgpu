# SPDX-License-Identifier: GPL-2.0-only
# make KERNEL_SRC=/path/to/kernel/build ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
ifneq ($(KERNELRELEASE),)
obj-m := kvgpu.o
kvgpu-y := kvgpu_drv.o kvgpu_job.o kvgpu_check.o kvgpu_fake.o
ccflags-y += -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-sign-compare
else
KERNEL_SRC ?= /lib/modules/$(shell uname -r)/build
modules modules_install clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(CURDIR) $@
.DEFAULT_GOAL := modules
.PHONY: modules modules_install clean
endif
