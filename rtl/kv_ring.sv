// SPDX-License-Identifier: Apache-2.0
// The last 64 results of an arithmetic unit. q: d from `age` clocks ago, one
// clock after `age`. Part of the generated programs, see tools/gen_geom.py.
module kv_ring (
  input  logic        clk,
  input  logic [ 5:0] now,
  input  logic [31:0] d,
  input  logic [ 5:0] age,
  output logic [31:0] q
);
  (* ram_style = "distributed" *) logic [31:0] mem[64];
  logic [5:0] at;
  assign at = now - age;
  always_ff @(posedge clk) begin
    mem[now] <= d;
    q <= mem[at];
  end
endmodule
