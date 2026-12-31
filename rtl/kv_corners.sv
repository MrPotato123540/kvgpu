// SPDX-License-Identifier: Apache-2.0
// One read port of a small per vertex memory (32 cached and 16 clipped
// vertices). The caller registers q. Two vertex units write at the same time,
// the first the even entries of the cache and the second the odd ones.
module kv_corners
  import kv_types_pkg::*;
#(
  parameter int W = 20,
  parameter int UNITS = 1
) (
  input  logic         clk,
  input  logic [UNITS-1:0]        a_we,
  input  logic [UNITS-1:0][4:0]   a_addr,
  input  logic [UNITS-1:0][W-1:0] a_data,
  input  logic         b_we,
  input  logic [  3:0] b_addr,
  input  logic [W-1:0] b_data,
  input  vertex_t      vertex,
  output logic [W-1:0] q
);
  localparam int LOW = UNITS - 1;  // entry bits that choose the unit
  logic [UNITS-1:0][W-1:0] cached_q;
  for (genvar u = 0; u < UNITS; u++) begin : g_unit
    (* ram_style = "distributed" *) logic [W-1:0] cached[32/UNITS];
    always_ff @(posedge clk) if (a_we[u]) cached[a_addr[u][4:LOW]] <= a_data[u];
    assign cached_q[u] = cached[vertex[4:LOW]];
  end
  (* ram_style = "distributed" *) logic [W-1:0] clipped[16];
  always_ff @(posedge clk) if (b_we) clipped[b_addr] <= b_data;
  assign q = vertex[5] ? clipped[vertex[3:0]] : cached_q[UNITS == 1 ? 1'b0 : vertex[0]];
endmodule
