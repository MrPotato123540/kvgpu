// SPDX-License-Identifier: Apache-2.0
// q = floor(v * 2^(FRAC + e - 23)): an attribute on its scale 2^(e - 23) as a
// number with FRAC fraction bits. 3 clocks. Results from 2^OUTW on only keep
// their size right as far as "too large" goes, the caller limits them.
module kv_scale #(
  parameter int FRAC = 16,
  parameter int OUTW = 18
) (
  input  logic                      clk,
  input  logic signed [       26:0] v,
  input  logic signed [        8:0] e,
  output logic signed [OUTW+27-1:0] q
);
  localparam int W = OUTW + 27;
  logic signed [10:0] n;
  logic [5:0] s1;
  logic [2:0] s2;
  logic signed [W-1:0] v1, v2;
  assign n = 11'(OUTW + 23 - FRAC) - 11'(e);
  always_ff @(posedge clk) begin
    s1 <= n < 0 ? 6'd0 : n > 11'sd63 ? 6'd63 : n[5:0];
    v1 <= {v, OUTW'(0)};
    v2 <= v1 >>> {s1[5:3], 3'b0};
    s2 <= s1[2:0];
    q  <= v2 >>> s2;
  end
endmodule
