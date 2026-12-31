// SPDX-License-Identifier: Apache-2.0
// q = 1 / sqrt(a) for a >= 0, 6 clocks, 17 significant bits. 0 for a = 0.
module kv_fp_rsqrt
  import kv_fp_pkg::*;
(
  input  logic clk,
  input  f32_t a,
  output f32_t q
);
  f32_t x;
  logic [17:0] y;
  logic [7:0] e;
  logic signed [8:0] k;  // floor((e - 127) / 2)
  assign k = ($signed({1'b0, e}) - 9'sd127) >>> 1;
  always_ff @(posedge clk) begin
    x <= fp_read(a);
    q <= e == '0 ? 32'd0 : y[17] ? {1'b0, 8'(9'sd127 - k), 23'd0} : {1'b0, 8'(9'sd126 - k), y[15:0], 7'd0};
  end
  // Even biased exponent: the number is 2 to 4 times a power of four.
  kv_rsqrt root (.clk, .x(x[23] ? {2'b01, x[22:7]} : {1'b1, x[22:6]}), .y);
  kv_delay #(.W(8), .N(RSQRT_LAT)) d_e (.clk, .d(x[30:23]), .q(e));
endmodule
