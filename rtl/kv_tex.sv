// SPDX-License-Identifier: Apache-2.0
// Texture unit: coordinates and mip level of a pixel in, filtered texels out,
// in order. docs/SPEC.md, section 7.
//
//   scale/cube -> [pixels] -> footprint -> [requests] -> tags -> [beats] -> data -> filter -> [out]
//                                                       |                  ^
//                                                       v                  |
//                                                    [misses] -> memory -> decode -> [fill]
//
// The cache holds 512 decoded 4 x 4 blocks, direct mapped. Tags are split into
// four banks by the parity of the block position and the data into four banks
// by the parity of the texel position, so the four texels of a bilinear
// footprint come in one clock. A footprint that wraps around an odd size can
// need the same bank twice, then it takes two or four beats.
//
// A block is replaced in the tags when a beat passes there, but in the data
// memory only when that beat arrives behind the queue. Both see the beats in
// the same order, therefore a queued beat always finds its blocks.
module kv_tex
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic                    clk,
  input  logic                    rst,
  input  logic [127:0][31:0]      st,         // state words, constant while busy
  input  logic                    flush,      // forget all blocks
  output logic                    flushing,
  input  values_bus_t             values,
  input  logic                    in_valid,   // the caller counts the room: PIXELS
  input  slot_t                   in_slot,
  input  logic [4:0][26:0]        in_v,       // u, v, q
  input  logic signed [11:0]      in_lod,
  output logic                    taken,      // a pixel left the first queue
  output logic                    out_valid,
  input  logic                    out_ready,
  output logic [3:0][12:0]        out_t0,
  output logic [3:0][12:0]        out_t1,
  output logic                    count_texel,
  output logic                    count_miss,
  output logic                    req_valid,
  input  logic                    req_ready,
  output logic [35:0]             req_addr,   // 16 byte units
  output logic [1:0]              req_len,    // words - 1
  input  logic                    rsp_valid,  // always taken
  input  logic [127:0]            rsp_data
);
  shade_t shade;
  tex0_mode_t mode[2];
  tex0_size_t size[2];
  logic cube_on;
  assign shade = st[ST_SHADE];
  assign mode[0] = st[ST_TEX0_MODE];
  assign mode[1] = st[ST_TEX1_MODE];
  assign size[0] = st[ST_TEX0_SIZE];
  assign size[1] = st[ST_TEX1_SIZE];
  assign cube_on = mode[0].cube;

  //--------------------------------------------------------------------
  // Coordinates on a scale of 2^-24, CUBE_LAT clocks
  //--------------------------------------------------------------------
  typedef struct packed {
    logic [23:0] wrap;
    logic [24:0] limited;
  } coordinate_t;
  typedef struct packed {
    logic signed [11:0] lod;
    logic [2:0] face;
    logic [1:0][24:0] cube;
    coordinate_t [1:0] uv;
  } place2_t;

  logic signed [8:0] e_read[2], e1[2];
  logic signed [26:0] v1[2];
  coordinate_t uv5[2];
  always_ff @(posedge clk) begin
    e1 <= e_read;
    v1[0] <= in_v[0];
    v1[1] <= in_v[1];
  end
  for (genvar i = 0; i < 2; i++) begin : g_uv
    logic signed [50:0] q;
    kv_slots #(.W(9)) ram (
      .clk, .we(values.a_we && values.a_index == 4'(i)), .waddr(values.a_slot), .d(values.a.e), .raddr(in_slot), .q(e_read[i])
    );
    kv_scale #(.FRAC(24), .OUTW(24)) scale (.clk, .v(v1[i]), .e(e1[i]), .q);
    always_ff @(posedge clk) begin
      uv5[i].wrap <= q[23:0];
      uv5[i].limited <= q < 0 ? 25'd0 : q > 51'sd16777216 ? 25'h1000000 : q[24:0];
    end
  end
  place2_t made, first;
  logic made_valid;
  kv_cube cube (
    .clk, .d({in_v[4][26:8], in_v[3][26:8], in_v[2][26:8]}), .face(made.face), .u(made.cube[0]), .v(made.cube[1])
  );
  kv_delay #(.W(12), .N(CUBE_LAT)) d_lod (.clk, .d(in_lod), .q(made.lod));
  kv_delay #(.W(98), .N(CUBE_LAT - 5)) d_uv (.clk, .d({uv5[1], uv5[0]}), .q(made.uv));
  kv_valid #(.N(CUBE_LAT)) d_valid (.clk, .rst, .d(in_valid), .q(made_valid));

  logic first_valid, first_ready, unused_ready0;
  kv_fifo #(.W($bits(place2_t)), .LOG2(7)) pixels (
    .clk, .rst, .in_valid(made_valid), .in_ready(unused_ready0), .in_data(made),
    .out_valid(first_valid), .out_ready(first_ready), .out_data(first)
  );

  //--------------------------------------------------------------------
  // One request per enabled texture: level, texels, block addresses
  //--------------------------------------------------------------------
  typedef struct packed {
    logic unit;
    logic last;                   // last request of the pixel
    format_e format;
    logic [1:0] split;            // [y, x] needs two beats
    logic [1:0][1:0][1:0] texel;  // [y, x][which] low position bits
    logic [1:0][1:0] odd;         // [y, x][which] block parity
    logic [1:0][1:0][6:0] index;   // [row][column]
    logic [1:0][1:0][36:0] addr;  // 8 byte units
    logic [1:0][7:0] weight;      // [y, x]
  } request_t;

  localparam int FOOT = 12;
  logic second, fire, unit0, last0;
  logic [4:0] foot_room;
  assign unit0 = !shade.tex0 || second;
  assign last0 = second || !shade.tex1 || !shade.tex0;
  assign fire = first_valid && foot_room != '0;
  assign first_ready = fire && last0;
  assign taken = first_ready;
  assign count_texel = fire;
  always_ff @(posedge clk)
    if (rst) second <= 1'b0;
    else if (fire) second <= !last0;

  // 1
  logic unit1, unit2, unit3;
  logic [24:0] c1[2], c2[2], c3[2];
  logic signed [13:0] lod1;
  logic [2:0] face1, face2, face3;
  // 2, 3
  logic [3:0] level2, level3;
  logic [12:0] n3[2], n6[2], n7[2];
  logic [23:0] offset3;
  logic signed [7:0] level_wide;
  assign level_wide = 8'(lod1 >>> 6);
  always_ff @(posedge clk) begin
    tex0_mode_t m;
    m = mode[unit0];
    unit1 <= unit0;
    c1[0] <= !unit0 && cube_on ? first.cube[0] : m.clamp_u ? first.uv[0].limited : {1'b0, first.uv[0].wrap};
    c1[1] <= !unit0 && cube_on ? first.cube[1] : m.clamp_v ? first.uv[1].limited : {1'b0, first.uv[1].wrap};
    face1 <= !unit0 && cube_on ? first.face : 3'd0;
    lod1 <= (!unit0 && cube_on ? -14'sd2048 : 14'(first.lod)) + 14'($signed({m.lod_bias, 3'b0})) + 14'sd32;

    level2 <= level_wide < 0 ? 4'd0 : level_wide > 8'($signed({1'b0, size[unit1].levels})) ? size[unit1].levels : level_wide[3:0];
    {unit2, face2} <= {unit1, face1};
    c2 <= c1;

    n3[0] <= at_least_one((13'(size[unit2].w) + 13'd1) >> level2);
    n3[1] <= at_least_one((13'(size[unit2].h) + 13'd1) >> level2);
    offset3 <= unit2 ? st[ST_TEX1_LEVEL+7'(level2)][23:0] : st[ST_TEX0_LEVEL+7'(level2)][23:0];
    {unit3, face3, level3} <= {unit2, face2, level2};
    c3 <= c2;
  end
  function automatic logic [12:0] at_least_one(logic [12:0] v);
    return v == '0 ? 13'd1 : v;
  endfunction

  // Texel positions with 8 fraction bits at 6, texels at 7.
  logic [11:0] t7[2][2];  // [axis][which]
  logic [7:0] w7[2];
  logic unit6;
  kv_delay #(.W(27), .N(3)) d_n (.clk, .d({unit3, n3[1], n3[0]}), .q({unit6, n6[1], n6[0]}));
  for (genvar a = 0; a < 2; a++) begin : g_axis
    logic signed [39:0] p6;
    logic [20:0] at;
    logic signed [21:0] shifted;
    logic signed [13:0] left, right, end_, n;
    logic hold;
    kv_mul #(.AW(26), .BW(14), .LAT(3)) m (.clk, .a({1'b0, c3[a]}), .b({1'b0, n3[a]}), .p(p6));
    assign at = p6[36:16];
    assign shifted = $signed({1'b0, at}) - 22'sd128;
    assign left = shifted[21:8];
    assign right = left + 14'sd1;
    assign n = {1'b0, n6[a]};
    assign end_ = n - 14'sd1;
    assign hold = a == 0 ? mode[unit6].clamp_u : mode[unit6].clamp_v;
    always_ff @(posedge clk) begin
      if (mode[unit6].nearest) begin
        t7[a][0] <= at[20:8] > end_[12:0] ? end_[11:0] : at[19:8];
        t7[a][1] <= at[20:8] > end_[12:0] ? end_[11:0] : at[19:8];
        w7[a] <= 8'd0;
      end else begin
        t7[a][0] <= left < 0 ? (hold ? 12'd0 : end_[11:0]) : left > end_ ? end_[11:0] : left[11:0];
        t7[a][1] <= right >= n ? (hold ? end_[11:0] : 12'd0) : right[11:0];
        w7[a] <= shifted[7:0];
      end
      n7[a] <= n6[a];
    end
  end

  // Start of the image at 5, rows of blocks at 10, blocks at 11, bytes at 12.
  logic [33:0] base4, base5, base10, base11;
  logic [26:0] face4;
  logic signed [23:0] row10[2];
  logic [21:0] block11[2][2];
  logic [9:0] bx10[2];
  logic [2:0] shift11;
  logic unit10;
  always_ff @(posedge clk) begin
    base4 <= 34'(unit3 ? st[ST_TEX1_BASE] : st[ST_TEX0_BASE]) + 34'(offset3);
    face4 <= (face3[0] ? 27'(st[ST_TEX0_FACE][23:0]) : '0) + (face3[1] ? {2'b0, st[ST_TEX0_FACE][23:0], 1'b0} : '0) +
        (face3[2] ? {1'b0, st[ST_TEX0_FACE][23:0], 2'b0} : '0);
    base5 <= base4 + 34'(face4);
    base11 <= base10;
    case (mode[unit10].format)
      FORMAT_RGBA8: shift11 <= 3'b100;
      FORMAT_BC1: shift11 <= 3'b001;
      default: shift11 <= 3'b010;
    endcase
    for (int r = 0; r < 2; r++) for (int c = 0; c < 2; c++) block11[r][c] <= row10[r][21:0] + 22'(bx10[c]);
  end
  kv_delay #(.W(34), .N(5)) d_base (.clk, .d(base5), .q(base10));
  kv_delay #(.W(20), .N(3)) d_bx (.clk, .d({t7[0][1][11:2], t7[0][0][11:2]}), .q({bx10[1], bx10[0]}));
  kv_delay #(.W(1), .N(10)) d_unit (.clk, .d(unit0), .q(unit10));
  for (genvar r = 0; r < 2; r++) begin : g_row
    kv_mul #(.AW(12), .BW(12), .LAT(3)) m (.clk, .a(12'(t7[1][r][11:2])), .b(12'((n7[0] + 13'd3) >> 2)), .p(row10[r]));
  end

  request_t made12, req;
  logic [6:0] hash4, hash7;
  logic made12_valid;
  logic [51:0] rest8;
  logic [1:0][1:0][36:0] addr12;
  logic unit12;
  assign made12.addr = addr12;
  assign made12.unit = unit12;
  // A row of 256 blocks fills every set once: pixels come in rows as wide as the
  // tile, and the next row must still find the blocks of this one.
  function automatic logic [6:0] set_of(logic [9:0] bx, logic [9:0] by, logic [6:0] hash);
    return {by[3:1] ^ bx[7:5], bx[4:1]} ^ hash;
  endfunction
  always_ff @(posedge clk) begin
    logic [1:0] split;
    hash4 <= 7'(7'(level3) * 7'd27) ^ {unit3, 6'b0};
    for (int a = 0; a < 2; a++)  // two texels or two blocks in one bank
      split[a] = t7[a][0] != t7[a][1] && (t7[a][0][0] == t7[a][1][0] ||
          (t7[a][0][11:2] != t7[a][1][11:2] && t7[a][0][2] == t7[a][1][2]));
    rest8 <= {split, t7[1][1][1:0], t7[1][0][1:0], t7[0][1][1:0], t7[0][0][1:0],
        t7[1][1][2], t7[1][0][2], t7[0][1][2], t7[0][0][2],
        set_of(t7[0][1][11:2], t7[1][1][11:2], hash7), set_of(t7[0][0][11:2], t7[1][1][11:2], hash7),
        set_of(t7[0][1][11:2], t7[1][0][11:2], hash7), set_of(t7[0][0][11:2], t7[1][0][11:2], hash7), 10'b0};
    for (int r = 0; r < 2; r++)
      for (int c = 0; c < 2; c++)
        addr12[r][c] <= {base11, 3'b0} + (shift11[2] ? {12'b0, block11[r][c], 3'b0} : shift11[1] ? {14'b0, block11[r][c], 1'b0} : {15'b0, block11[r][c]});
  end
  kv_delay #(.W(7), .N(3)) d_hash (.clk, .d(hash4), .q(hash7));
  kv_delay #(.W(42), .N(4)) d_rest (.clk, .d(rest8[51:10]), .q({made12.split, made12.texel, made12.odd, made12.index}));
  kv_delay #(.W(16), .N(5)) d_w (.clk, .d({w7[1], w7[0]}), .q(made12.weight));
  kv_delay #(.W(2), .N(FOOT)) d_last (.clk, .d({unit0, last0}), .q({unit12, made12.last}));
  assign made12.format = format_e'(mode[unit12].format);
  kv_valid #(.N(FOOT)) d_foot (.clk, .rst, .d(fire), .q(made12_valid));

  logic req_have, req_done, unused_ready1;
  kv_fifo #(.W($bits(request_t)), .LOG2(4)) requests (
    .clk, .rst, .in_valid(made12_valid), .in_ready(unused_ready1), .in_data(made12),
    .out_valid(req_have), .out_ready(req_done), .out_data(req)
  );
  always_ff @(posedge clk)
    if (rst) foot_room <= 5'd16;
    else foot_room <= foot_room - 5'(fire) + 5'(req_have && req_done);

  //--------------------------------------------------------------------
  // Tags. Banks are numbered [row parity][column parity].
  //--------------------------------------------------------------------
  typedef struct packed {
    logic have;
    logic [8:0] line;  // tag bank, set
    logic [1:0] sub;   // texel inside the bank's four: y[1], x[1]
  } fetch_t;
  typedef struct packed {
    logic [3:0] miss;
    logic [3:0][6:0] index;
    fetch_t [3:0] fetch;          // per data bank
    logic [1:0][1:0] parity;      // [y, x][which] texel parity
    logic [1:0][1:0] part;        // [y, x][which] texels in this beat
    logic [1:0][7:0] weight;
    logic unit;
    logic fin;                    // last beat of the request
    logic last;                   // and of the pixel
  } beat_t;

  logic [1:0] step;       // [y, x] second half
  logic [1:0][1:0] part;  // [y, x][which]
  logic fin, go1, go2;
  always_comb begin
    for (int a = 0; a < 2; a++) part[a] = !req.split[a] ? 2'b11 : step[a] ? 2'b10 : 2'b01;
    fin = (!req.split[0] || step[0]) && (!req.split[1] || step[1]);
  end
  assign req_done = req_have && go1 && fin;
  always_ff @(posedge clk)
    if (rst || req_done) step <= '0;
    else if (req_have && go1) step <= req.split[0] && !step[0] ? step | 2'b01 : 2'b10;

  // Which of the two rows or columns lies in the bank of a parity.
  function automatic logic [1:0] pick(logic [1:0] in_beat, logic [1:0] odd, logic parity);
    if (in_beat[0] && odd[0] == parity) return 2'b10;
    if (in_beat[1] && odd[1] == parity) return 2'b11;
    return 2'b00;
  endfunction
  beat_t b0, b1, b2;
  logic [3:0] need0, need1;
  logic [3:0][38:0] tag0, tag1, tag2;
  always_comb begin
    b0 = '0;
    need0 = '0;
    tag0 = '0;
    for (int k = 0; k < 4; k++) begin
      logic [1:0] r, c, ty, tx;
      r = pick(part[1], req.odd[1], k[1]);
      c = pick(part[0], req.odd[0], k[0]);
      need0[k] = r[1] && c[1];
      tag0[k] = {req.format, req.addr[r[0]][c[0]]};
      b0.index[k] = req.index[r[0]][c[0]];
      ty = pick(part[1], {req.texel[1][1][0], req.texel[1][0][0]}, k[1]);
      tx = pick(part[0], {req.texel[0][1][0], req.texel[0][0][0]}, k[0]);
      b0.fetch[k].have = ty[1] && tx[1];
      b0.fetch[k].line = {req.odd[1][ty[0]], req.odd[0][tx[0]], req.index[ty[0]][tx[0]]};
      b0.fetch[k].sub = {req.texel[1][ty[0]][1], req.texel[0][tx[0]][1]};
    end
    for (int a = 0; a < 2; a++) b0.parity[a] = {req.texel[a][1][0], req.texel[a][0][0]};
    b0.part = part;
    b0.weight = req.weight;
    b0.unit = req.unit;
    b0.fin = fin;
    b0.last = fin && req.last;
  end

  logic v1_, v2_;
  logic [3:0] miss1, left2;
  logic [6:0] sweep;
  for (genvar k = 0; k < 4; k++) begin : g_tag
    (* ram_style = "distributed" *) logic [39:0] tags[128];
    logic [39:0] found;
    assign found = tags[b1.index[k]];
    assign miss1[k] = need1[k] && found != {1'b1, tag1[k]};
    always_ff @(posedge clk)
      if (flushing) tags[sweep] <= '0;
      else if (v1_ && go2 && miss1[k]) tags[b1.index[k]] <= {1'b1, tag1[k]};
  end
  always_ff @(posedge clk)
    if (rst || flush) begin
      flushing <= 1'b1;
      sweep <= '0;
    end else if (flushing) begin
      sweep <= sweep + 7'd1;
      flushing <= sweep != 7'd127;
    end

  // Misses leave one per clock, the beat with the last of them.
  logic miss_ready, beat_room, send_miss, send_beat;
  logic [1:0] miss_bank;
  always_comb begin
    miss_bank = 2'd0;
    for (int k = 3; k >= 0; k--) if (left2[k]) miss_bank = 2'(k);
  end
  assign send_miss = v2_ && left2 != '0 && miss_ready;
  assign send_beat = v2_ && beat_room && (left2 == '0 || (send_miss && (left2 & (left2 - 4'd1)) == '0));
  assign go2 = !v2_ || send_beat;
  assign go1 = !v1_ || go2;
  assign count_miss = send_miss;
  always_ff @(posedge clk) begin
    if (go1) begin
      b1 <= b0;
      need1 <= need0;
      tag1 <= tag0;
    end
    if (go2) begin
      b2 <= b1;
      b2.miss <= miss1;
      tag2 <= tag1;
      left2 <= miss1;
    end else if (send_miss) left2 <= left2 & (left2 - 4'd1);
    if (rst) {v1_, v2_} <= '0;
    else begin
      if (go1) v1_ <= req_have;
      if (go2) v2_ <= v1_;
    end
  end
  // A last miss that leaves without its beat must not leave again: handled by
  // left2, the beat then follows alone.

  beat_t head;
  logic head_valid, head_ready;
  logic [8:0] beats;
  assign beat_room = beats < 9'd250;
  kv_bfifo #(.W($bits(beat_t)), .LOG2(8)) queue (
    .clk, .rst, .in_valid(send_beat), .in_data(b2), .out_valid(head_valid), .out_ready(head_ready), .out_data(head)
  );
  always_ff @(posedge clk)
    if (rst) beats <= '0;
    else beats <= beats + 9'(send_beat) - 9'(head_valid && head_ready);

  //--------------------------------------------------------------------
  // Blocks from memory
  //--------------------------------------------------------------------
  logic want, want_ready, info_ready, raw_valid, raw_ready, info_valid, info_done;
  format_e want_format, info_format;
  logic [36:0] want_addr;
  logic info_half, unused_ready2;
  logic [127:0] raw;
  logic [6:0] raw_used;  // words in the queue or on their way
  kv_fifo #(.W(39), .LOG2(3)) misses (
    .clk, .rst, .in_valid(send_miss), .in_ready(miss_ready), .in_data(tag2[miss_bank]),
    .out_valid(want), .out_ready(want_ready), .out_data({want_format, want_addr})
  );
  assign req_valid = want && info_ready && raw_used <= 7'd60;
  assign req_addr = want_addr[36:1];
  assign req_len = want_format == FORMAT_RGBA8 ? 2'd3 : 2'd0;
  assign want_ready = req_ready && req_valid;
  kv_fifo #(.W(3), .LOG2(6)) infos (
    .clk, .rst, .in_valid(want && want_ready), .in_ready(info_ready), .in_data({want_format, want_addr[0]}),
    .out_valid(info_valid), .out_ready(info_done), .out_data({info_format, info_half})
  );
  kv_fifo #(.W(128), .LOG2(6)) raws (
    .clk, .rst, .in_valid(rsp_valid), .in_ready(unused_ready2), .in_data(rsp_data),
    .out_valid(raw_valid), .out_ready(raw_ready), .out_data(raw)
  );
  always_ff @(posedge clk)
    if (rst) raw_used <= '0;
    else raw_used <= raw_used + (want_ready ? 7'(req_len) + 7'd1 : 7'd0) - 7'(raw_valid && raw_ready);

  // Four words of RGBA8 or one compressed block, then the decoder.
  logic [511:0] joined, joined_late, decoded, fill_in, fill;
  logic [1:0] word;
  logic whole, whole_late, fill_valid, fill_ready, unused_ready3;
  format_e joined_format, format_late;
  logic [4:0] fill_used;
  assign raw_ready = raw_valid && info_valid && (fill_used < 5'd16 || word != 2'd0);
  assign info_done = raw_ready && (info_format != FORMAT_RGBA8 || word == 2'd3);
  always_ff @(posedge clk) begin
    if (raw_ready) begin
      if (info_format == FORMAT_RGBA8) joined[128*word+:128] <= raw;
      else joined[127:0] <= info_half && info_format == FORMAT_BC1 ? {64'b0, raw[127:64]} : raw;
      joined_format <= info_format;
    end
    if (rst) begin
      word <= '0;
      whole <= 1'b0;
      fill_used <= '0;
    end else begin
      if (raw_ready) word <= info_done ? 2'd0 : word + 2'd1;
      whole <= info_done;
      fill_used <= fill_used + 5'(raw_ready && word == 2'd0) - 5'(fill_valid && fill_ready);
    end
  end
  kv_bcdec bcdec (.clk, .format(joined_format), .block(joined[127:0]), .rgba(decoded));
  kv_delay #(.W(514), .N(BCDEC_LAT)) d_joined (.clk, .d({joined_format, joined}), .q({format_late, joined_late}));
  kv_valid #(.N(BCDEC_LAT)) d_whole (.clk, .rst, .d(whole), .q(whole_late));
  assign fill_in = format_late == FORMAT_RGBA8 ? joined_late : decoded;
  kv_fifo #(.W(512), .LOG2(4)) fills (
    .clk, .rst, .in_valid(whole_late), .in_ready(unused_ready3), .in_data(fill_in),
    .out_valid(fill_valid), .out_ready(fill_ready), .out_data(fill)
  );

  //--------------------------------------------------------------------
  // Data
  //--------------------------------------------------------------------
  logic [3:0] filled, missing;
  logic [1:0] fill_bank;
  logic read;
  logic [5:0] out_used;
  assign missing = head.miss & ~filled;
  always_comb begin
    fill_bank = 2'd0;
    for (int k = 3; k >= 0; k--) if (missing[k]) fill_bank = 2'(k);
  end
  assign fill_ready = head_valid && missing != '0;
  assign read = head_valid && missing == '0 && (!head.last || out_used < 6'd32);
  assign head_ready = read;
  always_ff @(posedge clk)
    if (rst || read) filled <= '0;
    else if (fill_ready && fill_valid) filled <= filled | (4'b1 << fill_bank);

  logic [3:0][31:0] word3;
  for (genvar k = 0; k < 4; k++) begin : g_data
    localparam int PX = k % 2;
    localparam int PY = k / 2;
    (* ram_style = "block" *) logic [127:0] mem[512];
    logic [127:0] r1, r2;
    logic [1:0] s1, s2;
    always_ff @(posedge clk) begin
      if (fill_ready && fill_valid)
        mem[{fill_bank, head.index[fill_bank]}] <= {fill[32*(4*(PY+2)+PX+2)+:32], fill[32*(4*(PY+2)+PX)+:32], fill[32*(4*PY+PX+2)+:32], fill[32*(4*PY+PX)+:32]};
      r1 <= mem[head.fetch[k].line];
      r2 <= r1;
      s1 <= head.fetch[k].sub;
      s2 <= s1;
      word3[k] <= r2[32*s2+:32];
    end
  end

  typedef struct packed {
    logic [1:0][1:0] parity;
    logic [1:0][1:0] part;
    logic [1:0][7:0] weight;
    logic unit;
    logic fin;
    logic last;
  } note_t;
  note_t n0, n3_;
  logic read3, ready4, ready10, unit10_, last10;
  logic unit4, last4;
  logic [1:0][7:0] weight4;
  logic [3:0][31:0] t4;
  logic [3:0][12:0] q10, hold0;
  assign n0 = {head.parity, head.part, head.weight, head.unit, head.fin, head.last};
  kv_delay #(.W($bits(note_t)), .N(3)) d_note (.clk, .d(n0), .q(n3_));
  kv_valid #(.N(3)) d_read (.clk, .rst, .d(read), .q(read3));
  always_ff @(posedge clk) begin
    if (read3)
      for (int r = 0; r < 2; r++)
        for (int c = 0; c < 2; c++)
          if (n3_.part[1][r] && n3_.part[0][c]) t4[2*r+c] <= word3[{n3_.parity[1][r], n3_.parity[0][c]}];
    weight4 <= n3_.weight;
    unit4 <= n3_.unit;
    last4 <= n3_.last;
    if (rst) ready4 <= 1'b0;
    else ready4 <= read3 && n3_.fin;
  end
  kv_texfilter filter (.clk, .t(t4), .wu(weight4[0]), .wv(weight4[1]), .q(q10));
  kv_delay #(.W(2), .N(TEXFILTER_LAT)) d_f (.clk, .d({unit4, last4}), .q({unit10_, last10}));
  kv_valid #(.N(TEXFILTER_LAT)) d_fv (.clk, .rst, .d(ready4), .q(ready10));

  localparam logic [3:0][12:0] WHITE = {4{13'd4096}};
  logic [103:0] result;
  logic unused_ready4;
  always_ff @(posedge clk) if (ready10 && !unit10_) hold0 <= q10;
  assign result = unit10_ ? {q10, shade.tex0 ? hold0 : WHITE} : {WHITE, q10};
  kv_fifo #(.W(104), .LOG2(5)) results (
    .clk, .rst, .in_valid(ready10 && last10), .in_ready(unused_ready4), .in_data(result),
    .out_valid, .out_ready, .out_data({out_t1, out_t0})
  );
  always_ff @(posedge clk)
    if (rst) out_used <= '0;
    else out_used <= out_used + 6'(read && head.last) - 6'(out_valid && out_ready);
endmodule
