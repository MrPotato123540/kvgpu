// SPDX-License-Identifier: Apache-2.0
// Table of curves: entries (value u0.16, step s0.15), linear between them.
// LUT_LAT clocks. docs/SPEC.md, section 8.
module kv_lut #(
  parameter int LOG2 = 10
) (
  input  logic               clk,
  input  logic               we,
  input  logic [LOG2-1:0]    waddr,
  input  logic [31:0]        wdata,
  input  logic [1:0]         bank,  // with 1024 entries
  input  logic [15:0]        x,
  output logic signed [17:0] y
);
  (* ram_style = "block" *) logic [31:0] mem[2**LOG2];
  logic [31:0] r1, r2;
  logic [7:0] f2;
  logic [15:0] value5;
  logic signed [25:0] p5;
  logic [9:0] at;
  assign at = {bank, x[15:8]};
  always_ff @(posedge clk) begin
    if (we) mem[waddr] <= wdata;
    r1 <= mem[at[LOG2-1:0]];
    r2 <= r1;
    y <= $signed({2'b0, value5}) + p5[25:8];
  end
  kv_delay #(.W(8), .N(2)) df (.clk, .d(x[7:0]), .q(f2));
  kv_delay #(.W(16), .N(3)) dv (.clk, .d(r2[15:0]), .q(value5));
  kv_mul #(.AW(16), .BW(10), .LAT(3)) m (.clk, .a(r2[31:16]), .b({2'b0, f2}), .p(p5));
endmodule
