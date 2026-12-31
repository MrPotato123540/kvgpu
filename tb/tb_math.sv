// SPDX-License-Identifier: Apache-2.0
// The arithmetic units side by side, for tb_math.cpp.
module tb_math
  import kv_fp_pkg::*;
(
  input  logic        clk,
  input  f32_t        a,
  input  f32_t        b,
  output f32_t        mul,
  output f32_t        add,
  input  logic [24:0] rx,
  output logic [25:0] ry,
  input  logic [17:0] sx,
  output logic [17:0] sy
);
  kv_fp_mul u_mul (.clk, .a, .b, .q(mul));
  kv_fp_add u_add (.clk, .a, .b, .q(add));
  kv_recip u_recip (.clk, .x(rx), .y(ry));
  kv_rsqrt u_rsqrt (.clk, .x(sx), .y(sy));
endmodule
