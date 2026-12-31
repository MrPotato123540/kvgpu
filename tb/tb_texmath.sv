// SPDX-License-Identifier: Apache-2.0
module tb_texmath
  import kvgpu_pkg::*;
(
  input  logic              clk,
  input  logic [2:0][18:0]  d,
  output logic [2:0]        face,
  output logic [24:0]       u,
  output logic [24:0]       v,
  input  logic [1:0]        format,
  input  logic [127:0]      block,
  output logic [511:0]      rgba,
  input  logic [3:0][31:0]  t,
  input  logic [7:0]        wu,
  input  logic [7:0]        wv,
  output logic [3:0][12:0]  q
);
  kv_cube cube (.clk, .d, .face, .u, .v);
  kv_bcdec bcdec (.clk, .format(format_e'(format)), .block, .rgba);
  kv_texfilter filter (.clk, .t, .wu, .wv, .q);
endmodule
