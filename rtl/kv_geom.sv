// The geometry unit: reads indices, keeps the last 32 transformed vertices,
// clips, culls and sets up the triangles in their order.
//
//   indices -> vertex cache -+-> [triangles] -> accept/clip -> kv_cull -> kv_setup -> pixel pipeline
//                            +-> kv_vertex -> vertex memories ----^-------------^
module kv_geom
  import kv_types_pkg::*, kvgpu_pkg::*, kv_fp_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,           // state words, constant unless idle
  input  logic               state_we,     // the same words while they are written
  input  logic [6:0]         state_addr,
  input  logic [31:0]        state_data,
  input  logic               forget,       // memory changed: empty the vertex cache
  input  logic               start,
  output logic               start_ready,
  input  logic [23:0]        start_count,  // indices
  output logic               index_error,  // index not below VERTEX_COUNT
  output logic [15:0]        error_index,
  output logic               idle,         // and no triangle left in the pixel pipeline
  output logic               index_req_valid,
  input  logic               index_req_ready,
  output logic [35:0]        index_req_addr,
  output logic [1:0]         index_req_len,
  input  logic               index_rsp_valid,
  output logic               vertex_req_valid,
  input  logic               vertex_req_ready,
  output logic [35:0]        vertex_req_addr,
  output logic [1:0]         vertex_req_len,
  input  logic               vertex_rsp_valid,
  input  logic [127:0]       rsp_data,
  output values_bus_t        values,
  output logic               tri_valid,
  input  logic               tri_ready,
  output edges_t             edges,
  output slot_t              tri_slot,
  input  logic               free,
  output logic               count_vertex,
  output logic               count_triangle,
  output logic               count_setup
);
  raster_t raster;
  assign raster = st[ST_RASTER];

  //--------------------------------------------------------------------
  // Start: the depth offset words again, zero when OFFSET is off
  //--------------------------------------------------------------------
  typedef enum logic [1:0] {IDLE, UNITS, SLOPE, FETCH} state_e;
  state_e state;
  logic [23:0] indices_left;   // not unpacked yet
  logic [20:0] words_left;     // not requested yet, 16 byte words
  logic [34:0] next_word;
  logic const_we;
  logic [6:0] const_addr;
  logic [31:0] const_data;
  always_ff @(posedge clk) begin
    const_we <= state_we || state == UNITS || state == SLOPE;
    const_addr <= state == UNITS ? ST_OFFSET_UNITS : state == SLOPE ? ST_OFFSET_SLOPE : state_addr;
    const_data <= state == IDLE || state == FETCH ? state_data : !raster.offset ? 32'd0 : state == UNITS ? st[ST_OFFSET_UNITS] : st[ST_OFFSET_SLOPE];
  end

  //--------------------------------------------------------------------
  // Indices
  //--------------------------------------------------------------------
  logic [5:0] raw_used;   // words in the queue or on their way
  logic raw_valid, raw_done, unused_ready0, ask;
  logic [127:0] raw;
  logic [2:0] place_;
  logic unpack, look, have, blocked;
  logic [15:0] index;     // looked up now, valid with `have`
  assign index_req_valid = state == FETCH && words_left != '0 && raw_used <= 6'd28;
  assign index_req_addr = {next_word[33:0], 2'b0};
  assign index_req_len = words_left >= 21'd4 ? 2'd3 : 2'(words_left - 21'd1);
  assign ask = index_req_valid && index_req_ready;
  kv_fifo #(.W(128), .LOG2(5)) raws (
    .clk, .rst, .in_valid(index_rsp_valid), .in_ready(unused_ready0), .in_data(rsp_data),
    .out_valid(raw_valid), .out_ready(raw_done), .out_data(raw)
  );
  assign unpack = state == FETCH && raw_valid && indices_left != '0 && (!have || look);
  assign look = have && !blocked;
  assign raw_done = unpack && (place_ == 3'd7 || indices_left == 24'd1);
  assign start_ready = state == IDLE;
  always_ff @(posedge clk) begin
    if (unpack) index <= raw[16*place_+:16];
    if (state == IDLE) begin
      indices_left <= start_count;
      words_left <= 21'((25'(start_count) + 25'd7) >> 3);
      next_word <= {3'b0, st[ST_INDEX_BASE]};
    end else begin
      if (unpack) indices_left <= indices_left - 24'd1;
      if (ask) begin
        next_word <= next_word + 35'd1;
        words_left <= words_left >= 21'd4 ? words_left - 21'd4 : 21'd0;
      end
    end
    if (rst) begin
      state <= IDLE;
      have <= 1'b0;
      raw_used <= '0;
      place_ <= '0;
    end else begin
      case (state)
        IDLE: if (start) state <= UNITS;
        UNITS: state <= SLOPE;
        SLOPE: state <= FETCH;
        default: if (indices_left == '0 && !have) state <= IDLE;
      endcase
      have <= unpack || (have && !look);
      raw_used <= raw_used + (ask ? 6'(index_req_len) + 6'd1 : 6'd0) - 6'(raw_done);
      if (unpack) place_ <= raw_done ? 3'd0 : place_ + 3'd1;
    end
  end

  //--------------------------------------------------------------------
  // Vertex cache: 32 places, the oldest is replaced unless a waiting
  // triangle still uses it
  //--------------------------------------------------------------------
  logic [31:0] known, ready_, hit;
  logic [15:0] tag[32];
  logic [7:0] uses[32];
  logic [4:0] victim, hit_entry, entry;
  logic any_hit, room, fetch_ready, miss, tri_room, bad;
  logic [1:0] corner;
  logic [1:0][4:0] corners;
  always_comb begin
    hit_entry = '0;
    for (int k = 0; k < 32; k++) begin
      hit[k] = known[k] && tag[k] == index;
      if (hit[k]) hit_entry |= 5'(k);
    end
  end
  assign any_hit = hit != '0;
  assign room = uses[victim] == '0;
  assign entry = any_hit ? hit_entry : victim;
  assign bad = have && {1'b0, index} >= st[ST_VERTEX_COUNT][16:0];
  assign blocked = bad || !tri_room || (!any_hit && !(room && fetch_ready));
  assign miss = look && !any_hit;
  assign count_vertex = miss;
  logic give, give_borrowed, clip_done;
  vertex_t [2:0] give_corner, given;
  logic give_any;
  assign give_any = (give && !give_borrowed) || clip_done;
  assign given = clip_done ? head_corner : give_corner;
  vertex_t [2:0] head_corner;
  always_ff @(posedge clk) begin
    index_error <= bad && !rst;
    error_index <= index;
    if (miss) tag[victim] <= index;
    if (look) corners <= {entry, corners[1]};
    if (rst || forget || state_we) begin
      known <= '0;
      ready_ <= '0;
    end else begin
      if (miss) begin
        known[victim] <= 1'b1;
        ready_[victim] <= 1'b0;
      end
      if (flagged3) ready_[flag_entry3] <= 1'b1;
    end
    if (rst) begin
      victim <= '0;
      corner <= '0;
      for (int k = 0; k < 32; k++) uses[k] <= '0;
    end else begin
      if (miss || (have && !any_hit && !room)) victim <= victim + 5'd1;
      if (look) corner <= corner == 2'd2 ? 2'd0 : corner + 2'd1;
      for (int k = 0; k < 32; k++)
        uses[k] <= uses[k] + 8'(look && entry == 5'(k)) - 8'(give_any && given[0][4:0] == 5'(k))
            - 8'(give_any && given[1][4:0] == 5'(k)) - 8'(give_any && given[2][4:0] == 5'(k));
    end
  end

  logic head_valid, head_ready;
  logic [2:0][4:0] head;
  kv_fifo #(.W(15), .LOG2(4)) triangles (
    .clk, .rst, .in_valid(look && corner == 2'd2), .in_ready(tri_room), .in_data({entry, corners}),
    .out_valid(head_valid), .out_ready(head_ready), .out_data(head)
  );
  assign head_corner = {1'b0, head[2], 1'b0, head[1], 1'b0, head[0]};
  assign count_triangle = head_valid && head_ready;

  //--------------------------------------------------------------------
  // Vertices and their memories
  //--------------------------------------------------------------------
  logic va_we, vc_we, vx_we, vx_index, finished, vertex_idle;
  logic [8:0] va_addr;
  logic [31:0] va_data, vc_data;
  logic [1:0] vc_index;
  logic [4:0] vc_entry, vx_entry, finished_entry;
  logic [19:0] vx_data;
  logic [5:0] side_we, side;
  logic [5:0][4:0] side_entry;
  kv_vertex vertices (
    .clk, .rst, .st, .const_we, .const_addr, .const_data, .in_valid(miss), .in_ready(fetch_ready), .in_index(index), .in_entry(victim),
    .req_valid(vertex_req_valid), .req_ready(vertex_req_ready), .req_addr(vertex_req_addr), .rsp_valid(vertex_rsp_valid), .rsp_data,
    .out_we(va_we), .out_addr(va_addr), .out_data(va_data), .clip_we(vc_we), .clip_index(vc_index), .clip_entry(vc_entry),
    .clip_data(vc_data), .xy_we(vx_we), .xy_index(vx_index), .xy_entry(vx_entry), .xy_data(vx_data),
    .side_we, .side, .side_entry, .finished, .finished_entry, .idle(vertex_idle)
  );
  assign vertex_req_len = 2'd3;

  logic ca_we, cc_we, cx_we, cx_index;
  logic [7:0] ca_addr;
  logic [31:0] ca_data, cc_data;
  logic [1:0] cc_index;
  logic [3:0] cc_entry, cx_entry;
  logic [19:0] cx_data;
  vertex_t [2:0] setup_vertex, pick;
  vertex_t inner, outer;
  logic [3:0] setup_index, clip_read_index;
  logic [2:0][31:0] setup_data;
  logic [31:0] inner_data, outer_data;
  logic [3:0][31:0] inner_clip, outer_clip, flag_clip;
  logic [2:0][19:0] pick_x, pick_y;
  for (genvar k = 0; k < 3; k++) begin : g_setup_read
    kv_vread r (.clk, .a_we(va_we), .a_addr(va_addr), .a_data(va_data), .b_we(ca_we), .b_addr(ca_addr), .b_data(ca_data),
      .vertex(setup_vertex[k]), .index(setup_index), .q(setup_data[k]));
    kv_corners #(.W(20)) x (.clk, .a_we(vx_we && !vx_index), .a_addr(vx_entry), .a_data(vx_data), .b_we(cx_we && !cx_index),
      .b_addr(cx_entry), .b_data(cx_data), .vertex(pick[k]), .q(pick_x[k]));
    kv_corners #(.W(20)) y (.clk, .a_we(vx_we && vx_index), .a_addr(vx_entry), .a_data(vx_data), .b_we(cx_we && cx_index),
      .b_addr(cx_entry), .b_data(cx_data), .vertex(pick[k]), .q(pick_y[k]));
  end
  kv_vread r_inner (.clk, .a_we(va_we), .a_addr(va_addr), .a_data(va_data), .b_we(ca_we), .b_addr(ca_addr), .b_data(ca_data),
    .vertex(inner), .index(clip_read_index), .q(inner_data));
  kv_vread r_outer (.clk, .a_we(va_we), .a_addr(va_addr), .a_data(va_data), .b_we(ca_we), .b_addr(ca_addr), .b_data(ca_data),
    .vertex(outer), .index(clip_read_index), .q(outer_data));
  for (genvar k = 0; k < 4; k++) begin : g_clip_read
    logic a_we, b_we;
    assign a_we = vc_we && vc_index == 2'(k);
    assign b_we = cc_we && cc_index == 2'(k);
    kv_corners #(.W(32)) c_inner (.clk, .a_we, .a_addr(vc_entry), .a_data(vc_data), .b_we, .b_addr(cc_entry), .b_data(cc_data),
      .vertex(inner), .q(inner_clip[k]));
    kv_corners #(.W(32)) c_outer (.clk, .a_we, .a_addr(vc_entry), .a_data(vc_data), .b_we, .b_addr(cc_entry), .b_data(cc_data),
      .vertex(outer), .q(outer_clip[k]));
    kv_corners #(.W(32)) c_flag (.clk, .a_we, .a_addr(vc_entry), .a_data(vc_data), .b_we, .b_addr(cc_entry), .b_data(cc_data),
      .vertex({1'b0, finished_entry}), .q(flag_clip[k]));
  end

  // Behind each finished vertex: on which sides of the screen does it lie?
  logic flagged1, flagged2, flagged3;
  logic [4:0] flag_entry1, flag_entry2, flag_entry3;
  logic [3:0][31:0] flag1;
  logic [5:0] beyond2, beyond[32], sides[32];
  always_ff @(posedge clk) begin
    flag1 <= flag_clip;
    flag_entry1 <= finished_entry;
    flag_entry2 <= flag_entry1;
    flag_entry3 <= flag_entry2;
    {flagged1, flagged2, flagged3} <= rst ? 3'b0 : {finished, flagged1, flagged2};
    for (int k = 0; k < 3; k++) begin
      beyond2[2*k] <= fp_less(flag1[k], fp_negate(flag1[3]));
      beyond2[2*k+1] <= fp_less(flag1[3], flag1[k]);
    end
    if (flagged2) beyond[flag_entry2] <= beyond2;
    for (int k = 0; k < 6; k++) if (side_we[k]) sides[side_entry[k]][k] <= side[k];
  end

  //--------------------------------------------------------------------
  // Accept, reject or clip
  //--------------------------------------------------------------------
  logic whole, outside, crossing, clip_run, fan_valid, cull_ready, cull_valid, all_given;
  vertex_t [2:0] fan_corner;
  logic [5:0] on_way;  // triangles between here and the end of setup's reading
  assign whole = head_valid && ready_[head[0]] && ready_[head[1]] && ready_[head[2]];
  assign outside = (beyond[head[0]] & beyond[head[1]] & beyond[head[2]]) != '0;
  assign crossing = (sides[head[0]] | sides[head[1]] | sides[head[2]]) != '0;
  assign clip_run = whole && !outside && crossing;
  assign pick = clip_run ? fan_corner : head_corner;
  assign cull_valid = clip_run ? fan_valid : whole;
  assign head_ready = clip_run ? clip_done : whole && cull_ready;
  assign all_given = on_way == '0;
  always_ff @(posedge clk)
    if (rst) on_way <= '0;
    else on_way <= on_way + 6'(cull_valid && cull_ready) - 6'(give);

  kv_clip clipper (
    .clk, .rst, .const_we, .const_addr, .const_data, .in_valid(clip_run), .in_ready(clip_done), .in_corner(head_corner),
    .inner, .outer, .inner_clip, .outer_clip, .read_index(clip_read_index), .inner_data, .outer_data,
    .out_we(ca_we), .out_addr(ca_addr), .out_data(ca_data), .clip_we(cc_we), .clip_index(cc_index), .clip_entry(cc_entry),
    .clip_data(cc_data), .xy_we(cx_we), .xy_index(cx_index), .xy_entry(cx_entry), .xy_data(cx_data),
    .fan_valid, .fan_ready(cull_ready), .fan_corner, .fans_done(all_given)
  );

  logic cull_out_valid, cull_out_ready, setup_idle;
  screen_triangle_t culled;
  kv_cull cull (
    .clk, .rst, .st, .in_valid(cull_valid), .in_ready(cull_ready), .in_drop(!clip_run && outside), .in_borrowed(clip_run),
    .in_corner(pick), .in_x(pick_x), .in_y(pick_y), .out_valid(cull_out_valid), .out_ready(cull_out_ready), .out(culled)
  );
  kv_setup setup (
    .clk, .rst, .st, .const_we, .const_addr, .const_data, .in_valid(cull_out_valid), .in_ready(cull_out_ready), .in(culled),
    .give_back(give), .give_borrowed, .give_corner, .read_vertex(setup_vertex), .read_index(setup_index), .read_data(setup_data),
    .values, .out_valid(tri_valid), .out_ready(tri_ready), .out(edges), .out_slot(tri_slot), .free, .idle(setup_idle), .count_setup
  );
  assign idle = state == IDLE && !start && !head_valid && corner == '0 && vertex_idle && all_given && setup_idle;
endmodule
