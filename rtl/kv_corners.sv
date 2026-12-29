// One read port of a small per vertex memory (32 cached and 16 clipped
// vertices). The caller registers q.
module kv_corners
  import kv_types_pkg::*;
#(
  parameter int W = 20
) (
  input  logic         clk,
  input  logic         a_we,
  input  logic [  4:0] a_addr,
  input  logic [W-1:0] a_data,
  input  logic         b_we,
  input  logic [  3:0] b_addr,
  input  logic [W-1:0] b_data,
  input  vertex_t      vertex,
  output logic [W-1:0] q
);
  (* ram_style = "distributed" *) logic [W-1:0] cached[32];
  (* ram_style = "distributed" *) logic [W-1:0] clipped[16];
  always_ff @(posedge clk) begin
    if (a_we) cached[a_addr] <= a_data;
    if (b_we) clipped[b_addr] <= b_data;
  end
  assign q = vertex[5] ? clipped[vertex[3:0]] : cached[vertex[4:0]];
endmodule
