// Tile memory: 640 x 360 pixels of RGBA8 color and 24-bit depth. A word holds
// four pixels side by side. Every plane has one read and one write port. Both
// take a register first, so a read sees the writes of earlier clocks.
// Two banks of 57600 x 72 bits per plane, 15 UltraRAMs each, 60 together.
module kv_fbmem
  import kv_types_pkg::*;
(
  input  logic         clk,
  input  logic         color_re,
  input  logic [ 15:0] color_raddr,
  output logic [127:0] color_rdata,  // FB_LAT clocks later
  input  logic [ 15:0] color_we,     // per byte
  input  logic [ 15:0] color_waddr,
  input  logic [127:0] color_wdata,
  input  logic         depth_re,
  input  logic [ 15:0] depth_raddr,
  output logic [ 95:0] depth_rdata,
  input  logic [  3:0] depth_we,     // per pixel
  input  logic [ 15:0] depth_waddr,
  input  logic [ 95:0] depth_wdata
);
  for (genvar b = 0; b < 2; b++) begin : g_bank
    kv_fbram #(.BYTES(8)) color (
      .clk, .re(color_re), .raddr(color_raddr), .rdata(color_rdata[64*b+:64]),
      .we(color_we[8*b+:8]), .waddr(color_waddr), .wdata(color_wdata[64*b+:64])
    );
    kv_fbram #(.BYTES(6)) depth (
      .clk, .re(depth_re), .raddr(depth_raddr), .rdata(depth_rdata[48*b+:48]),
      .we({{3{depth_we[2*b+1]}}, {3{depth_we[2*b]}}}), .waddr(depth_waddr), .wdata(depth_wdata[48*b+:48])
    );
  end
endmodule
