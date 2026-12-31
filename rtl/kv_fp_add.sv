// SPDX-License-Identifier: Apache-2.0
// q = a + b, ADD_LAT clocks.
module kv_fp_add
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

  // 1: the larger magnitude first. Zero becomes a zero significand.
  f32_t big1, small1;
  logic [7:0] shift1;
  logic swap;
  assign swap = x[30:0] < y[30:0];
  // 2: align.
  logic [26:0] big2, small2, aligned;
  logic [7:0] e2, e3, e4;
  logic s2, s3, s4, s5, sub2;
  logic lost;
  always_comb begin
    logic [26:0] m, mask;
    m = {small1[30:0] != 31'd0, small1[22:0], 3'b000};
    mask = ~(27'h7ffffff << shift1[4:0]);
    lost = (m & mask) != 27'd0;
    aligned = (m >> shift1[4:0]) | 27'(lost);
    if (shift1 > 8'd26) aligned = 27'(small1[30:0] != 31'd0);
  end
  // 3: add. 4: count leading zeros. 5: normalise. 6: round.
  logic [27:0] sum3, sum4;
  logic [4:0] zeros4;
  logic [27:0] norm5;  // leading one at bit 27
  logic signed [10:0] x5;
  logic none5;
  logic [24:0] r;
  always_comb r = {1'b0, norm5[27:4]} + 25'(norm5[3] && (norm5[2:0] != 3'd0 || norm5[4]));

  function automatic logic [4:0] leading(logic [27:0] v);
    for (int i = 27; i >= 0; i--) if (v[i]) return 5'(27 - i);
    return 5'd28;
  endfunction

  always_ff @(posedge clk) begin
    big1 <= swap ? y : x;
    small1 <= swap ? x : y;
    shift1 <= swap ? y[30:23] - x[30:23] : x[30:23] - y[30:23];

    big2 <= {big1[30:0] != 31'd0, big1[22:0], 3'b000};
    small2 <= aligned;
    e2 <= big1[30:23];
    s2 <= big1[31];
    sub2 <= big1[31] ^ small1[31];

    sum3 <= sub2 ? {1'b0, big2} - {1'b0, small2} : {1'b0, big2} + {1'b0, small2};
    {e3, s3} <= {e2, s2};

    sum4 <= sum3;
    zeros4 <= leading(sum3);
    {e4, s4} <= {e3, s3};

    norm5 <= sum4 << zeros4;
    none5 <= sum4 == 28'd0;
    x5 <= $signed({3'b0, e4}) + 11'sd1 - $signed({6'b0, zeros4});
    s5 <= s4;

    q <= none5 ? 32'd0 : fp_pack(s5, x5 + 11'(r[24]), r[22:0]);
  end
endmodule
