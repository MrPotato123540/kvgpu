// SPDX-License-Identifier: Apache-2.0
// Command processor: reads packets from the ring and from called lists,
// checks them and runs them one after the other. docs/SPEC.md, section 2.
module kv_cmd
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic               reset_head,
  input  logic               enable,
  input  logic               halted,       // an error is waiting for a reset
  input  logic [31:0]        ring_base,
  input  logic [31:0]        ring_size,
  input  logic [31:0]        tail,
  input  logic [31:0]        timeout,
  output logic [31:0]        head,
  output logic               busy,
  output logic               fence_we,
  output logic [31:0]        fence_value,
  output logic               fence_irq,
  output logic               error,
  output logic [3:0]         error_code,
  output logic [31:0]        error_info,
  // memory
  output logic               req_valid,
  input  logic               req_ready,
  output logic [35:0]        req_addr,
  output logic [3:0]         req_len,
  input  logic               rsp_valid,
  input  logic [127:0]       rsp_data,
  // state
  output logic [127:0][31:0] st,
  output logic               state_we,
  output logic [6:0]         state_addr,
  output logic [31:0]        state_data,
  output logic               lut_we,
  output lut_e               lut_table,
  output logic [9:0]         lut_addr,
  output logic [31:0]        lut_data,
  // the other units
  output logic               draw,
  input  logic               draw_ready,
  output logic [23:0]        draw_count,
  input  logic               draw_idle,    // nothing left in geometry and pixel pipeline
  output logic               tile,
  output logic [1:0]         tile_kind,
  output logic [3:0]         tile_flags,   // swap_rb, linear, depth, color
  input  logic               tile_busy,
  input  logic               writes_idle,
  output logic               flush,
  input  logic               flushing
);
  //--------------------------------------------------------------------
  // Word stream: up to two pieces of memory, for a ring that wraps around
  //--------------------------------------------------------------------
  logic open, open_ring;           // start a stream
  logic [35:0] fetch_addr;
  logic [20:0] fetch_words, more_words;  // still to request, 4 byte words from an aligned address
  logic [4:0] raw_used;            // asked for and not taken
  logic [4:0] raw_held;            // arrived and not taken
  logic ask, raw_valid, raw_done, unused_ready, word_valid, word_take, close, closing;
  logic [127:0] raw;
  logic [1:0] at;
  logic [31:0] word;
  logic [20:0] stream_left;        // words not taken yet
  logic [31:0] list_addr;
  logic [19:0] list_count;
  logic [31:0] mask, next_ring;
  logic [20:0] available, to_end, first_words;
  assign mask = ring_size - 32'd1;
  assign next_ring = head & mask;
  assign available = 21'((tail - head) & mask);
  assign to_end = 21'(ring_size - (head & mask));
  assign first_words = available < to_end ? available : to_end;
  assign req_valid = fetch_words != '0 && raw_used <= 5'd12 && !closing;
  assign req_addr = fetch_addr;
  assign req_len = fetch_words >= 21'd16 ? 4'd3 : 4'((fetch_words - 21'd1) >> 2);
  assign ask = req_valid && req_ready;
  kv_fifo #(.W(128), .LOG2(4)) raws (
    .clk, .rst(rst || (closing && raw_used == raw_held)), .in_valid(rsp_valid), .in_ready(unused_ready), .in_data(rsp_data),
    .out_valid(raw_valid), .out_ready(raw_done), .out_data(raw)
  );
  assign word = raw[32*at+:32];
  assign word_valid = raw_valid && stream_left != '0 && !closing;
  assign raw_done = word_take && (at == 2'd3 || stream_left == 21'd1);
  always_ff @(posedge clk) begin
    if (open) begin
      fetch_addr <= open_ring ? {2'b0, ring_base, 2'b0} + {6'b0, next_ring[31:2]} : {2'b0, list_addr, 2'b0};
      fetch_words <= open_ring ? first_words + 21'(head[1:0]) : 21'(list_count);
      more_words <= open_ring ? available - first_words : '0;
      stream_left <= open_ring ? available : 21'(list_count);
      at <= open_ring ? head[1:0] : 2'd0;
    end else begin
      if (ask) begin
        fetch_addr <= fetch_addr + 36'(req_len) + 36'd1;
        fetch_words <= fetch_words >= 21'd16 ? fetch_words - 21'd16 : '0;
      end else if (fetch_words == '0 && more_words != '0) begin
        fetch_addr <= {2'b0, ring_base, 2'b0};
        fetch_words <= more_words;
        more_words <= '0;
      end
      if (word_take) begin
        at <= raw_done ? 2'd0 : at + 2'd1;
        stream_left <= stream_left - 21'd1;
      end
    end
    if (rst) begin
      fetch_words <= '0;
      more_words <= '0;
      stream_left <= '0;
      raw_used <= '0;
      raw_held <= '0;
      closing <= 1'b0;
    end else begin
      if (closing && raw_used == raw_held) begin
        closing <= 1'b0;
        raw_used <= '0;
        raw_held <= '0;
      end else begin
        raw_used <= raw_used + (ask ? 5'(req_len) + 5'd1 : 5'd0) - 5'(raw_done);
        raw_held <= raw_held + 5'(rsp_valid) - 5'(raw_done);
      end
      if (close) begin  // forget the rest of the stream
        closing <= 1'b1;
        fetch_words <= '0;
        more_words <= '0;
        stream_left <= '0;
      end
    end
  end

  //--------------------------------------------------------------------
  // Packets
  //--------------------------------------------------------------------
  typedef enum logic [4:0] {
    IDLE, HEADER, CHECK, DECIDE, SKIP, WAIT_IDLE, WRITE, DRAW, TILE, TILE_WAIT, FLUSH, FENCE, CALL, OPEN_LIST, FINISH, BAD, HALT
  } state_e;
  state_e state;
  logic in_list;
  logic [31:0] header;
  logic [7:0] op;
  logic [12:0] payload, payload_left;
  logic [20:0] ring_used;          // words of the ring used by this packet
  logic [31:0] timer;
  logic [1:0] check;               // clocks for the checks of the state words
  logic [11:0] write_at;
  logic gpu_idle, ring_ok, fits, range_ok, count_ok, target_ok, draw_ok;
  pkt_set_t as_set;
  pkt_lut_t as_lut;
  pkt_call_t as_call;
  assign as_set = header;
  assign as_lut = header;
  assign as_call = header;
  assign op = header[31:24];
  assign gpu_idle = draw_idle && !tile_busy;

  always_comb begin
    case (op)
      PKT_NOP, PKT_SET, PKT_LUT: payload = 13'(as_set.count);
      PKT_FENCE, PKT_CALL: payload = 13'd1;
      default: payload = '0;
    endcase
  end
  function automatic logic [1:0] mod3(logic [23:0] v);
    logic [4:0] sum;
    logic [2:0] s2;
    sum = '0;
    for (int i = 0; i < 12; i++) sum += 5'(v[2*i+:2] == 2'd3 ? 2'd0 : v[2*i+:2]);  // up to 24
    s2 = 3'(sum[1:0] == 2'd3 ? 2'd0 : sum[1:0]) + 3'(sum[3:2] == 2'd3 ? 2'd0 : sum[3:2]) + 3'(sum[4]);
    return s2 >= 3'd3 ? 2'(s2 - 3'd3) : s2[1:0];
  endfunction

  // Checks, one or two clocks behind the state words.
  tile_pos_t pos;
  tile_size_t size;
  raster_t raster;
  shade_t shade;
  assign pos = st[ST_TILE_POS];
  assign size = st[ST_TILE_SIZE];
  assign raster = st[ST_RASTER];
  assign shade = st[ST_SHADE];
  function automatic logic texture_ok(logic on, tex0_size_t t);
    logic [11:0] w1, h1;
    logic [12:0] w, h;
    w1 = t.w;
    h1 = t.h;
    w = 13'(w1) + 13'd1;
    h = 13'(h1) + 13'd1;
    return !on || (t.levels < 4'd12 && ((w >> t.levels) != '0 || (h >> t.levels) != '0));
  endfunction
  logic target1, draw1, count1;
  logic [20:0] left_with_header;
  always_ff @(posedge clk) begin
    ring_ok <= ring_size >= 32'd64 && ring_size <= 32'h100000 && (ring_size & mask) == '0;
    target1 <= size.w >= 12'd8 && size.w <= 12'd640 && size.w[2:0] == '0 && size.h >= 12'd4 && size.h <= 12'd360 &&
        size.h[1:0] == '0 && pos.x[2:0] == '0;
    draw1 <= st[ST_VERTEX_COUNT] != '0 && st[ST_VERTEX_COUNT] <= 32'h10000 && raster.cull != 2'd3 && raster.blend <= 3'd5 &&
        shade.mix <= 3'd4 && texture_ok(shade.tex0, st[ST_TEX0_SIZE]) && texture_ok(shade.tex1, st[ST_TEX1_SIZE]);
    count1 <= mod3(header[23:0]) == 2'd0;
    target_ok <= target1;
    draw_ok <= target1 && draw1;
    count_ok <= count1;
    fits <= 21'(payload) < left_with_header;
    range_ok <= payload != '0 && (op == PKT_SET ? 14'(as_set.start) + 14'(as_set.count) <= 14'(STATE_WORDS)
        : 14'(as_lut.start) + 14'(as_lut.count) <= (as_lut.table_ == LUT_GAMMA ? 14'd256 : 14'd1024));
  end
  assign word_take = word_valid && (state == HEADER || state == SKIP || state == WRITE || state == FENCE || state == CALL);
  logic [31:0] next_head;
  assign next_head = (head + 32'(ring_used)) & mask;
  assign draw = state == DRAW;
  assign draw_count = header[23:0];
  assign tile = state == TILE;
  assign tile_kind = op == PKT_CLEAR ? 2'd0 : op == PKT_LOAD ? 2'd1 : 2'd2;
  assign tile_flags = op == PKT_CLEAR ? {2'b0, header[1:0]} : header[3:0];
  assign busy = (state != IDLE && state != HALT) || (enable && ring_ok && !halted && available != '0) || !gpu_idle || !writes_idle;

  // An error of this packet counts when nothing before it can fail any more.
  task automatic fail(input logic [3:0] code);
    error_code <= code;
    error_info <= header;
    state <= BAD;
  endtask

  always_ff @(posedge clk) begin
    open <= 1'b0;
    open_ring <= 1'b0;
    close <= 1'b0;
    state_we <= 1'b0;
    lut_we <= 1'b0;
    fence_we <= 1'b0;
    flush <= 1'b0;
    error <= 1'b0;
    state_addr <= write_at[6:0];
    state_data <= word;
    lut_table <= lut_e'(as_lut.table_);
    lut_addr <= write_at[9:0];
    lut_data <= word;
    if (state_we) st[state_addr] <= state_data;
    timer <= timer + 32'd1;
    if (word_take && !in_list) ring_used <= state == HEADER ? 21'd1 : ring_used + 21'd1;

    case (state)
      IDLE: begin
        in_list <= 1'b0;
        timer <= '0;
        if (enable && ring_ok && available != '0 && !closing && !close && !halted) begin
          open <= 1'b1;
          open_ring <= 1'b1;
          state <= HEADER;
        end
      end
      HEADER: begin
        check <= '0;
        left_with_header <= stream_left;
        if (word_take) begin
          header <= word;
          timer <= '0;
          state <= CHECK;
        end
      end
      CHECK: begin
        check <= check + 2'd1;
        payload_left <= payload;
        write_at <= op == PKT_SET ? as_set.start : {2'b0, as_lut.start};
        if (check == 2'd3) state <= DECIDE;
      end
      DECIDE:
      if (op > PKT_CALL || (op == PKT_CALL && in_list && fits)) fail(ERR_OPCODE);
      else if (!fits) fail(ERR_PACKET);
      else
        case (op)
          PKT_NOP: state <= payload == '0 ? FINISH : SKIP;
          PKT_SET, PKT_LUT: if (range_ok) state <= WAIT_IDLE; else fail(ERR_PACKET);
          PKT_DRAW:
          if (!count_ok) fail(ERR_PACKET);
          else if (!draw_ok) fail(ERR_STATE);
          else state <= DRAW;
          PKT_CLEAR, PKT_LOAD, PKT_STORE: if (target_ok) state <= WAIT_IDLE; else fail(ERR_STATE);
          PKT_CALL: state <= CALL;
          default: state <= WAIT_IDLE;
        endcase
      SKIP:
      if (word_take) begin
        payload_left <= payload_left - 13'd1;
        if (payload_left == 13'd1) state <= FINISH;
      end
      WAIT_IDLE:  // for everything before this packet
      if (gpu_idle)
        case (op)
          PKT_SET, PKT_LUT: state <= WRITE;
          PKT_INVALIDATE: begin
            flush <= 1'b1;
            state <= FLUSH;
          end
          PKT_FENCE: if (writes_idle) state <= FENCE;
          default: state <= TILE;
        endcase
      WRITE:
      if (word_take) begin
        state_we <= op == PKT_SET;
        lut_we <= op == PKT_LUT;
        write_at <= write_at + 12'd1;
        payload_left <= payload_left - 13'd1;
        if (payload_left == 13'd1) state <= FINISH;
      end
      DRAW: if (draw_ready) state <= FINISH;
      TILE: state <= TILE_WAIT;
      TILE_WAIT: if (!tile_busy) state <= FINISH;
      FLUSH: if (!flush && !flushing) state <= FINISH;
      FENCE:
      if (word_take) begin
        fence_we <= 1'b1;
        fence_value <= word;
        fence_irq <= header[0];
        state <= FINISH;
      end
      CALL:
      if (word_take) begin
        list_addr <= word;
        list_count <= as_call.count;
        close <= 1'b1;
        state <= OPEN_LIST;
      end
      OPEN_LIST:  // when nothing of the ring is on its way any more
      if (!closing && !close) begin
        in_list <= 1'b1;
        open <= 1'b1;
        state <= list_count == '0 ? FINISH : HEADER;
      end
      FINISH:
      if (stream_left != '0) begin
        state <= HEADER;
        if (!in_list) head <= next_head;
      end else begin  // the ring's stream begins again where the list was called
        head <= next_head;
        state <= IDLE;
      end
      BAD:
      if (gpu_idle || error_code == ERR_TIMEOUT) begin
        error <= 1'b1;
        state <= HALT;
      end
      default: ;
    endcase

    if (timeout != '0 && timer >= timeout && state != IDLE && state != HALT && !(state == BAD && error_code == ERR_TIMEOUT)) fail(ERR_TIMEOUT);
    if (halted && state != IDLE) state <= HALT;
    if (rst) begin
      state <= IDLE;
      in_list <= 1'b0;
    end
    if (reset_head) head <= '0;
  end
endmodule
