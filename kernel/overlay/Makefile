# SPDX-License-Identifier: GPL-2.0-only
# kvgpu.dtbo, needs only cpp and dtc
CPP ?= cpp
DTC ?= dtc
kvgpu.dtbo: kvgpu.dtso kvgpu-board.h
	$(CPP) -nostdinc -undef -x assembler-with-cpp -I. $< | $(DTC) -@ -Wno-clocks_property -Wno-resets_property -Wno-interrupts_property -I dts -O dtb -o $@ -
clean:
	rm -f kvgpu.dtbo
.PHONY: clean
