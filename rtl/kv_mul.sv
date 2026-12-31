// SPDX-License-Identifier: Apache-2.0
// Signed product, LAT clocks. One register before the multiplier and the rest
// behind it, where synthesis moves them into the DSP slices.
module kv_mul #(
  parameter int AW = 18,
  parameter int BW = 18,
  parameter int LAT = 3
) (
  input  logic                    clk,
  input  logic signed [   AW-1:0] a,
  input  logic signed [   BW-1:0] b,
  output logic signed [AW+BW-1:0] p
);
  logic signed [AW-1:0] ra;
  logic signed [BW-1:0] rb;
  logic signed [AW+BW-1:0] line[LAT-1];
  always_ff @(posedge clk) begin
    ra <= a;
    rb <= b;
    line[0] <= ra * rb;
    for (int i = 1; i < LAT - 1; i++) line[i] <= line[i-1];
  end
  assign p = line[LAT-2];
endmodule
