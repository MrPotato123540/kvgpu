# SPDX-License-Identifier: Apache-2.0
# Fan of the K26 module, active low: slow or full speed (pin A12 as in AMD's
# k26_base_starter_kit). The clock comes from the processor block.
set_property PACKAGE_PIN A12 [get_ports {fan_en_b[0]}]
set_property IOSTANDARD LVCMOS33 [get_ports {fan_en_b[0]}]
set_property SLEW SLOW [get_ports {fan_en_b[0]}]
set_property DRIVE 4 [get_ports {fan_en_b[0]}]
set_property BITSTREAM.GENERAL.COMPRESS TRUE [current_design]
