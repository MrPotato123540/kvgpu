// SPDX-License-Identifier: Apache-2.0
// q = a - b
module kv_mini_sub
  import kv_types_pkg::*, kv_mini_pkg::*;
(
  input  logic  clk,
  input  mini_t a,
  input  mini_t b,
  output mini_t q
);
  mini_t nb, big, lesser;
  logic swap;
  always_comb begin
    nb = b;
    nb.neg = !b.neg;
    swap = mini_less(a, b);
  end
  logic [14:0] y, sum;
  logic signed [11:0] d, e2;
  logic neg2;
  always_comb begin
    d = big.e - lesser.e;
    y = {1'b0, lesser.m, 2'b0} >> d[3:0];
    if (d > 12'sd13 || lesser.m == '0) y = '0;
  end
  always_ff @(posedge clk) begin
    big <= swap ? nb : a;
    lesser <= swap ? a : nb;
    sum <= big.neg == lesser.neg ? {1'b0, big.m, 2'b0} + y : {1'b0, big.m, 2'b0} - y;
    neg2 <= big.neg;
    e2 <= big.e - 12'sd2;
    q <= mini(neg2, e2, {17'b0, sum}, top_bit({17'b0, sum}));
  end
endmodule
