# SPDX-License-Identifier: Apache-2.0
# The complete design for the KV260: processor, GPU, clock, interrupt, fan.
# Ends with kvgpu.bit.bin, the file that the running system loads.
#
#   vivado -mode batch -source vivado/build.tcl
#   vivado -mode batch -source vivado/build.tcl -tclargs -stop bd
#
#   -stop bd|synth|route   end after this step (default: bitstream)
#   -dir DIR      working folder, default build/vivado. Windows allows only 260
#                 characters in a path, so a short one like C:/kv is safer there
#   -out DIR      reports, default reports/impl
#   -jobs N       default 4; each one needs several GB of memory
#   -pipes 1|2    pixel pipelines, default 1
#   -units 1|2    vertex units, default 1
#   -ila          mark the GPU's debug signals (see rtl/README.md)
source [file join [file dirname [file normalize [info script]]] common.tcl]
check_version

array set options [list stop bitstream dir [file join $repo build vivado] out [file join $repo reports impl] jobs 4 ila 0 pipes 1 units 1]
if {[llength [parse_options $argv options {ila}]]} { error "unexpected argument; see the top of build.tcl" }
if {$options(stop) ni {bd synth route bitstream}} { error "-stop knows bd, synth, route and bitstream" }
if {$options(pipes) ni {1 2} || $options(units) ni {1 2}} { error "-pipes and -units know 1 and 2" }
if {$tcl_platform(platform) eq "windows" && [string length [file normalize $options(dir)]] > 40} {
  puts "WARNING: a long working folder can fail on Windows, use for example -dir C:/kv"
}

proc finish {message} {
  puts "=== $message"
  exit 0
}

#----------------------------------------------------------------------
# Project
#----------------------------------------------------------------------
set board_part [lindex [get_board_parts -quiet "*:kv260_som:part0:*" -latest_file_version] 0]
if {$board_part eq ""} {
  error "The KV260 board files are missing. In Vivado: Tools > Vivado Store > Boards > Kria KV260 Vision AI Starter Kit SOM."
}
create_project -force kvgpu [file join $options(dir)] -part $board(part)
set_property board_part $board_part [current_project]
set carrier [lindex [get_board_parts -quiet "*:kv260_carrier:part0:*" -latest_file_version] 0]
set carrier_version [expr {$carrier eq "" ? "1.3" : [lindex [split $carrier :] end]}]
set_property board_connections "som240_1_connector xilinx.com:kv260_carrier:som240_1_connector:$carrier_version" [current_project]

add_files -norecurse [concat [rtl_files] [list [file join $here kvgpu_bd.v]]]
set_property file_type SystemVerilog [get_files *.sv]
add_files -fileset constrs_1 -norecurse [file join $here kv260.xdc]
update_compile_order -fileset sources_1

#----------------------------------------------------------------------
# Block design
#----------------------------------------------------------------------
create_bd_design system
# The newest version of an IP block that this Vivado has.
proc ip {type name} {
  set found [get_ipdefs -all -filter "VLNV =~ xilinx.com:ip:$type:* && UPGRADE_VERSIONS == \"\""]
  if {[llength $found] == 0} { error "this Vivado has no IP block $type for the KV260" }
  return [create_bd_cell -type ip -vlnv [lindex [lsort -dictionary $found] end] $name]
}
set ps [ip zynq_ultra_ps_e ps]
apply_bd_automation -rule xilinx.com:bd_rule:zynq_ultra_ps_e -config {apply_board_preset "1"} $ps
set_property -dict [list \
  CONFIG.PSU__FPGA_PL0_ENABLE {1} \
  CONFIG.PSU__CRL_APB__PL0_REF_CTRL__FREQMHZ [expr {$board(clock_hz) / 1000000}] \
  CONFIG.PSU__USE__M_AXI_GP0 {1} \
  CONFIG.PSU__MAXIGP0__DATA_WIDTH {32} \
  CONFIG.PSU__USE__M_AXI_GP1 {0} \
  CONFIG.PSU__USE__M_AXI_GP2 {0} \
  CONFIG.PSU__USE__S_AXI_GP2 {1} \
  CONFIG.PSU__SAXIGP2__DATA_WIDTH {128} \
  CONFIG.PSU__HIGH_ADDRESS__ENABLE {1} \
  CONFIG.PSU__USE__IRQ0 {1} \
  CONFIG.PSU__TTC0__WAVEOUT__ENABLE {1} \
  CONFIG.PSU__TTC0__WAVEOUT__IO {EMIO} \
] $ps

set gpu [create_bd_cell -type module -reference kvgpu_bd gpu]
set_property -dict [list CONFIG.ILA $options(ila) CONFIG.PIPES $options(pipes) CONFIG.UNITS $options(units)] $gpu
set reset [ip proc_sys_reset reset]
set control [ip smartconnect control]
set memory [ip smartconnect memory]
foreach cell [list $control $memory] { set_property -dict [list CONFIG.NUM_SI {1} CONFIG.NUM_MI {1}] $cell }

connect_bd_net [get_bd_pins ps/pl_clk0] [get_bd_pins ps/maxihpm0_fpd_aclk] [get_bd_pins ps/saxihp0_fpd_aclk] \
  [get_bd_pins reset/slowest_sync_clk] [get_bd_pins control/aclk] [get_bd_pins memory/aclk] [get_bd_pins gpu/clk]
connect_bd_net [get_bd_pins ps/pl_resetn0] [get_bd_pins reset/ext_reset_in]
connect_bd_net [get_bd_pins reset/peripheral_aresetn] [get_bd_pins gpu/rst_n] [get_bd_pins control/aresetn] [get_bd_pins memory/aresetn]
connect_bd_intf_net [get_bd_intf_pins ps/M_AXI_HPM0_FPD] [get_bd_intf_pins control/S00_AXI]
connect_bd_intf_net [get_bd_intf_pins control/M00_AXI] [get_bd_intf_pins gpu/s_axil]
connect_bd_intf_net [get_bd_intf_pins gpu/m_axi] [get_bd_intf_pins memory/S00_AXI]
connect_bd_intf_net [get_bd_intf_pins memory/M00_AXI] [get_bd_intf_pins ps/S_AXI_HP0_FPD]
if {$board(interrupt) != 0} { error "only pl_ps_irq0\[0\] is wired" }
connect_bd_net [get_bd_pins gpu/irq] [get_bd_pins ps/pl_ps_irq0]

# The fan runs at the speed that Linux sets through timer 0, as in AMD's
# starter design. Without this pin it always runs at full speed.
create_bd_port -dir O -from 0 -to 0 fan_en_b
set fan [ip xlslice fan]
set_property -dict [list CONFIG.DIN_WIDTH {3} CONFIG.DIN_FROM {2} CONFIG.DIN_TO {2} CONFIG.DOUT_WIDTH {1}] $fan
connect_bd_net [get_bd_pins ps/emio_ttc0_wave_o] [get_bd_pins fan/Din]
connect_bd_net [get_bd_pins fan/Dout] [get_bd_ports fan_en_b]

# Registers for the processor; both halves of the DDR4 for the GPU.
assign_bd_address -offset $board(registers_base) -range $board(registers_size) \
  -target_address_space [get_bd_addr_spaces ps/Data] [get_bd_addr_segs gpu/s_axil/*] -force
set master [get_bd_addr_spaces gpu/m_axi]
assign_bd_address -offset 0x000000000 -range 2G -target_address_space $master [get_bd_addr_segs ps/SAXIGP2/HP0_DDR_LOW] -force
assign_bd_address -offset 0x800000000 -range 2G -target_address_space $master [get_bd_addr_segs ps/SAXIGP2/HP0_DDR_HIGH] -force
foreach other [get_bd_addr_segs -quiet {ps/SAXIGP2/HP0_QSPI ps/SAXIGP2/HP0_LPS_OCM ps/SAXIGP2/HP0_PCIE_LOW}] {
  catch { exclude_bd_addr_seg -target_address_space $master $other }
}

validate_bd_design
save_bd_design
file mkdir $options(out)
set file [open [file join $options(out) address_map.txt] w]
foreach space [get_bd_addr_spaces] {
  foreach segment [get_bd_addr_segs -quiet -of_objects $space] {
    catch { puts $file [format "%-70s %s %s" $segment [get_property OFFSET $segment] [get_property RANGE $segment]] }
  }
}
close $file
set design [get_files system.bd]
generate_target all $design
add_files -norecurse [make_wrapper -files $design -top]
set_property top system_wrapper [current_fileset]
update_compile_order -fileset sources_1
if {$options(stop) eq "bd"} { finish "the block design is valid" }

#----------------------------------------------------------------------
# Synthesis, placement, routing
#----------------------------------------------------------------------
proc run {name jobs args} {
  launch_runs $name -jobs $jobs {*}$args
  wait_on_run $name
  if {[get_property PROGRESS [get_runs $name]] ne "100%" && ![llength $args]} {
    error "$name failed, see [file join [get_property DIRECTORY [get_runs $name]] runme.log]"
  }
}
set_property STEPS.SYNTH_DESIGN.ARGS.RETIMING true [get_runs synth_1]
set_property strategy Performance_ExplorePostRoutePhysOpt [get_runs impl_1]
run synth_1 $options(jobs)
if {$options(stop) eq "synth"} {
  open_run synth_1
  write_reports [file join $options(out) synth]
  finish "synthesis done, reports in $options(out)/synth"
}
run impl_1 $options(jobs)
open_run impl_1
write_reports $options(out)
report_route_status -file [file join $options(out) route_status.rpt]
report_drc -file [file join $options(out) drc.rpt]
report_power -file [file join $options(out) power.rpt]
report_clock_utilization -file [file join $options(out) clocks.rpt]
set setup [worst_slack setup]
set hold [worst_slack hold]
puts "=== worst slack: setup $setup ns, hold $hold ns"
if {$setup < 0 || $hold < 0} {
  error "The design does not reach [expr {$board(clock_hz) / 1000000}] MHz (setup $setup ns, hold $hold ns). No bitstream is written. Reports: $options(out)"
}
if {$options(stop) eq "route"} { finish "routed, reports in $options(out)" }
close_design

#----------------------------------------------------------------------
# Bitstream, and the form the FPGA manager of Linux wants
#----------------------------------------------------------------------
run impl_1 $options(jobs) -to_step write_bitstream
set bit [file join $options(dir) kvgpu.bit]
file copy -force [file join [get_property DIRECTORY [get_runs impl_1]] system_wrapper.bit] $bit
write_hw_platform -fixed -force -include_bit -file [file join $options(dir) kvgpu.xsa]
set bif [file join $options(dir) kvgpu.bif]
set file [open $bif w]
puts $file "all:\n{\n  \[destination_device = pl\] $bit\n}"
close $file
set bootgen [list bootgen -w on -arch zynqmp -process_bitstream bin -image $bif]
if {$tcl_platform(platform) eq "windows"} { set bootgen [concat [list cmd /c] $bootgen] }
if {[catch { exec {*}$bootgen } text] && ![file exists $bit.bin]} {
  error "bootgen failed: $text\nIt is a part of Vivado; run it by hand: $bootgen"
}
finish "done: $bit.bin"
