# SPDX-License-Identifier: Apache-2.0
# Runs ooc.tcl and build.tcl without Vivado: every Vivado command is replaced
# by a stand-in that knows its options and looks for the files it is given.
# Finds typing errors, wrong paths and wrong control flow, nothing more.
#
# usage: tclsh vivado/tests/test_scripts.tcl
set tests [file dirname [file normalize [info script]]]
set vivado [file dirname $tests]
set work [file join [expr {[info exists env(TMPDIR)] ? $env(TMPDIR) : "/tmp"}] kvgpu-tcl-[pid]]

proc fail {text} { puts "FAILED: $text"; exit 1 }

# command -> {options that take a value} {flags}
set commands {
  create_project {-part} {-force -in_memory}
  set_property {-dict} {}
  get_property {} {}
  current_project {} {}
  current_design {} {}
  current_fileset {} {}
  close_project {} {}
  close_design {} {}
  read_verilog {} {-sv}
  read_xdc {-mode} {}
  synth_design {-top -part -mode -flatten_hierarchy -generic} {}
  opt_design {} {}
  place_design {} {}
  phys_opt_design {} {}
  route_design {} {}
  report_utilization {-file -hierarchical_depth} {-hierarchical}
  report_timing_summary {-file -max_paths} {-report_unconstrained}
  report_timing {-file -max_paths -nworst -path_type} {-setup}
  report_route_status {-file} {}
  report_drc {-file} {}
  report_power {-file} {}
  report_clock_utilization {-file} {}
  get_timing_paths {-max_paths -nworst} {-setup -hold}
  set_param {} {}
  get_board_parts {} {-quiet -latest_file_version}
  add_files {-fileset} {-norecurse}
  get_files {} {}
  update_compile_order {-fileset} {}
  create_bd_design {} {}
  get_ipdefs {-filter} {-all}
  create_bd_cell {-type -vlnv -reference} {}
  create_bd_port {-dir -from -to} {}
  apply_bd_automation {-rule -config} {}
  connect_bd_net {} {}
  connect_bd_intf_net {} {}
  get_bd_pins {} {}
  get_bd_intf_pins {} {}
  get_bd_ports {} {}
  get_bd_addr_spaces {} {}
  get_bd_addr_segs {-of_objects} {-quiet}
  assign_bd_address {-offset -range -target_address_space} {-force}
  exclude_bd_addr_seg {-target_address_space} {}
  validate_bd_design {} {}
  save_bd_design {} {}
  generate_target {} {}
  make_wrapper {-files} {-top}
  get_runs {} {}
  launch_runs {-jobs -to_step} {}
  wait_on_run {} {}
  open_run {} {}
  write_hw_platform {-file} {-fixed -force -include_bit}
}

proc stand_in {name valued flags arguments} {
  global calls slack work
  lappend calls [linsert $arguments 0 $name]
  array set given {}
  set plain {}
  for {set i 0} {$i < [llength $arguments]} {incr i} {
    set word [lindex $arguments $i]
    if {[string match {-[a-z]*} $word]} {
      if {$word in $valued} { set given($word) [lindex $arguments [incr i]] } \
      elseif {$word in $flags} { set given($word) 1 } else { error "$name does not know $word" }
    } else { lappend plain $word }
  }
  if {[info exists given(-file)] && [string match report_* $name]} {
    if {![file isdirectory [file dirname $given(-file)]]} { error "$name: no folder for $given(-file)" }
    close [open $given(-file) w]
  }
  switch $name {
    read_verilog - read_xdc - add_files {
      foreach path [lindex $plain end] { if {![file exists $path]} { error "$name: no such file: $path" } }
    }
    get_timing_paths { return [list path] }
    get_property {
      switch [lindex $plain 0] {
        SLACK { return $slack }
        PROGRESS { return 100% }
        DIRECTORY { return $work }
        default { return 0 }
      }
    }
    make_wrapper { set path [file join $work system_wrapper.v]; close [open $path w]; return $path }
    get_board_parts { return "xilinx.com:kv260[expr {[string match *carrier* $plain] ? "_carrier" : "_som"}]:part0:1.4" }
    get_bd_pins - get_bd_intf_pins - get_bd_ports - get_runs - get_bd_addr_spaces - get_bd_addr_segs - get_files { return $plain }
    get_ipdefs {
      regexp {(xilinx.com:ip:\w+):} $given(-filter) all name
      return [list $name:1.9 $name:1.10]
    }
    create_bd_cell { return [lindex $plain end] }
  }
  return {}
}

# One script in its own interpreter, with its exit caught.
proc run_script {script arguments slack_ns} {
  global commands work
  set i [interp create]
  $i eval [list set slack $slack_ns]
  $i eval [list set work $work]
  $i eval {set calls {}}
  $i eval [list proc stand_in [info args stand_in] [info body stand_in]]
  foreach {name valued flags} $commands {
    $i eval [list proc $name args "stand_in $name [list $valued] [list $flags] \$args"]
  }
  $i eval {proc version {args} { return 2024.1.2 }}
  $i eval {rename exit real_exit; proc exit {{code 0}} { return -code error "exit $code" }}
  $i eval {rename exec real_exec; proc exec args { global calls; lappend calls $args
    set bif [lindex $args end]; if {![file exists $bif]} { error "no $bif" }; close [open [file join $::options(dir) kvgpu.bit.bin] w] }}
  $i eval {rename puts real_puts; proc puts args { if {[llength $args] > 1 && [lindex $args 0] ne "-nonewline"} { real_puts {*}$args } }}
  $i eval [list set argv $arguments]
  $i eval [list set argv0 vivado]
  set code [catch { $i eval [list source $script] } message]
  set calls [$i eval {set calls}]
  interp delete $i
  return [list $code $message $calls]
}

proc called {calls name} {
  set n 0
  foreach c $calls { if {[lindex $c 0] eq $name} { incr n } }
  return $n
}

file mkdir $work
close [open [file join $work system_wrapper.bit] w]
set ooc [file join $vivado ooc.tcl]
set build [file join $vivado build.tcl]

lassign [run_script $ooc [list all -out [file join $work ooc]] 0.4] code message calls
if {$code} { fail "ooc.tcl: $message" }
if {[called $calls synth_design] != 14} { fail "ooc.tcl: [called $calls synth_design] units" }
if {[called $calls route_design]} { fail "ooc.tcl routes without being asked" }
foreach c $calls {
  if {[lindex $c 0] ne "synth_design"} continue
  set unit [lindex $c [expr {[lsearch $c -top] + 1}]]
  if {![file exists [file join $vivado .. rtl $unit.sv]]} { fail "ooc.tcl: there is no $unit" }
}
lassign [run_script $ooc [list kv_tex -route -out [file join $work ooc2]] -0.4] code message calls
if {$code || [called $calls synth_design] != 1 || [called $calls route_design] != 1} { fail "ooc.tcl kv_tex -route: $message" }
set file [open [file join $work ooc2 summary.txt]]; set text [read $file]; close $file
if {![string match "*kv_tex*-0.4*too slow*" $text]} { fail "ooc.tcl summary: $text" }
lassign [run_script $ooc [list kvgpu_top -pipes 2 -units 2 -out [file join $work ooc3]] 0.4] code message calls
if {$code || ![string match "*-generic PIPES=2 -generic UNITS=2*" $calls]} { fail "ooc.tcl -pipes 2 -units 2: $message" }
lassign [run_script $ooc {-speed 3} 0] code message calls
if {!$code} { fail "ooc.tcl accepts unknown options" }

set common [list -dir [file join $work v] -out [file join $work impl]]
file mkdir [file join $work v]
lassign [run_script $build $common 0.1] code message calls
if {$message ne "exit 0"} { fail "build.tcl: $message" }
if {![file exists [file join $work v kvgpu.bit.bin]]} { fail "build.tcl made no kvgpu.bit.bin" }
lassign [run_script $build $common -0.1] code message calls
if {!$code || ![string match "*does not reach 200 MHz*" $message]} { fail "build.tcl goes on although it is too slow: $message" }
foreach c $calls { if {"write_bitstream" in $c} { fail "build.tcl writes a bitstream although it is too slow" } }
foreach {stop runs} {bd 0 synth 1 route 2} {
  lassign [run_script $build [concat $common -stop $stop] 0.1] code message calls
  if {$message ne "exit 0" || [called $calls launch_runs] != $runs} { fail "build.tcl -stop $stop: $message, [called $calls launch_runs] runs" }
}
lassign [run_script $build [concat $common -stop bd -pipes 2 -units 2] 0.1] code message calls
if {$message ne "exit 0" || ![string match "*CONFIG.PIPES 2 CONFIG.UNITS 2*" $calls]} { fail "build.tcl -pipes 2 -units 2: $message" }
lassign [run_script $build [concat $common -pipes 3] 0.1] code message calls
if {!$code || ![string match "*know 1 and 2*" $message]} { fail "build.tcl accepts three pipelines" }
file delete -force $work
puts "Vivado scripts: all checks passed"
