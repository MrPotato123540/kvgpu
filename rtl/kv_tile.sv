// SPDX-License-Identifier: Apache-2.0
// CLEAR, LOAD and STORE: the tile memory filled, read from or written to the
// memory, four pixels per clock. docs/SPEC.md, section 2.
module kv_tile
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,
  input  logic               start,      // while not busy
  input  logic [1:0]         kind,       // 0 clear, 1 load, 2 store
  input  logic               do_color,
  input  logic               do_depth,
  input  logic               linear,
  input  logic               swap_rb,
  output logic               busy,       // stores may still wait for the memory's answer
  output logic               stores,     // a store that must not be cut off
  // tile memory
  output logic               color_re,
  output logic               depth_re,
  output logic [15:0]        raddr,
  input  logic [127:0]       color_rdata,
  input  logic [95:0]        depth_rdata,
  output logic [15:0]        color_we,
  output logic [3:0]         depth_we,
  output logic [15:0]        waddr,
  output logic [127:0]       color_wdata,
  output logic [95:0]        depth_wdata,
  // memory
  output logic               read_valid,
  input  logic               read_ready,
  output logic [35:0]        read_addr,
  output logic [3:0]         read_len,
  input  logic               rsp_valid,
  input  logic [127:0]       rsp_data,
  output logic               write_valid,
  input  logic               write_ready,
  output logic [35:0]        write_addr,
  output logic [3:0]         write_len,
  output logic               data_valid,
  input  logic               data_ready,
  output logic [127:0]       data
);
  tile_pos_t pos;
  tile_size_t size;
  scissor_min_t lo;
  scissor_max_t hi;
  assign pos = st[ST_TILE_POS];
  assign size = st[ST_TILE_SIZE];
  assign lo = st[ST_SCISSOR_MIN];
  assign hi = st[ST_SCISSOR_MAX];
  localparam logic [1:0] CLEAR = 2'd0, LOAD = 2'd1, STORE = 2'd2;
  function automatic logic [15:0] word_of(logic [8:0] y, logic [7:0] x4);
    return {y, 7'b0} + {2'b0, y, 5'b0} + {8'b0, x4};
  endfunction

  typedef enum logic [2:0] {IDLE, BOX, CLEARING, PLANE, MOVE, DRAIN} state_e;
  state_e state;
  logic [1:0] job;
  logic with_color, with_depth, rows, swap, plane;  // plane 1: depth
  logic plane_end;
  assign busy = state != IDLE;
  assign stores = busy && job == STORE;

  //--------------------------------------------------------------------
  // Clear: the part of the tile inside the scissor
  //--------------------------------------------------------------------
  logic signed [13:0] bx0, bx1, by0, by1;  // tile coordinates
  logic [7:0] cx, cx_first, cx_last;
  logic [8:0] cy;
  logic empty;
  logic signed [13:0] end_x, end_y, size_w, size_h;
  assign end_x = 14'(hi.x) - 14'(pos.x);
  assign end_y = 14'(hi.y) - 14'(pos.y);
  assign size_w = 14'(size.w);
  assign size_h = 14'(size.h);
  assign empty = bx0 >= bx1 || by0 >= by1;
  assign cx_first = bx0[9:2];
  assign cx_last = 8'((bx1 - 14'sd1) >>> 2);

  //--------------------------------------------------------------------
  // Bursts: 8 words for two blocks, or up to 16 of a line
  //--------------------------------------------------------------------
  logic [7:0] width4;                 // words per line
  assign width4 = size.w[9:2];
  logic [35:0] line_addr, addr;
  logic [27:0] stride;                // 16 byte units
  logic [7:0] ax;                     // word inside the line
  logic [8:0] ay;
  logic asked, ask;
  logic [3:0] ask_len;
  logic [7:0] ax_left;
  assign ax_left = width4 - ax;
  assign ask_len = !rows ? 4'd7 : ax_left > 8'd16 ? 4'd15 : 4'(ax_left - 8'd1);
  assign addr = line_addr + (rows ? 36'(ax) : {26'b0, ax, 2'b0});
  assign read_valid = state == MOVE && job == LOAD && !asked;
  assign write_valid = state == MOVE && job == STORE && !asked;
  assign {read_addr, write_addr} = {2{addr}};
  assign {read_len, write_len} = {2{ask_len}};
  assign ask = (read_valid && read_ready) || (write_valid && write_ready);

  //--------------------------------------------------------------------
  // Words in the order of the memory
  //--------------------------------------------------------------------
  logic [7:0] mx;
  logic [8:0] my;
  logic [1:0] mr;                     // line inside the block
  logic moved, step, row_end, all_end;
  logic [6:0] queued;                 // words read for a store, not sent
  assign step = state == MOVE && !moved && (job == LOAD ? rsp_valid : queued < 7'd60);
  assign row_end = mx == width4 - 8'd1 && (rows || mr == 2'd3);
  assign all_end = row_end && my + (rows ? 9'd1 : 9'd4) >= size.h[8:0];

  logic [15:0] here;
  logic load_step, swap1, q_plane, q_swap, read_step, q_valid;
  logic [127:0] rsp1, color_in, stored;
  assign here = word_of(my + 9'(mr), mx);
  assign read_step = step && job == STORE;
  assign load_step = step && job == LOAD;
  assign color_re = read_step && !plane;
  assign depth_re = read_step && plane;
  assign raddr = here;
  function automatic logic [127:0] swapped(logic [127:0] v, logic on);
    for (int i = 0; i < 4; i++) swapped[32*i+:32] = on ? {v[32*i+24+:8], v[32*i+:8], v[32*i+8+:8], v[32*i+16+:8]} : v[32*i+:32];
  endfunction
  kv_valid #(.N(FB_LAT)) d_read (.clk, .rst, .d(read_step), .q(q_valid));
  kv_delay #(.W(2), .N(FB_LAT)) d_plane (.clk, .d({plane, swap}), .q({q_plane, q_swap}));
  always_comb begin
    stored = swapped(color_rdata, q_swap);
    if (q_plane) for (int i = 0; i < 4; i++) stored[32*i+:32] = {8'b0, depth_rdata[24*i+:24]};
  end
  logic unused_ready, clearing1;
  kv_fifo #(.W(128), .LOG2(6)) queue (
    .clk, .rst, .in_valid(q_valid), .in_ready(unused_ready), .in_data(stored), .out_valid(data_valid), .out_ready(data_ready), .out_data(data)
  );
  assign plane_end = moved && asked && (job == LOAD || queued == '0);
  assign color_in = swapped(rsp1, swap1);

  always_ff @(posedge clk) begin
    // Writes to the tile memory
    waddr <= state == CLEARING ? word_of(cy, cx) : here;
    rsp1 <= rsp_data;
    swap1 <= swap;
    for (int i = 0; i < 4; i++) begin
      logic in_box, w_color, w_depth;
      in_box = 14'({cx, 2'(i)}) >= bx0 && 14'({cx, 2'(i)}) < bx1;
      w_color = (state == CLEARING && with_color && in_box) || (load_step && !plane);
      w_depth = (state == CLEARING && with_depth && in_box) || (load_step && plane);
      color_we[4*i+:4] <= {4{w_color && !rst}};
      depth_we[i] <= w_depth && !rst;
    end
    clearing1 <= state == CLEARING;

    case (state)
      IDLE: begin
        job <= kind;
        {with_color, with_depth, rows, swap} <= {do_color, do_depth, linear, swap_rb};
        plane <= !do_color;
      end
      BOX: begin
        cx <= cx_first;
        cy <= by0[8:0];
      end
      CLEARING: begin
        cx <= cx == cx_last ? cx_first : cx + 8'd1;
        if (cx == cx_last) cy <= cy + 9'd1;
      end
      PLANE: begin
        line_addr <= {2'b0, plane ? st[ST_DEPTH_BASE] : st[ST_COLOR_BASE], 2'b0};
        stride <= {plane ? st[ST_DEPTH_STRIDE][31:6] : st[ST_COLOR_STRIDE][31:6], 2'b0};
        {ax, ay, mx, my, mr} <= '0;
        {asked, moved} <= '0;
      end
      MOVE: begin
        if (ask) begin
          if (ax_left <= (rows ? 8'd16 : 8'd2)) begin
            ax <= '0;
            ay <= ay + (rows ? 9'd1 : 9'd4);
            line_addr <= line_addr + 36'(stride);
            asked <= ay + (rows ? 9'd1 : 9'd4) >= size.h[8:0];
          end else ax <= ax + (rows ? 8'd16 : 8'd2);
        end
        if (step) begin
          if (!rows) mr <= mr + 2'd1;
          if (rows || mr == 2'd3) mx <= row_end ? '0 : mx + 8'd1;
          if (row_end) my <= my + (rows ? 9'd1 : 9'd4);
          moved <= all_end;
        end
        if (plane_end) plane <= 1'b1;
      end
      default: ;
    endcase
    // Box of the clear in tile coordinates
    bx0 <= lo.x > pos.x ? 14'(lo.x) - 14'(pos.x) : 14'd0;
    by0 <= lo.y > pos.y ? 14'(lo.y) - 14'(pos.y) : 14'd0;
    bx1 <= end_x < size_w ? end_x : size_w;
    by1 <= end_y < size_h ? end_y : size_h;

    if (rst) begin
      state <= IDLE;
      queued <= '0;
    end else begin
      queued <= queued + 7'(read_step) - 7'(data_valid && data_ready);
      case (state)
        IDLE: if (start && (do_color || do_depth)) state <= kind == CLEAR ? BOX : PLANE;
        BOX: state <= empty ? IDLE : CLEARING;
        CLEARING: if (cx == cx_last && 14'(cy) == by1 - 14'sd1) state <= DRAIN;
        PLANE: state <= MOVE;
        MOVE: if (plane_end) state <= !plane && with_depth ? PLANE : DRAIN;
        default: state <= IDLE;
      endcase
    end
  end
  assign color_wdata = clearing1 ? {4{st[ST_CLEAR_COLOR]}} : color_in;
  always_comb for (int i = 0; i < 4; i++) depth_wdata[24*i+:24] = clearing1 ? st[ST_CLEAR_DEPTH][23:0] : rsp1[32*i+:24];
endmodule
