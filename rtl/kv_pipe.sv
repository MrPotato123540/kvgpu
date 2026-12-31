// SPDX-License-Identifier: Apache-2.0
// One pixel pipeline, from the covered pixels to the tile memory:
//
//   early depth test -> interpolation -+-> [side] ------+-> fragment equations -> [shaded] -> blending
//                                                +-> texture unit -+
//
// Every stage is a pipeline that never stops; the queues in brackets take
// what is inside. Counters let a pixel in only when there is room for it.
module kv_pipe
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic               clk,
  input  logic               reset,
  input  logic [127:0][31:0] st,        // constant unless idle
  input  logic               lut_write,
  input  lut_e               lut_write_table,
  input  logic [9:0]         lut_write_addr,
  input  logic [31:0]        lut_write_data,
  input  logic               flush,     // forget textures
  output logic               flushing,
  input  values_bus_t        values,    // of a triangle, before its edges
  input  logic               in_valid,
  output logic               in_ready,
  input  pixel_t             in,
  input  logic [2:0][42:0]   in_e,
  output logic               free,      // all pixels of the oldest triangle are written
  // tile memory
  output logic               color_re,
  output logic [15:0]        color_raddr,
  input  logic [127:0]       color_rdata,
  output logic [15:0]        color_we,
  output logic [15:0]        color_waddr,
  output logic [127:0]       color_wdata,
  output logic               depth_re,
  output logic [15:0]        depth_raddr,
  input  logic [95:0]        depth_rdata,
  output logic [3:0]         depth_we,
  output logic [15:0]        depth_waddr,
  output logic [95:0]        depth_wdata,
  // texture reads
  output logic               req_valid,
  input  logic               req_ready,
  output logic [35:0]        req_addr,
  output logic [1:0]         req_len,
  input  logic               rsp_valid,
  input  logic [127:0]       rsp_data,
  // counters, one clock each
  output logic               count_fragment,
  output logic               count_shaded,
  output logic               count_written,
  output logic               count_texel,
  output logic               count_miss,
  output logic               count_stall_tex
);
  // Own copies of what comes from the other end of the chip. A curve table is
  // written many clocks before a pixel can ask for it.
  (* dont_touch = "true" *) logic rst, tex_rst;
  logic lut_we;
  lut_e lut_table;
  logic [9:0] lut_addr;
  logic [31:0] lut_data;
  always_ff @(posedge clk) begin
    {rst, tex_rst} <= {2{reset}};
    {lut_we, lut_table, lut_addr, lut_data} <= {lut_write, lut_write_table, lut_write_addr, lut_write_data};
  end

  raster_t raster;
  shade_t shade;
  tile_pos_t tile_pos;
  tex0_size_t tex0_size;
  assign raster = st[ST_RASTER];
  assign shade = st[ST_SHADE];
  assign tile_pos = st[ST_TILE_POS];
  assign tex0_size = st[ST_TEX0_SIZE];
  logic late, textured;  // a texel or the final alpha can drop the pixel
  assign late = shade.kill_tex0 || shade.kill_tex1 || shade.kill_alpha;
  assign textured = shade.tex0 || shade.tex1;

  pixel_t p0, p1, p2;
  logic [2:0][42:0] e0, e1;
  logic v0, r0, take0, v1, v2, dropped, test_ready;
  assign {v0, p0, e0} = {in_valid, in, in_e};
  assign in_ready = r0;

  // Room in the queue of the texture unit and in the side queue.
  logic [7:0] in_tex;
  logic [9:0] in_side;
  logic room, tex_taken, side_valid, side_ready;
  assign room = !in_tex[7] && in_side < 10'd500;
  assign take0 = v0 && room && test_ready;
  assign r0 = room && test_ready;
  assign count_stall_tex = v0 && !room;
  always_ff @(posedge clk)
    if (rst) begin
      in_tex <= '0;
      in_side <= '0;
    end else begin
      in_tex <= in_tex + 8'(textured && take0 && !p0.last) - 8'(textured && dropped) - 8'(tex_taken);
      in_side <= in_side + 10'(take0) - 10'(dropped) - 10'(side_valid && side_ready);
    end

  logic z_re, r_re;
  logic [15:0] z_raddr, z_waddr, r_raddr, r_waddr;
  logic [3:0] z_we, r_we;
  logic [95:0] z_wdata, r_wdata;
  kv_ztest early (
    .clk, .rst, .test(raster.depth_test && !late), .write(raster.depth_write), .compare(raster.compare),
    .dither(shade.dither), .coverage(st[ST_COVERAGE][23:0]), .tile_x(tile_pos.x), .tile_y(tile_pos.y),
    .in_valid(v0 && room), .in_ready(test_ready), .in(p0), .in_e(e0), .out_valid(v1), .out(p1), .out_e(e1), .dropped,
    .depth_re(z_re), .depth_raddr(z_raddr), .depth_rdata, .depth_we(z_we), .depth_waddr(z_waddr), .depth_wdata(z_wdata)
  );
  assign depth_re = late ? r_re : z_re;
  assign depth_raddr = late ? r_raddr : z_raddr;
  assign depth_we = late ? r_we : z_we;
  assign depth_waddr = late ? r_waddr : z_waddr;
  assign depth_wdata = late ? r_wdata : z_wdata;

  values_t x2;
  logic signed [11:0] lod2;
  kv_interp interp (
    .clk, .rst, .values,
    .tex0_w(tex0_size.w), .tex0_h(tex0_size.h), .in_valid(v1), .in(p1), .in_e(e1),
    .out_valid(v2), .out(p2), .out_v(x2), .out_lod(lod2)
  );

  pixel_t p3;
  values_t x3;
  kv_bfifo #(.W($bits(pixel_t) + $bits(values_t)), .LOG2(9)) side (
    .clk, .rst, .in_valid(v2), .in_data({p2, x2}), .out_valid(side_valid), .out_ready(side_ready), .out_data({p3, x3})
  );

  logic texel_valid, go;
  logic [3:0][12:0] t0, t1;
  kv_tex textures (
    .clk, .rst(tex_rst), .st, .flush, .flushing, .values,
    .in_valid(v2 && !p2.last && textured), .in_slot(p2.slot), .in_v(x2[4:0]), .in_lod(lod2), .taken(tex_taken),
    .out_valid(texel_valid), .out_ready(go && textured && !p3.last), .out_t0(t0), .out_t1(t1), .count_texel, .count_miss,
    .req_valid, .req_ready, .req_addr, .req_len, .rsp_valid, .rsp_data
  );

  // Shaded pixels wait here for the blending unit.
  logic [7:0] in_shade;
  logic shaded_valid, queue_valid, queue_ready, unused_ready;
  shaded_t shaded, queued;
  localparam logic [3:0][12:0] WHITE = {4{13'd4096}};
  assign go = side_valid && !in_shade[7] && (!textured || p3.last || texel_valid);
  assign side_ready = !in_shade[7] && (!textured || p3.last || texel_valid);
  always_ff @(posedge clk)
    if (rst) in_shade <= '0;
    else in_shade <= in_shade + 8'(go) - 8'(queue_valid && queue_ready);
  kv_frag fragment (
    .clk, .rst, .st, .lut_we, .lut_table, .lut_addr, .lut_data, .values,
    .in_valid(go), .in(p3), .in_v(x3), .in_t0(textured ? t0 : WHITE), .in_t1(textured ? t1 : WHITE),
    .out_valid(shaded_valid), .out(shaded)
  );
  kv_fifo #(.W($bits(shaded_t)), .LOG2(7)) shaded_queue (
    .clk, .rst, .in_valid(shaded_valid), .in_ready(unused_ready), .in_data(shaded),
    .out_valid(queue_valid), .out_ready(queue_ready), .out_data(queued)
  );

  kv_rop rop (
    .clk, .rst, .test(raster.depth_test && late), .write(raster.depth_write), .compare(raster.compare),
    .blend(blend_e'(raster.blend)), .color_mask(raster.color_mask), .in_valid(queue_valid), .in_ready(queue_ready), .in(queued),
    .free, .written(count_written),
    .color_re, .color_raddr, .color_rdata, .color_we, .color_waddr, .color_wdata,
    .depth_re(r_re), .depth_raddr(r_raddr), .depth_rdata, .depth_we(r_we), .depth_waddr(r_waddr), .depth_wdata(r_wdata)
  );
  assign count_fragment = take0 && !p0.last;
  assign count_shaded = v1 && !p1.last;
endmodule
