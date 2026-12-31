// SPDX-License-Identifier: Apache-2.0
module tb_frag
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic                         clk,
  input  logic                         rst,
  input  logic [127:0][31:0]           st,
  input  logic                         lut_we,
  input  logic [1:0]                   lut_table,
  input  logic [9:0]                   lut_addr,
  input  logic [31:0]                  lut_data,
  input  values_bus_t                  values,
  input  logic                         in_valid,
  input  pixel_t                       in,
  input  values_t                      in_v,
  input  logic [3:0][12:0]             in_t0,
  input  logic [3:0][12:0]             in_t1,
  output logic                         out_valid,
  output shaded_t                      out
);
  kv_frag dut (.lut_table(lut_e'(lut_table)), .*);
endmodule
