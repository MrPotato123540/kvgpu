// SPDX-License-Identifier: Apache-2.0
// Fetches, transforms and stores vertices. A request names the vertex and its
// place in the vertex cache; `finished` says that the place can be read.
module kv_vertex
  import kv_types_pkg::*, kvgpu_pkg::*, kv_fp_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,
  input  logic               const_we,
  input  logic [6:0]         const_addr,
  input  logic [31:0]        const_data,
  input  logic               in_valid,
  output logic               in_ready,
  input  logic [15:0]        in_index,
  input  logic [4:0]         in_entry,
  output logic               req_valid,
  input  logic               req_ready,
  output logic [35:0]        req_addr,   // 4 words of 16 bytes
  input  logic               rsp_valid,
  input  logic [127:0]       rsp_data,
  // results
  output logic               out_we,     // attributes, depth, 1/w
  output logic [8:0]         out_addr,
  output logic [31:0]        out_data,
  output logic               clip_we,    // clip coordinates
  output logic [1:0]         clip_index,
  output logic [4:0]         clip_entry,
  output logic [31:0]        clip_data,
  output logic               xy_we,
  output logic               xy_index,
  output logic [4:0]         xy_entry,
  output logic [19:0]        xy_data,
  output logic [5:0]         side_we,    // distance to a clip plane negative
  output logic [5:0]         side,
  output logic [5:0][4:0]    side_entry,
  output logic               finished,
  output logic [4:0]         finished_entry,
  output logic               idle
);
  shade_t shade;
  assign shade = st[ST_SHADE];

  //--------------------------------------------------------------------
  // Memory: 64 bytes from the 8 byte unit in which the vertex begins
  //--------------------------------------------------------------------
  logic want, info_ready, info_valid, info_done;
  logic [15:0] want_index;
  logic [4:0] want_entry, info_entry;
  logic info_half;
  logic [36:0] addr8;
  logic [4:0] fetching;  // vertices requested and not loaded
  logic go;
  kv_fifo #(.W(21), .LOG2(4)) wanted (
    .clk, .rst, .in_valid, .in_ready, .in_data({in_index, in_entry}),
    .out_valid(want), .out_ready(go), .out_data({want_index, want_entry})
  );
  assign addr8 = {2'b0, st[ST_VERTEX_BASE], 3'b0} + {18'b0, want_index, 3'b0} + {21'b0, want_index};
  assign req_addr = addr8[36:1];
  assign req_valid = want && info_ready && fetching < 5'd16;
  assign go = req_valid && req_ready;
  kv_fifo #(.W(6), .LOG2(4)) infos (
    .clk, .rst, .in_valid(go), .in_ready(info_ready), .in_data({want_entry, addr8[0]}),
    .out_valid(info_valid), .out_ready(info_done), .out_data({info_entry, info_half})
  );
  (* ram_style = "distributed" *) logic [127:0] beats[64];
  logic [6:0] beat_wr;
  logic [3:0] vertex_rd;
  logic [4:0] whole;  // vertices with all their words here
  always_ff @(posedge clk) begin
    if (rsp_valid) beats[beat_wr[5:0]] <= rsp_data;
    if (rst) begin
      beat_wr <= '0;
      vertex_rd <= '0;
      fetching <= '0;
      whole <= '0;
    end else begin
      if (rsp_valid) beat_wr <= beat_wr + 7'd1;
      if (info_done) vertex_rd <= vertex_rd + 4'd1;
      fetching <= fetching + 5'(go) - 5'(info_done);
      whole <= whole + 5'(rsp_valid && beat_wr[1:0] == 2'd3) - 5'(info_done);
    end
  end

  //--------------------------------------------------------------------
  // Loader: words 0..13 and a one into an input bank of the program
  //--------------------------------------------------------------------
  logic [3:0] word;
  logic [1:0] fill_bank, start_bank;
  logic [2:0] banks;    // loaded or in use
  logic [2:0] waiting;  // loaded, not started
  logic loading, in_we, in_done, ready, start;
  logic [5:0] in_addr;
  logic [31:0] in_data;
  logic [4:0] at;       // word inside the 64 bytes
  logic [4:0] start_entry, entries[4];
  assign loading = info_valid && whole != '0 && banks < 3'd4;
  assign info_done = loading && word == 4'd14;
  assign at = 5'(word) + (info_half ? 5'd2 : 5'd0);
  assign start = waiting != '0;
  assign start_entry = entries[start_bank];
  always_ff @(posedge clk) begin
    in_we <= loading;
    in_addr <= {fill_bank, word == 4'd14 ? 4'd15 : word};
    in_data <= word == 4'd14 ? FP_ONE : beats[{vertex_rd, at[3:2]}][32*at[1:0]+:32];
    if (info_done) entries[fill_bank] <= info_entry;
    if (rst) begin
      word <= '0;
      fill_bank <= '0;
      start_bank <= '0;
      banks <= '0;
      waiting <= '0;
    end else begin
      if (loading) word <= info_done ? 4'd0 : word + 4'd1;
      if (info_done) fill_bank <= fill_bank + 2'd1;
      if (start && ready) start_bank <= start_bank + 2'd1;
      banks <= banks + 3'(info_done) - 3'(in_done);
      waiting <= waiting + 3'(info_done) - 3'(start && ready);
    end
  end

  logic [4:0] out_index, put_index, xy_index5, out_tag;
  logic [5:0][31:0] side_data;
  kv_prog_vertex #(.TAG(5)) program_ (
    .clk, .rst, .ready, .start, .start_tag(start_entry), .const_we, .const_addr, .const_data,
    .sky(shade.mode == MODE_SKY), .start_bank, .in_we, .in_addr, .in_data, .in_done,
    .out_we, .out_index, .out_data, .out_tag,
    .put_we(clip_we), .put_index, .put_data(clip_data), .put_tag(clip_entry),
    .side0_we(side_we[0]), .side0_index(), .side0_data(side_data[0]), .side0_tag(side_entry[0]),
    .side1_we(side_we[1]), .side1_index(), .side1_data(side_data[1]), .side1_tag(side_entry[1]),
    .side2_we(side_we[2]), .side2_index(), .side2_data(side_data[2]), .side2_tag(side_entry[2]),
    .side3_we(side_we[3]), .side3_index(), .side3_data(side_data[3]), .side3_tag(side_entry[3]),
    .side4_we(side_we[4]), .side4_index(), .side4_data(side_data[4]), .side4_tag(side_entry[4]),
    .side5_we(side_we[5]), .side5_index(), .side5_data(side_data[5]), .side5_tag(side_entry[5]),
    .xy_we, .xy_index(xy_index5), .xy_data, .xy_tag(xy_entry),
    .done(finished), .done_tag(finished_entry)
  );
  always_comb for (int i = 0; i < 6; i++) side[i] = side_data[i][31];
  assign out_addr = {out_tag, out_index[3:0]};
  assign clip_index = put_index[1:0];
  assign xy_index = xy_index5[0];
  assign idle = !want && fetching == '0 && banks == '0;
endmodule
