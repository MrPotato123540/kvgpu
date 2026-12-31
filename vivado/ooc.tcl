# SPDX-License-Identifier: Apache-2.0
# Out-of-context synthesis: every unit alone, without pins and without the
# processor. Shows early which unit is too big or too slow.
#
#   vivado -mode batch -source vivado/ooc.tcl -tclargs all
#   vivado -mode batch -source vivado/ooc.tcl -tclargs kv_tex kv_frag -route
#
#   MODULE ...   only these units; "all" or nothing: the list below
#   -route       also place and route each unit; slower, but the times are real
#   -pipes 1|2   pixel pipelines of kvgpu_top, default 1
#   -units 1|2   vertex units of kvgpu_top, default 1
#   -out DIR     default reports/ooc
#   -threads N   default 8
source [file join [file dirname [file normalize [info script]]] common.tcl]
check_version

set units {
  kv_csr kv_cmd kv_axi_read kv_axi_write kv_tile kv_fbmem kv_geom kv_raster kv_ztest kv_interp kv_tex kv_frag kv_rop kvgpu_top
}
array set options [list out [file join $repo reports ooc] threads 8 route 0 pipes 1 units 1]
set chosen [parse_options $argv options {route}]
if {[llength $chosen] && $chosen ne "all"} { set units $chosen }
set_param general.maxThreads $options(threads)
set period [format %.3f [expr {1e9 / $board(clock_hz)}]]

set lines {}
set failed 0
foreach unit $units {
  puts "=== $unit"
  set folder [file join $options(out) $unit]
  file mkdir $folder
  if {[catch {
    create_project -in_memory -part $board(part)
    set_property target_language Verilog [current_project]
    read_verilog -sv [rtl_files]
    # The clock must exist during synthesis, or it does not optimise for it.
    set constraints [file join $folder clock.xdc]
    set file [open $constraints w]
    puts $file "create_clock -name clk -period $period \[get_ports clk\]"
    close $file
    read_xdc -mode out_of_context $constraints
    set generics {}
    if {$unit eq "kvgpu_top"} { set generics [list -generic PIPES=$options(pipes) -generic UNITS=$options(units)] }
    synth_design -top $unit -part $board(part) -mode out_of_context -flatten_hierarchy rebuilt {*}$generics
    if {$options(route)} {
      opt_design
      place_design
      phys_opt_design
      route_design
    }
    write_reports $folder
    set slack [worst_slack setup]
    close_project
  } message]} {
    puts "ERROR: $unit: $message"
    lappend lines [list $unit failed $message]
    incr failed
    catch {close_project}
    continue
  }
  lappend lines [list $unit $slack [expr {$slack eq "" || $slack >= 0 ? "ok" : "too slow"}]]
}

set file [open [file join $options(out) summary.txt] w]
puts $file "part $board(part), period $period ns, [expr {$options(route) ? {routed} : {synthesis only, times are an estimate}}]"
puts $file [format "%-16s %10s  %s" unit slack_ns result]
foreach line $lines { puts $file [format "%-16s %10s  %s" {*}$line] }
close $file
puts [string repeat - 60]
foreach line $lines { puts [format "%-16s %10s  %s" {*}$line] }
puts "Reports: $options(out)"
if {$failed} { exit 1 }
