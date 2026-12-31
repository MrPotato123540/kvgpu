// SPDX-License-Identifier: Apache-2.0
module kv_mini_mul
  import kv_types_pkg::*, kv_mini_pkg::*;
(
  input  logic  clk,
  input  mini_t a,
  input  mini_t b,
  output mini_t q
);
  logic [23:0] p;
  logic neg;
  logic signed [11:0] e;
  always_ff @(posedge clk) begin
    p <= a.m * b.m;
    neg <= a.neg ^ b.neg;
    e <= a.e + b.e;
    q <= mini(neg, e, {8'b0, p}, p[23] ? 5'd23 : 5'd22);
  end
endmodule
