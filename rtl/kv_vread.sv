// One read port of the memory for transformed vertices, 16 words each, with
// its own copy of the contents. The vertex program writes vertices 0..31, the
// clipper 32..47. q comes 2 clocks after the address.
module kv_vread
  import kv_types_pkg::*;
(
  input  logic        clk,
  input  logic        a_we,
  input  logic [ 8:0] a_addr,
  input  logic [31:0] a_data,
  input  logic        b_we,
  input  logic [ 7:0] b_addr,
  input  logic [31:0] b_data,
  input  vertex_t     vertex,
  input  logic [ 3:0] index,
  output logic [31:0] q
);
  (* ram_style = "block" *) logic [31:0] cached[512];
  logic [31:0] c1, c2, clipped, d2;
  logic side1, side2;
  kv_ram32 #(.LOG2(8)) ram (.clk, .we(b_we), .waddr(b_addr), .d(b_data), .raddr({vertex[3:0], index}), .q(clipped));
  always_ff @(posedge clk) begin
    if (a_we) cached[a_addr] <= a_data;
    c1 <= cached[{vertex[4:0], index}];
    c2 <= c1;
    d2 <= clipped;
    side1 <= vertex[5];
    side2 <= side1;
  end
  assign q = side2 ? d2 : c2;
endmodule
