// SPDX-License-Identifier: Apache-2.0
// Integer part of triangle setup, one triangle per clock: signed area,
// culling, box inside the scissor, corner order. docs/SPEC.md, section 5.
// Dropped triangles stay in the queue with `keep` = 0, so that their corners
// are given back in order.
module kv_cull
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic                   clk,
  input  logic                   rst,
  input  logic       [127:0][31:0] st,
  input  logic                   in_valid,
  output logic                   in_ready,
  input  logic                   in_drop,
  input  logic                   in_borrowed,
  input  vertex_t    [2:0]       in_corner,
  input  logic       [2:0][19:0] in_x,       // of the corners
  input  logic       [2:0][19:0] in_y,
  output logic                   out_valid,
  input  logic                   out_ready,
  output screen_triangle_t       out
);
  tile_pos_t pos;
  tile_size_t size;
  scissor_min_t lo;
  scissor_max_t hi;
  raster_t raster;
  assign pos = st[ST_TILE_POS];
  assign size = st[ST_TILE_SIZE];
  assign lo = st[ST_SCISSOR_MIN];
  assign hi = st[ST_SCISSOR_MAX];
  assign raster = st[ST_RASTER];
  typedef logic signed [13:0] pix_t;
  function automatic pix_t least(pix_t a, pix_t b);
    return a < b ? a : b;
  endfunction
  function automatic pix_t most(pix_t a, pix_t b);
    return a > b ? a : b;
  endfunction
  typedef logic signed [19:0] pos_t;
  function automatic pos_t low3(logic [2:0][19:0] v);
    pos_t m;
    m = $signed(v[0]) < $signed(v[1]) ? v[0] : v[1];
    return m < $signed(v[2]) ? m : v[2];
  endfunction
  function automatic pos_t high3(logic [2:0][19:0] v);
    pos_t m;
    m = $signed(v[0]) > $signed(v[1]) ? v[0] : v[1];
    return m > $signed(v[2]) ? m : v[2];
  endfunction
  pix_t clip_x0, clip_x1, clip_y0, clip_y1, tile_x, tile_y;
  always_ff @(posedge clk) begin
    tile_x <= pix_t'(pos.x);
    tile_y <= pix_t'(pos.y);
    clip_x0 <= most(pix_t'(pos.x), pix_t'(lo.x));
    clip_y0 <= most(pix_t'(pos.y), pix_t'(lo.y));
    clip_x1 <= least(pix_t'(pos.x) + pix_t'(size.w), pix_t'(hi.x));
    clip_y1 <= least(pix_t'(pos.y) + pix_t'(size.h), pix_t'(hi.y));
  end

  typedef struct packed {
    logic drop;
    logic borrowed;
    vertex_t [2:0] corner;
    logic [2:0][19:0] x;
    logic [2:0][19:0] y;
  } entry_t;
  entry_t e1, e7;
  logic signed [20:0] x10, y10, x20, y20;
  logic signed [41:0] p1, p2;
  logic signed [42:0] area7;
  pos_t x_lo2, x_hi2, y_lo2, y_hi2;
  pix_t x0_3, x1_3, y0_3, y1_3, x0_4, x1_4, y0_4, y1_4;
  pix_t [3:0] box5, box7;
  logic empty5, empty7;
  kv_mul #(.AW(21), .BW(21), .LAT(4)) m1 (.clk, .a(x10), .b(y20), .p(p1));
  kv_mul #(.AW(21), .BW(21), .LAT(4)) m2 (.clk, .a(x20), .b(y10), .p(p2));
  always_ff @(posedge clk) begin
    e1 <= {in_drop, in_borrowed, in_corner, in_x, in_y};
    x10 <= 21'($signed(e1.x[1])) - 21'($signed(e1.x[0]));
    y10 <= 21'($signed(e1.y[1])) - 21'($signed(e1.y[0]));
    x20 <= 21'($signed(e1.x[2])) - 21'($signed(e1.x[0]));
    y20 <= 21'($signed(e1.y[2])) - 21'($signed(e1.y[0]));
    x_lo2 <= low3(e1.x);
    x_hi2 <= high3(e1.x);
    y_lo2 <= low3(e1.y);
    y_hi2 <= high3(e1.y);
    // Pixels whose center lies inside the box of the corners.
    x0_3 <= pix_t'((21'(x_lo2) + 21'sd127) >>> 8);
    y0_3 <= pix_t'((21'(y_lo2) + 21'sd127) >>> 8);
    x1_3 <= pix_t'((21'(x_hi2) + 21'sd128) >>> 8);
    y1_3 <= pix_t'((21'(y_hi2) + 21'sd128) >>> 8);
    x0_4 <= most(x0_3, clip_x0);
    y0_4 <= most(y0_3, clip_y0);
    x1_4 <= least(x1_3, clip_x1);
    y1_4 <= least(y1_3, clip_y1);
    empty5 <= x0_4 >= x1_4 || y0_4 >= y1_4;
    box5 <= {x0_4 - tile_x, x1_4 - tile_x, y0_4 - tile_y, y1_4 - tile_y};
    area7 <= 43'(p1) - 43'(p2);
  end
  kv_delay #(.W($bits(entry_t)), .N(6)) d_e (.clk, .d(e1), .q(e7));
  kv_delay #(.W(57), .N(2)) d_box (.clk, .d({empty5, box5}), .q({empty7, box7}));

  screen_triangle_t made8;
  logic valid7, valid8, unused_ready, negative;
  logic [4:0] used;
  assign negative = area7[42];
  kv_valid #(.N(7)) d_v (.clk, .rst, .d(in_valid && in_ready), .q(valid7));
  always_ff @(posedge clk) begin
    made8.keep <= !e7.drop && !empty7 && area7 != 0 && !(negative ? raster.cull == CULL_CCW : raster.cull == CULL_CW);
    made8.borrowed <= e7.borrowed;
    made8.corner <= negative ? {e7.corner[1], e7.corner[2], e7.corner[0]} : e7.corner;
    made8.x <= negative ? {e7.x[1], e7.x[2], e7.x[0]} : e7.x;
    made8.y <= negative ? {e7.y[1], e7.y[2], e7.y[0]} : e7.y;
    made8.area <= negative ? 42'(-area7) : area7[41:0];
    made8.x0 <= box7[3][9:0];
    made8.x1 <= box7[2][9:0];
    made8.y0 <= box7[1][8:0];
    made8.y1 <= box7[0][8:0];
    valid8 <= valid7 && !rst;
  end
  assign in_ready = used < 5'd16;
  always_ff @(posedge clk)
    if (rst) used <= '0;
    else used <= used + 5'(in_valid && in_ready) - 5'(out_valid && out_ready);
  kv_fifo #(.W($bits(screen_triangle_t)), .LOG2(4)) queue (
    .clk, .rst, .in_valid(valid8), .in_ready(unused_ready), .in_data(made8), .out_valid, .out_ready, .out_data(out)
  );
endmodule
