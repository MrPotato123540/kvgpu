// SPDX-License-Identifier: Apache-2.0
// q = a * b, MUL_LAT clocks. The significand product maps to two DSP slices.
module kv_fp_mul
  import kv_fp_pkg::*;
(
  input  logic clk,
  input  f32_t a,
  input  f32_t b,
  output f32_t q
);
  f32_t x, y;
  assign x = fp_read(a);
  assign y = fp_read(b);

  logic [23:0] ma, mb;
  logic [47:0] p1, p2;
  logic signed [10:0] e0, e1, e2, e3;
  logic s0, s1, s2, s3, z0, z1, z2, z3;
  logic [25:0] m3;  // significand, guard, round, sticky below the leading one

  logic [24:0] r;
  always_comb r = {2'b01, m3[25:3]} + 25'(m3[2] && (m3[1:0] != 2'd0 || m3[3]));

  always_ff @(posedge clk) begin
    ma <= {1'b1, x[22:0]};
    mb <= {1'b1, y[22:0]};
    e0 <= $signed({3'b0, x[30:23]}) + $signed({3'b0, y[30:23]}) - 11'sd127;
    s0 <= x[31] ^ y[31];
    z0 <= x == 32'd0 || y == 32'd0;

    p1 <= ma * mb;
    {e1, s1, z1} <= {e0, s0, z0};
    p2 <= p1;
    {e2, s2, z2} <= {e1, s1, z1};

    // Leading one at bit 47 or 46.
    m3 <= p2[47] ? {p2[46:22], p2[21:0] != 22'd0} : {p2[45:21], p2[20:0] != 21'd0};
    e3 <= e2 + 11'(p2[47]);
    {s3, z3} <= {s2, z2};

    q <= z3 ? 32'd0 : fp_pack(s3, e3 + 11'(r[24]), r[22:0]);
  end
endmodule
