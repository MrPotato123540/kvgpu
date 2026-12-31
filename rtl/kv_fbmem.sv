// SPDX-License-Identifier: Apache-2.0
// Tile memory: 640 x 360 pixels of RGBA8 color and 24-bit depth. A word holds
// four pixels side by side. Every plane has one read and one write port. Both
// take a register first, so a read sees the writes of earlier clocks.
// Two banks of 57600 x 72 bits per plane, 15 UltraRAMs each, 60 together. With
// PORTS = 2 each bank has its own addresses and answers in both halves of the
// word of its port; the port must only write its own half.
module kv_fbmem
  import kv_types_pkg::*;
#(
  parameter int PORTS = 1
) (
  input  logic                    clk,
  input  logic [PORTS-1:0]        color_re,
  input  logic [PORTS-1:0][15:0]  color_raddr,
  output logic [PORTS-1:0][127:0] color_rdata,  // FB_LAT clocks later
  input  logic [PORTS-1:0][15:0]  color_we,     // per byte
  input  logic [PORTS-1:0][15:0]  color_waddr,
  input  logic [PORTS-1:0][127:0] color_wdata,
  input  logic [PORTS-1:0]        depth_re,
  input  logic [PORTS-1:0][15:0]  depth_raddr,
  output logic [PORTS-1:0][95:0]  depth_rdata,
  input  logic [PORTS-1:0][3:0]   depth_we,     // per pixel
  input  logic [PORTS-1:0][15:0]  depth_waddr,
  input  logic [PORTS-1:0][95:0]  depth_wdata
);
  for (genvar b = 0; b < 2; b++) begin : g_bank
    localparam int P = PORTS == 1 ? 0 : b;
    logic [63:0] color_q;
    logic [47:0] depth_q;
    kv_fbram #(.BYTES(8)) color (
      .clk, .re(color_re[P]), .raddr(color_raddr[P]), .rdata(color_q),
      .we(color_we[P][8*b+:8]), .waddr(color_waddr[P]), .wdata(color_wdata[P][64*b+:64])
    );
    kv_fbram #(.BYTES(6)) depth (
      .clk, .re(depth_re[P]), .raddr(depth_raddr[P]), .rdata(depth_q),
      .we({{3{depth_we[P][2*b+1]}}, {3{depth_we[P][2*b]}}}), .waddr(depth_waddr[P]), .wdata(depth_wdata[P][48*b+:48])
    );
    if (PORTS == 1) begin : g_half
      assign color_rdata[0][64*b+:64] = color_q;
      assign depth_rdata[0][48*b+:48] = depth_q;
    end else begin : g_both
      assign color_rdata[b] = {2{color_q}};
      assign depth_rdata[b] = {2{depth_q}};
    end
  end
endmodule
