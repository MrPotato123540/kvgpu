// SPDX-License-Identifier: Apache-2.0
// Triangle setup: edge functions, depth plane, attribute scaling and slopes
// for the mip level. A triangle every 16 clocks. docs/SPEC.md, sections 5
// and 6. Clocks count from the start of a triangle in kv_prog_setup.
module kv_setup
  import kv_types_pkg::*, kvgpu_pkg::*, kv_fp_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,
  input  logic               const_we,    // state words; the depth offset is 0 without OFFSET
  input  logic [6:0]         const_addr,
  input  logic [31:0]        const_data,
  input  logic               in_valid,
  output logic               in_ready,
  input  screen_triangle_t   in,
  output logic               give_back,   // the corners are not needed any more
  output logic               give_borrowed,
  output vertex_t [2:0]      give_corner,
  output vertex_t [2:0]      read_vertex, // attributes, 2 clocks later
  output logic [3:0]         read_index,
  input  logic [2:0][31:0]   read_data,
  output values_bus_t        values,
  output logic               out_valid,
  input  logic               out_ready,
  output edges_t             out,
  output slot_t              out_slot,
  input  logic               free,        // the pixel pipeline emptied the oldest slot
  output logic               idle,
  output logic               count_setup
);
  tile_pos_t pos;
  tex0_size_t tex0_size;
  shade_t shade;
  assign pos = st[ST_TILE_POS];
  assign tex0_size = st[ST_TEX0_SIZE];
  assign shade = st[ST_SHADE];

  //--------------------------------------------------------------------
  // Start: slot, corner registers
  //--------------------------------------------------------------------
  logic ready, start, reading;
  logic [3:0] count;
  logic [SLOT_LOG2:0] used;
  slot_t next, slot;
  screen_triangle_t t;
  assign start = in_valid && in.keep && !used[SLOT_LOG2];
  // A dropped triangle gives its corners back when no other does.
  assign in_ready = in.keep ? ready && !used[SLOT_LOG2] : !(reading && count == 4'd15);
  assign give_back = (reading && count == 4'd15) || (in_valid && !in.keep);
  assign give_borrowed = reading && count == 4'd15 ? t.borrowed : in.borrowed;
  assign give_corner = reading && count == 4'd15 ? t.corner : in.corner;
  assign idle = used == '0;
  assign count_setup = start && ready;
  always_ff @(posedge clk) begin
    if (start && ready) begin
      t <= in;
      slot <= next;
      count <= '0;
    end else count <= count + 4'd1;
    if (rst) begin
      reading <= 1'b0;
      used <= '0;
      next <= '0;
    end else begin
      if (start && ready) reading <= 1'b1;
      else if (count == 4'd15) reading <= 1'b0;
      next <= next + SLOT_LOG2'(start && ready);
      used <= used + (SLOT_LOG2 + 1)'(start && ready) - (SLOT_LOG2 + 1)'(free);
    end
  end

  typedef logic signed [20:0] diff_t;
  function automatic diff_t minus(logic [19:0] a, logic [19:0] b);
    return diff_t'($signed(a)) - diff_t'($signed(b));
  endfunction
  diff_t x10, y10, x20, y20, x21, y21;
  always_comb begin
    x10 = minus(t.x[1], t.x[0]);
    y10 = minus(t.y[1], t.y[0]);
    x20 = minus(t.x[2], t.x[0]);
    y20 = minus(t.y[2], t.y[0]);
    x21 = minus(t.x[2], t.x[1]);
    y21 = minus(t.y[2], t.y[1]);
  end
  logic [10:0][43:0] ints;
  always_comb begin
    ints[0] = {2'b0, t.area};
    ints[1] = 44'(x10);
    ints[2] = 44'(y10);
    ints[3] = 44'(x20);
    ints[4] = 44'(y20);
    ints[5] = 44'(x21);
    ints[6] = 44'(y21);
    ints[7] = 44'sd128 - 44'($signed(t.x[0]));
    ints[8] = 44'sd128 - 44'($signed(t.y[0]));
    ints[9] = 44'(tex0_size.w) + 44'd1;
    ints[10] = 44'(tex0_size.h) + 44'd1;
  end

  //--------------------------------------------------------------------
  // Edge functions at pixel (x0 & ~7, y0), one edge per clock
  //--------------------------------------------------------------------
  logic [2:0][20:0] dx, dy;
  logic signed [21:0] from_x, from_y, start_x, start_y;
  logic signed [20:0] mdx, mdy;
  logic signed [42:0] px, py;
  logic [2:0][43:0] e;
  logic [2:0] open;
  assign dx = {x10, -x20, x21};
  assign dy = {y10, -y20, y21};
  assign start_x = {1'b0, 13'(pos.x) + {3'b0, t.x0[9:3], 3'b0}, 8'd128};
  assign start_y = {1'b0, 13'(pos.y) + {4'b0, t.y0}, 8'd128};
  always_comb begin
    logic [1:0] i, from;
    i = count[1:0] == 2'd3 ? 2'd0 : count[1:0];
    from = i == 2'd2 ? 2'd0 : i + 2'd1;
    mdx = dx[i];
    mdy = dy[i];
    from_x = start_x - 22'($signed(t.x[from]));
    from_y = start_y - 22'($signed(t.y[from]));
    for (int k = 0; k < 3; k++) open[k] = !(dy[k][20] || (dy[k] == '0 && !dx[k][20] && dx[k] != '0));
  end
  kv_mul #(.AW(21), .BW(22), .LAT(4)) mul_x (.clk, .a(mdx), .b(from_y), .p(px));
  kv_mul #(.AW(21), .BW(22), .LAT(4)) mul_y (.clk, .a(mdy), .b(from_x), .p(py));
  always_ff @(posedge clk) if (count >= 4'd4 && count <= 4'd6) e[2'(count - 4'd4)] <= 44'(px) - 44'(py);

  typedef struct packed {
    logic [9:0] x0;
    logic [9:0] x1;
    logic [8:0] y0;
    logic [8:0] y1;
    logic [2:0] open;
    logic [2:0][43:0] e;
    logic [2:0][20:0] dx;
    logic [2:0][20:0] dy;
  } fixed_t;
  fixed_t fixed_read, fixed7;
  slot_t slot_z1, slot_z6, slot7;
  kv_slots #(.W($bits(fixed_t))) ram_fixed (
    .clk, .we(reading && count == 4'd8), .waddr(slot), .d({t.x0, t.x1, t.y0, t.y1, open, e, dx, dy}), .raddr(slot_z6), .q(fixed_read)
  );

  //--------------------------------------------------------------------
  // The program
  //--------------------------------------------------------------------
  logic load, out_we, plane_we, unused_done;
  logic [4:0] load_index, out_index, plane_index;
  slot_t load_tag, out_tag, plane_tag, unused_tag;
  f32_t out_data;
  logic [55:0] plane_data;
  f32_t load_ba, load_ca;
  kv_prog_setup #(.TAG(SLOT_LOG2)) program_ (
    .clk, .rst, .ready, .start, .start_tag(next), .const_we, .const_addr, .const_data, .ints,
    .load, .load_index, .load_tag, .load_a(read_data[0]), .load_b(read_data[1]), .load_c(read_data[2]), .load_ba, .load_ca,
    .out_we, .out_index, .out_data, .out_tag, .plane_we, .plane_index, .plane_data, .plane_tag, .done(unused_done), .done_tag(unused_tag)
  );
  assign read_vertex = t.corner;
  assign read_index = load_index[3:0];
  kv_fp_add minus1 (.clk, .a(read_data[1]), .b(fp_negate(read_data[0])), .q(load_ba));
  kv_fp_add minus2 (.clk, .a(read_data[2]), .b(fp_negate(read_data[0])), .q(load_ca));

  // Depth plane: slopes first, then the value at pixel (0, 0) of the screen.
  logic [55:0] zx_read, zy_read, zx1, zy1, zx7, zy7, z1, z5, z6, my6, z7;
  logic signed [69:0] move_x, move_y;
  logic signed [13:0] at_x, at_y;
  logic plane1, plane7;
  kv_slots #(.W(56)) ram_zx (.clk, .we(plane_we && plane_index == 5'd0), .waddr(plane_tag), .d(plane_data), .raddr(plane_tag), .q(zx_read));
  kv_slots #(.W(56)) ram_zy (.clk, .we(plane_we && plane_index == 5'd1), .waddr(plane_tag), .d(plane_data), .raddr(plane_tag), .q(zy_read));
  logic [18:0] box_read;
  kv_slots #(.W(19)) ram_box (.clk, .we(reading && count == 4'd8), .waddr(slot), .d({t.x0, t.y0}), .raddr(plane_tag), .q(box_read));
  always_ff @(posedge clk) begin
    zx1 <= zx_read;
    zy1 <= zy_read;
    z1 <= plane_data;
    slot_z1 <= plane_tag;
    at_x <= 14'(pos.x) + {4'b0, box_read[18:12], 3'b0};
    at_y <= 14'(pos.y) + {5'b0, box_read[8:0]};
    plane1 <= plane_we && plane_index == 5'd2 && !rst;
    z6 <= z5 + move_x[55:0];
    my6 <= move_y[55:0];
    z7 <= z6 + my6;
    fixed7 <= fixed_read;
  end
  kv_mul #(.AW(56), .BW(14), .LAT(4)) mul_zx (.clk, .a(zx1), .b(at_x), .p(move_x));
  kv_mul #(.AW(56), .BW(14), .LAT(4)) mul_zy (.clk, .a(zy1), .b(at_y), .p(move_y));
  kv_delay #(.W(56), .N(4)) d_z (.clk, .d(z1), .q(z5));
  kv_delay #(.W(112), .N(6)) d_zs (.clk, .d({zx1, zy1}), .q({zx7, zy7}));
  kv_delay #(.W(SLOT_LOG2), .N(5)) d_slot (.clk, .d(slot_z1), .q(slot_z6));
  kv_valid #(.N(6)) d_plane (.clk, .rst, .d(plane1), .q(plane7));
  logic unused_ready;
  always_ff @(posedge clk) slot7 <= slot_z6;
  kv_fifo #(.W($bits(edges_t) + SLOT_LOG2), .LOG2(4)) queue (
    .clk, .rst, .in_valid(plane7), .in_ready(unused_ready), .in_data({fixed7, z7, zx7, zy7, slot7}),
    .out_valid, .out_ready, .out_data({out, out_slot})
  );

  //--------------------------------------------------------------------
  // Values for the pixel pipeline
  //--------------------------------------------------------------------
  function automatic logic [7:0] larger(logic [7:0] a, logic [7:0] b);
    return a > b ? a : b;
  endfunction
  typedef struct packed {
    logic valid;
    logic [3:0] index;
    slot_t slot;
    logic [2:0][31:0] v;  // a0, a1 - a0, a2 - a0
    logic [7:0] e;        // largest exponent
  } attr_t;
  attr_t arriving, a[5];  // a[i]: i clocks after arriving; the attributes come one per clock
  logic load8, load2;
  logic [4:0] index8, index2;
  slot_t tag8, tag2;
  logic [31:0] first8;
  kv_valid #(.N(2)) d_l2 (.clk, .rst, .d(load), .q(load2));
  kv_valid #(.N(6)) d_l8 (.clk, .rst, .d(load2), .q(load8));
  kv_delay #(.W(5 + SLOT_LOG2), .N(2)) d_i2 (.clk, .d({load_index, load_tag}), .q({index2, tag2}));
  kv_delay #(.W(5 + SLOT_LOG2 + 32), .N(6)) d_i8 (.clk, .d({index2, tag2, read_data[0]}), .q({index8, tag8, first8}));
  always_comb begin
    arriving.valid = load8 && index8 < 5'd13;
    arriving.index = index8[3:0];
    arriving.slot = tag8;
    arriving.v = {load_ca, load_ba, first8};
    arriving.e = larger(larger(load_ca[30:23], load_ba[30:23]), first8[30:23]);
  end
  // The normal, and in SKY mode the direction, share one scale.
  logic [7:0] shared;
  logic grouped;
  always_comb begin
    grouped = (a[2].index >= 4'(AT_NX) && a[2].index < 4'(AT_R)) || (shade.mode == MODE_SKY && a[2].index >= 4'(AT_QX) && a[2].index < 4'(AT_NX));
    case (a[2].index)
      4'(AT_QX), 4'(AT_NX): shared = larger(larger(a[0].e, a[1].e), a[2].e);
      4'(AT_QX + 1), 4'(AT_NX + 1): shared = larger(larger(a[3].e, a[1].e), a[2].e);
      default: shared = larger(larger(a[3].e, a[4].e), a[2].e);
    endcase
    if (!grouped) shared = a[2].e;
  end
  attr_t b1, b2;
  logic [2:0][23:0] m2;
  // Significand moved down by the difference of the exponents.
  function automatic logic [23:0] moved(logic [31:0] v, logic [7:0] top);
    logic [7:0] n;
    n = top - v[30:23];
    if (v[30:23] == 8'd0 || n > 8'd24) return '0;
    return {1'b1, v[22:0]} >> n[4:0];
  endfunction
  function automatic logic signed [24:0] signed_(logic neg, logic [23:0] m);
    return neg ? -{1'b0, m} : {1'b0, m};
  endfunction
  // 1/w: one clock for the largest exponent, one to move.
  logic w3, w4;
  slot_t w_slot3, w_slot4;
  logic [2:0][31:0] iw3;
  logic [7:0] w_top3, w_top4;
  logic [2:0][23:0] w_m4;
  always_ff @(posedge clk) begin
    a[0] <= arriving;
    for (int i = 1; i < 5; i++) a[i] <= a[i-1];
    b1 <= a[2];
    b1.e <= shared;
    b2 <= b1;
    for (int k = 0; k < 3; k++) m2[k] <= moved(b1.v[k], b1.e);
    values.a_we <= b2.valid && !rst;
    values.a_slot <= b2.slot;
    values.a_index <= b2.index;
    values.a.m0 <= signed_(b2.v[0][31], m2[0]);
    values.a.m1 <= signed_(b2.v[1][31], m2[1]);
    values.a.m2 <= signed_(b2.v[2][31], m2[2]);
    values.a.e <= $signed({1'b0, b2.e}) - 9'sd127;

    iw3 <= read_data;
    w_top3 <= larger(larger(read_data[0][30:23], read_data[1][30:23]), read_data[2][30:23]);
    w3 <= load2 && index2 == 5'd14 && !rst;
    w_slot3 <= tag2;
    for (int k = 0; k < 3; k++) w_m4[k] <= moved(iw3[k], w_top3);
    w_top4 <= w_top3;
    w4 <= w3 && !rst;
    w_slot4 <= w_slot3;
    values.q_we <= w4 && !rst;
    values.q_slot <= w_slot4;
    values.q.q <= w_m4;
    values.q.s_exp <= $signed({1'b0, w_top4}) - 9'sd150;

    values.m_we <= out_we && !rst;
    values.m_slot <= out_tag;
    values.m_index <= out_index[2:0];
    values.m <= out_data == 32'd0 ? '0 : {out_data[31], 12'(out_data[30:23]) - 12'd138, 1'b1, out_data[22:12]};
  end
endmodule
