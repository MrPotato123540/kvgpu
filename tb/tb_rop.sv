// Rasteriser, both depth tests, blending and the tile memory. The color of a
// pixel comes from a simple function of its place and triangle.
module tb_rop
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic           clk,
  input  logic           rst,
  input  raster_t        raster,
  input  logic           late,
  input  logic           dither,
  input  logic   [ 23:0] coverage,
  input  logic   [ 11:0] tile_x,
  input  logic   [ 11:0] tile_y,
  input  logic           tri_valid,
  output logic           tri_ready,
  input  edges_t         edges,
  input  slot_t          tri_slot,
  input  logic   [  7:0] tri_seed,
  input  logic           stall,
  output logic           free,
  // tile memory from outside, while nothing is drawn
  input  logic           outside,
  input  logic   [ 15:0] addr,
  input  logic           we,
  input  logic   [127:0] color_in,
  input  logic   [ 95:0] depth_in,
  output logic   [127:0] color_out,
  output logic   [ 95:0] depth_out
);
  logic pv, pr, zv, sv, sr;
  pixel_t p, z;
  shaded_t s, sh;
  logic [2:0][42:0] pe, ze;
  logic walking, busy, written;
  logic c_re, zd_re, rd_re;
  logic [15:0] c_ra, c_wa, zd_ra, zd_wa, rd_ra, rd_wa;
  logic [15:0] c_we;
  logic [3:0] zd_we, rd_we;
  logic [127:0] c_rd, c_wd;
  logic [95:0] d_rd, zd_wd, rd_wd;
  logic [7:0] seed[16];
  logic [4:0] room;

  always_ff @(posedge clk) if (tri_valid && tri_ready) seed[tri_slot] <= tri_seed;
  kv_raster r (.clk, .rst, .tri_valid, .tri_ready, .edges, .tri_slot, .out_valid(pv), .out_ready(pr && room < 5'd10), .out(p),
    .out_e(pe), .walking);
  kv_ztest zt (.clk, .rst, .test(raster.depth_test && !late), .write(raster.depth_write), .compare(raster.compare), .dither, .coverage,
    .tile_x, .tile_y, .in_valid(pv && room < 5'd10), .in_ready(pr), .in(p), .in_e(pe), .out_valid(zv), .out(z), .out_e(ze), .busy,
    .depth_re(zd_re), .depth_raddr(zd_ra), .depth_rdata(d_rd), .depth_we(zd_we), .depth_waddr(zd_wa), .depth_wdata(zd_wd));
  logic [31:0] h;
  assign h = {15'b0, z.x, z.y[6:0]} * 32'd2654435761 + {24'b0, seed[z.slot]} * 32'd40503;
  assign sh = {z, late && h[4:0] < 5'd8, h ^ (h >> 13)};
  logic unused_ready;
  kv_fifo #(.W($bits(shaded_t)), .LOG2(4)) f (.clk, .rst, .in_valid(zv), .in_ready(unused_ready), .in_data(sh), .out_valid(sv),
    .out_ready(sr && !stall), .out_data(s));
  always_ff @(posedge clk)
    if (rst) room <= '0;
    else room <= room + 5'(pv && pr && room < 5'd10) - 5'(sv && sr && !stall) - 5'(gone);
  // Pixels dropped by the depth test give their place back.
  logic gone, in_flight;
  kv_valid #(.N(FB_LAT + 1)) g (.clk, .rst, .d(pv && pr && room < 5'd10), .q(in_flight));
  assign gone = in_flight && !zv;

  kv_rop o (.clk, .rst, .test(raster.depth_test && late), .write(raster.depth_write), .compare(raster.compare),
    .blend(blend_e'(raster.blend)), .color_mask(raster.color_mask), .in_valid(sv && !stall), .in_ready(sr), .in(s), .free, .written,
    .color_re(c_re), .color_raddr(c_ra), .color_rdata(c_rd), .color_we(c_we), .color_waddr(c_wa), .color_wdata(c_wd),
    .depth_re(rd_re), .depth_raddr(rd_ra), .depth_rdata(d_rd), .depth_we(rd_we), .depth_waddr(rd_wa), .depth_wdata(rd_wd));
  kv_fbmem m (.clk, .color_re(c_re || outside), .color_raddr(outside ? addr : c_ra), .color_rdata(c_rd),
    .color_we(outside ? {16{we}} : c_we), .color_waddr(outside ? addr : c_wa), .color_wdata(outside ? color_in : c_wd),
    .depth_re(zd_re || rd_re || outside), .depth_raddr(outside ? addr : late ? rd_ra : zd_ra), .depth_rdata(d_rd),
    .depth_we(outside ? {4{we}} : late ? rd_we : zd_we), .depth_waddr(outside ? addr : late ? rd_wa : zd_wa),
    .depth_wdata(outside ? depth_in : late ? rd_wd : zd_wd));
  assign color_out = c_rd;
  assign depth_out = d_rd;
  logic unused;
  assign unused = &{walking, busy, written, ze, raster};
endmodule
