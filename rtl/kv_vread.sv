// SPDX-License-Identifier: Apache-2.0
// One read port of the memory for transformed vertices, 16 words each, with
// its own copy of the contents. The vertex program writes vertices 0..31, the
// clipper 32..47. q comes 2 clocks after the address. Two vertex units have
// half of the cached vertices each, like in kv_corners.
module kv_vread
  import kv_types_pkg::*;
#(
  parameter int UNITS = 1
) (
  input  logic        clk,
  input  logic [UNITS-1:0]       a_we,
  input  logic [UNITS-1:0][ 8:0] a_addr,
  input  logic [UNITS-1:0][31:0] a_data,
  input  logic        b_we,
  input  logic [ 7:0] b_addr,
  input  logic [31:0] b_data,
  input  vertex_t     vertex,
  input  logic [ 3:0] index,
  output logic [31:0] q
);
  localparam int LOW = UNITS - 1;  // vertex bits that choose the unit
  logic [UNITS-1:0][31:0] c2;
  for (genvar u = 0; u < UNITS; u++) begin : g_unit
    (* ram_style = "block" *) logic [31:0] cached[512/UNITS];
    logic [31:0] c1;
    always_ff @(posedge clk) begin
      if (a_we[u]) cached[{a_addr[u][8:4+LOW], a_addr[u][3:0]}] <= a_data[u];
      c1 <= cached[{vertex[4:LOW], index}];
      c2[u] <= c1;
    end
  end
  logic [31:0] clipped, d2;
  logic side1, side2, unit1, unit2;
  kv_ram32 #(.LOG2(8)) ram (.clk, .we(b_we), .waddr(b_addr), .d(b_data), .raddr({vertex[3:0], index}), .q(clipped));
  always_ff @(posedge clk) begin
    d2 <= clipped;
    side1 <= vertex[5];
    side2 <= side1;
    unit1 <= UNITS != 1 && vertex[0];
    unit2 <= unit1;
  end
  assign q = side2 ? d2 : c2[UNITS == 1 ? 1'b0 : unit2];
endmodule
