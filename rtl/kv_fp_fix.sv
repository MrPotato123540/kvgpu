// SPDX-License-Identifier: Apache-2.0
// q = floor(a * 2^FRAC + 1/2), limited to a signed number of BITS bits,
// 4 clocks.
module kv_fp_fix
  import kv_fp_pkg::*;
#(
  parameter int FRAC = 8,
  parameter int BITS = 20
) (
  input  logic            clk,
  input  f32_t            a,
  output logic [BITS-1:0] q
);
  // The result is m / 2^right. From right = 24 - BITS downwards it is too
  // large. One more fraction bit is kept for the rounding.
  localparam int K = BITS - 24;
  localparam int W = K > 0 ? 25 + K : 25;
  f32_t x;
  logic signed [W-1:0] m1, m2, m3;
  logic signed [9:0] s;
  logic [5:0] s1;
  logic [2:0] s2;
  logic neg1, neg2, neg3, large1, large2, large3;
  logic signed [W-1:0] placed, rounded;
  logic signed [24:0] m;
  assign x = fp_read(a);
  assign m = x[30:23] == 8'd0 ? 25'sd0 : x[31] ? -{2'b01, x[22:0]} : {2'b01, x[22:0]};
  assign s = 10'(150 - FRAC + K - 1) - $signed({2'b0, x[30:23]});
  if (K >= 0) begin : g_up
    assign placed = W'(m) <<< K;
  end else begin : g_down
    assign placed = W'(m >>> (-K));
  end
  assign rounded = (m3 >>> 1) + $signed({{(W - 1) {1'b0}}, m3[0]});
  always_ff @(posedge clk) begin
    m1 <= placed;
    s1 <= s > 10'sd63 ? 6'd63 : s[5:0];
    large1 <= x != 32'd0 && s < 0;
    neg1 <= x[31];
    m2 <= m1 >>> {s1[5:3], 3'b0};
    s2 <= s1[2:0];
    m3 <= m2 >>> s2;
    {neg2, large2} <= {neg1, large1};
    {neg3, large3} <= {neg2, large2};
    if (large3 || rounded > $signed({{(W - BITS + 1) {1'b0}}, {(BITS - 1) {1'b1}}}) || rounded < $signed({{(W - BITS + 1) {1'b1}}, {(BITS - 1) {1'b0}}}))
      q <= {neg3, {(BITS - 1) {!neg3}}};
    else q <= rounded[BITS-1:0];
  end
endmodule
