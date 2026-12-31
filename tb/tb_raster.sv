// SPDX-License-Identifier: Apache-2.0
module tb_raster
  import kv_types_pkg::*;
(
  input  logic             clk,
  input  logic             rst,
  input  logic             tri_valid,
  output logic             tri_ready,
  input  edges_t           edges,
  input  slot_t            tri_slot,
  output logic             out_valid,
  input  logic             out_ready,
  output pixel_t           out,
  output logic [2:0][42:0] out_e
);
  logic walking;
  kv_raster dut (.*);
  logic unused;
  assign unused = walking;
endmodule
