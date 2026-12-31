# SPDX-License-Identifier: Apache-2.0
# Shared by ooc.tcl and build.tcl. Tcl only: runs in Vivado on Windows and Linux.
set here [file normalize [file dirname [info script]]]
set repo [file dirname $here]
source [file join $here board.tcl]

# Packages first and in the order in which they use each other.
proc rtl_files {} {
  global repo
  set packages {kvgpu_pkg.sv kv_fp_pkg.sv kv_types_pkg.sv kv_mini_pkg.sv}
  set files {}
  foreach name $packages { lappend files [file join $repo rtl $name] }
  foreach path [lsort [glob -directory [file join $repo rtl] *.sv]] {
    if {[file tail $path] ni $packages} { lappend files $path }
  }
  return $files
}

proc check_version {} {
  set version [version -short]
  if {![string match 2024.1* $version]} {
    puts "WARNING: the scripts are written for Vivado 2024.1, this is $version"
  }
}

# Options "-name value" and "-flag" into the array of the caller; returns the rest.
proc parse_options {arguments array flags} {
  upvar 1 $array options
  set rest {}
  for {set i 0} {$i < [llength $arguments]} {incr i} {
    set word [lindex $arguments $i]
    set name [string range $word 1 end]
    if {![string match -* $word]} {
      lappend rest $word
    } elseif {$name in $flags} {
      set options($name) 1
    } elseif {[info exists options($name)]} {
      if {[incr i] >= [llength $arguments]} { error "$word needs a value" }
      set options($name) [lindex $arguments $i]
    } else {
      error "unknown option $word"
    }
  }
  return $rest
}

# Worst slack of the open design in ns, setup or hold.
proc worst_slack {kind} {
  set paths [get_timing_paths -max_paths 1 -nworst 1 -$kind]
  if {[llength $paths] == 0} { return {} }
  return [get_property SLACK [lindex $paths 0]]
}

# The files that tools/read_reports.py reads.
proc write_reports {folder} {
  file mkdir $folder
  report_utilization -file [file join $folder utilization.rpt]
  report_utilization -hierarchical -hierarchical_depth 6 -file [file join $folder utilization_hierarchical.rpt]
  report_timing_summary -max_paths 10 -report_unconstrained -file [file join $folder timing_summary.rpt]
  report_timing -setup -max_paths 10 -nworst 1 -path_type full -file [file join $folder timing_paths.rpt]
  # One line per path, enough of them to see the places behind the worst one.
  # Extra information only: a design must not fail for it.
  if {[catch {report_timing -setup -max_paths 300 -nworst 1 -path_type summary -file [file join $folder timing_list.rpt]} message]} {
    puts "WARNING: no timing_list.rpt: $message"
  }
}
