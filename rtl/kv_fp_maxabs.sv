// SPDX-License-Identifier: Apache-2.0
// q = the larger of |a| and |b|
module kv_fp_maxabs
  import kv_fp_pkg::*;
(
  input  logic clk,
  input  f32_t a,
  input  f32_t b,
  output f32_t q
);
  always_ff @(posedge clk) q <= {1'b0, a[30:0] < b[30:0] ? b[30:0] : a[30:0]};
endmodule
