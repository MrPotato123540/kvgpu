// SPDX-License-Identifier: Apache-2.0
// Clips a triangle against the six planes one after the other
// (Sutherland-Hodgman). docs/SPEC.md, section 4. Corners are places in the
// vertex memories, new ones go to places 32 and up. One triangle at a time:
// few triangles cross the near plane or leave the guard band.
module kv_clip
  import kv_types_pkg::*, kv_fp_pkg::*;
(
  input  logic              clk,
  input  logic              rst,
  input  logic              const_we,
  input  logic [6:0]        const_addr,
  input  logic [31:0]       const_data,
  input  logic              in_valid,    // held until in_ready
  output logic              in_ready,    // done, all corners given back
  input  vertex_t [2:0]     in_corner,
  // clip coordinates x y z w, the same clock
  output vertex_t           inner,
  output vertex_t           outer,
  input  logic [3:0][31:0]  inner_clip,
  input  logic [3:0][31:0]  outer_clip,
  // attributes, 2 clocks later
  output logic [3:0]        read_index,
  input  logic [31:0]       inner_data,
  input  logic [31:0]       outer_data,
  // new corners
  output logic              out_we,
  output logic [7:0]        out_addr,
  output logic [31:0]       out_data,
  output logic              clip_we,
  output logic [1:0]        clip_index,
  output logic [3:0]        clip_entry,
  output logic [31:0]       clip_data,
  output logic              xy_we,
  output logic              xy_index,
  output logic [3:0]        xy_entry,
  output logic [19:0]       xy_data,
  // triangles
  output logic              fan_valid,
  input  logic              fan_ready,
  output vertex_t [2:0]     fan_corner,
  input  logic              fans_done    // setup has read all corners
);
  typedef enum logic [2:0] {IDLE, DISTANCE, SETTLE, WALK, CREATE, NEXT, FAN, DRAIN} state_e;
  state_e state;
  vertex_t list[12], next_list[12];
  logic [3:0] n, next_n, i, made;
  logic [2:0] plane, settle;
  f32_t distance[12];

  // Distances of all corners to the plane, one per clock.
  logic [3:0] following;
  assign following = i + 4'd1 == n ? 4'd0 : i + 4'd1;
  logic p_out, q_out;
  assign p_out = distance[i][31];
  assign q_out = distance[following][31];
  vertex_t new_inner, new_outer;
  f32_t inner_distance, outer_distance;
  assign inner = state == DISTANCE ? list[i] : new_inner;
  assign outer = new_outer;
  f32_t add_a, add_b, add_q, part;
  logic [3:0] at8;
  logic valid8;
  assign part = plane[2:1] == 2'd0 ? inner_clip[2] : plane[2:1] == 2'd1 ? inner_clip[0] : inner_clip[1];
  kv_fp_add adder (.clk, .a(add_a), .b(add_b), .q(add_q));
  kv_valid #(.N(1 + ADD_LAT)) d_v (.clk, .rst, .d(state == DISTANCE), .q(valid8));
  kv_delay #(.W(4), .N(1 + ADD_LAT)) d_at (.clk, .d(i), .q(at8));
  always_ff @(posedge clk) begin
    add_a <= plane[2:1] == 2'd0 ? inner_clip[3] : fp_scale2(inner_clip[3], 8'sd1);
    add_b <= plane[0] ? fp_negate(part) : part;
    if (valid8) distance[at8] <= add_q;
  end

  // The program for a new corner
  logic start, ready, done;
  logic [4:0] load_index, load1, out_index, put_index, xy_index5;
  f32_t load_a, load_b, clip_a1, clip_b1, clip_a2, clip_b2;
  logic other2;
  kv_prog_lerp #(.TAG(4)) program_ (
    .clk, .rst, .ready, .start, .start_tag(made), .const_we, .const_addr, .const_data,
    .load(), .load_index, .load_tag(), .load_a, .load_b, .out_we, .out_index, .out_data, .out_tag(out_addr[7:4]),
    .put_we(clip_we), .put_index, .put_data(clip_data), .put_tag(clip_entry),
    .xy_we, .xy_index(xy_index5), .xy_data, .xy_tag(xy_entry), .done, .done_tag()
  );
  assign read_index = load_index[3:0];
  assign out_addr[3:0] = out_index[3:0];
  assign clip_index = put_index[1:0];
  assign xy_index = xy_index5[0];
  always_ff @(posedge clk) begin
    load1 <= load_index;
    clip_a1 <= inner_clip[load_index[1:0]];
    clip_b1 <= outer_clip[load_index[1:0]];
    clip_a2 <= load1[2] ? inner_distance : clip_a1;
    clip_b2 <= load1[2] ? outer_distance : clip_b1;
    other2 <= load1[4];
  end
  assign load_a = other2 ? clip_a2 : inner_data;
  assign load_b = other2 ? clip_b2 : outer_data;

  logic started;
  assign start = state == CREATE && !started;
  assign fan_valid = state == FAN;
  assign fan_corner = {list[i], list[i-4'd1], list[0]};
  assign in_ready = state == DRAIN && fans_done;
  always_ff @(posedge clk) begin
    case (state)
      IDLE: begin
        for (int k = 0; k < 3; k++) list[k] <= in_corner[k];
        n <= 4'd3;
        plane <= '0;
        i <= '0;
        made <= '0;
        if (in_valid) state <= DISTANCE;
      end
      DISTANCE: begin
        settle <= '0;
        i <= following;
        if (following == '0) state <= SETTLE;
      end
      SETTLE: begin
        settle <= settle + 3'd1;
        next_n <= '0;
        if (settle == 3'd7) state <= WALK;
      end
      WALK: begin  // corner i, then the new one between it and its follower
        if (!p_out) begin
          next_list[next_n] <= list[i];
          next_n <= next_n + 4'd1;
        end
        new_inner <= p_out ? list[following] : list[i];
        new_outer <= p_out ? list[i] : list[following];
        inner_distance <= p_out ? distance[following] : distance[i];
        outer_distance <= p_out ? distance[i] : distance[following];
        started <= 1'b0;
        if (p_out != q_out) state <= CREATE;
        else if (following == '0) state <= NEXT;
        i <= following;
      end
      CREATE: begin
        if (ready) started <= 1'b1;
        if (done) begin
          next_list[next_n] <= {2'b10, made};
          next_n <= next_n + 4'd1;
          made <= made + 4'd1;
          state <= i == '0 ? NEXT : WALK;
        end
      end
      NEXT: begin
        list <= next_list;
        n <= next_n;
        plane <= plane + 3'd1;
        i <= plane == 3'd5 ? 4'd2 : 4'd0;
        state <= next_n < 4'd3 ? DRAIN : plane == 3'd5 ? FAN : DISTANCE;
      end
      FAN:
      if (fan_ready) begin
        i <= i + 4'd1;
        if (i + 4'd1 == n) state <= DRAIN;
      end
      default: if (fans_done) state <= IDLE;
    endcase
    if (rst) state <= IDLE;
  end
endmodule
