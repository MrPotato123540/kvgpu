// SPDX-License-Identifier: Apache-2.0
// q = |1 / a|, 12 clocks. 1 / 0 is the largest number.
module kv_fp_rcp
  import kv_fp_pkg::*;
(
  input  logic clk,
  input  f32_t a,
  output f32_t q
);
  f32_t x;
  logic [25:0] y;
  logic [7:0] e;
  logic signed [10:0] e_out;
  always_ff @(posedge clk) begin
    x <= fp_read(a);
    q <= e == '0 ? FP_MAX : fp_pack(1'b0, e_out, y[25] ? 23'd0 : y[23:1]);
  end
  kv_recip recip (.clk, .x({1'b1, x[22:0], 1'b0}), .y);
  kv_delay #(.W(8), .N(RECIP_LAT)) d_e (.clk, .d(x[30:23]), .q(e));
  assign e_out = 11'sd253 - $signed({3'b0, e}) + $signed({10'b0, y[25]});
endmodule
