// SPDX-License-Identifier: Apache-2.0
// Bilinear mix of four texels, TEXFILTER_LAT clocks. docs/SPEC.md, section 7.
module kv_texfilter (
  input  logic              clk,
  input  logic [3:0][31:0]  t,   // [y1 x1, y1 x0, y0 x1, y0 x0]
  input  logic [7:0]        wu,
  input  logic [7:0]        wv,
  output logic [3:0][12:0]  q    // u1.12
);
  logic [7:0] wv1, wv2, wv3;
  always_ff @(posedge clk) {wv1, wv2, wv3} <= {wv, wv1, wv2};
  for (genvar c = 0; c < 4; c++) begin : g_channel
    logic signed [16:0] step1[2];
    logic [7:0] left1[2];
    logic signed [16:0] row2[2], row3, diff3;
    logic signed [24:0] p4;
    logic signed [16:0] row4;
    logic [15:0] mixed5;
    logic signed [8:0] step[2];
    always_comb for (int r = 0; r < 2; r++) step[r] = $signed({1'b0, t[2*r+1][8*c+:8]}) - $signed({1'b0, t[2*r][8*c+:8]});
    always_ff @(posedge clk) begin
      for (int r = 0; r < 2; r++) begin
        step1[r] <= 17'(step[r]) * $signed({9'b0, wu});
        left1[r] <= t[2*r][8*c+:8];
        row2[r] <= $signed({1'b0, left1[r], 8'b0}) + step1[r];
      end
      row3 <= row2[0];
      diff3 <= row2[1] - row2[0];
      p4 <= 25'(diff3) * $signed({17'b0, wv3});
      row4 <= row3;
      mixed5 <= 16'(({row4[15:0], 8'b0} + p4[23:0] + 24'd128) >> 8);
      q[c] <= 13'(({1'b0, mixed5, 8'b0} + {9'b0, mixed5} + 25'd2048) >> 12);
    end
  end
endmodule
