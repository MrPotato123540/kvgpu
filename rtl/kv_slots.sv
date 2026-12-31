// SPDX-License-Identifier: Apache-2.0
// Per triangle values: written when a triangle enters the pixel pipeline, read
// by one stage. The caller registers `q`.
module kv_slots
  import kv_types_pkg::*;
#(
  parameter int W = 8
) (
  input  logic         clk,
  input  logic         we,
  input  slot_t        waddr,
  input  logic [W-1:0] d,
  input  slot_t        raddr,
  output logic [W-1:0] q
);
  (* ram_style = "distributed" *) logic [W-1:0] mem[2**SLOT_LOG2];
  always_ff @(posedge clk) if (we) mem[waddr] <= d;
  assign q = mem[raddr];
endmodule
