// SPDX-License-Identifier: Apache-2.0
// y = about 2^49 / x for x in [2^24, 2^25), RECIP_LAT clocks. docs/SPEC.md, section 3.
module kv_recip (
  input  logic        clk,
  input  logic [24:0] x,  // bit 24 is one
  output logic [25:0] y
);
  (* rom_style = "block" *) logic [16:0] rom[1024];
  initial
    for (int i = 0; i < 1024; i++) begin
      automatic int d = 2049 + 2 * i;
      rom[i] = 17'(((1 << 29) + d) / (2 * d));
    end

  logic [16:0] t1, t2, t5, t9;
  logic [24:0] x2;
  logic signed [43:0] p5;
  logic signed [17:0] e6;
  logic signed [35:0] q9;
  always_ff @(posedge clk) begin
    t1 <= rom[x[23:14]];
    t2 <= t1;
    e6 <= 18'((44'sd1 <<< 41) - p5 >>> 14);
    y <= {1'b0, t9, 8'b0} + 26'(q9 >>> 19);
  end
  kv_delay #(.W(25), .N(2)) dx (.clk, .d(x), .q(x2));
  kv_delay #(.W(17), .N(4)) dt (.clk, .d(t2), .q(t5));
  kv_delay #(.W(17), .N(3)) du (.clk, .d(t5), .q(t9));
  kv_mul #(.AW(26), .BW(18)) first (.clk, .a({1'b0, x2}), .b({1'b0, t2}), .p(p5));
  kv_mul #(.AW(18), .BW(18)) second (.clk, .a({1'b0, t5}), .b(e6), .p(q9));
endmodule
