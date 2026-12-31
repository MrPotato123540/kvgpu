// SPDX-License-Identifier: Apache-2.0
// Finds the pixels of a triangle. The walker tests eight neighbouring pixels
// per clock with the edge functions, row by row, and leaves a row behind the
// last covered span. An emitter per pixel pipeline turns the spans into one
// pixel per clock with its depth and edge values. A mark with `last` follows
// each triangle in every pipeline. Of two pipelines the first owns the columns
// 0, 1, 4, 5, ... and the second the others, like the banks of the tile memory.
module kv_raster
  import kv_types_pkg::*;
#(
  parameter int PIPES = 1
) (
  input  logic              clk,
  input  logic              rst,
  input  logic              tri_valid,
  output logic              tri_ready,
  input  edges_t            edges,
  input  slot_t             tri_slot,
  output logic   [PIPES-1:0]            out_valid,
  input  logic   [PIPES-1:0]            out_ready,
  output pixel_t [PIPES-1:0]            out,
  output logic   [PIPES-1:0][2:0][42:0] out_e,     // edge functions, not negative
  output logic              walking
);
  // The low 8 bits of an edge function are the same for all pixels. The sign
  // test works on the upper 36 bits, lowered by one where the edge is open
  // and the low bits are zero.
  typedef logic signed [35:0] edge_t;
  typedef logic signed [20:0] slope_t;

  logic [2:0] lower;
  always_comb for (int i = 0; i < 3; i++) lower[i] = edges.open[i] && edges.e[i][7:0] == 8'd0;

  //--------------------------------------------------------------------
  // Walker
  //--------------------------------------------------------------------
  typedef enum logic [1:0] {IDLE, PREPARE, WALK, FINISH} walk_e;
  walk_e walk;
  edges_t t;
  slot_t slot;
  edge_t row_e[3], cur_e[3];
  logic [55:0] row_z, cur_z;
  edge_t step[3][8];  // -k dy
  logic [6:0] sx;
  logic [8:0] y;
  logic seen;
  logic [7:0] mask;
  logic row_end, tri_end;
  span_t span;
  logic span_valid, span_ready;

  function automatic edge_t wide(logic [20:0] v);
    return edge_t'(slope_t'(v));
  endfunction

  always_comb begin
    for (int k = 0; k < 8; k++) begin
      logic [9:0] x;
      logic outside;
      x = {sx, 3'(k)};
      outside = 1'b0;
      for (int i = 0; i < 3; i++) begin
        edge_t v;
        v = cur_e[i] + step[i][k];
        outside |= v[35];
      end
      mask[k] = !outside && x >= t.x0 && x < t.x1;
    end
  end
  assign row_end = sx == 7'((t.x1 - 10'd1) >> 3) || (seen && mask == 8'd0);
  assign tri_end = row_end && y == t.y1 - 9'd1;

  assign tri_ready = walk == IDLE;
  assign walking = walk != IDLE;
  assign span_valid = (walk == WALK && mask != 8'd0) || walk == FINISH;
  assign span.last = walk == FINISH;
  assign span.slot = slot;
  assign span.sx = sx;
  assign span.y = y;
  assign span.mask = mask;
  assign span.e = {cur_e[2], cur_e[1], cur_e[0]};
  assign span.z = cur_z;

  always_ff @(posedge clk) begin
    case (walk)
      IDLE: begin
        t <= edges;
        slot <= tri_slot;
        for (int i = 0; i < 3; i++) begin
          row_e[i] <= edge_t'(edges.e[i][43:8]) - 36'(lower[i]);
          cur_e[i] <= edge_t'(edges.e[i][43:8]) - 36'(lower[i]);
        end
        row_z <= edges.z;
        cur_z <= edges.z;
        sx <= edges.x0[9:3];
        y <= edges.y0;
        seen <= 1'b0;
      end
      PREPARE: for (int i = 0; i < 3; i++) for (int k = 0; k < 8; k++) step[i][k] <= -(wide(t.dy[i]) * 36'(k));
      WALK:
      if (mask == 8'd0 || span_ready) begin
        if (row_end) begin
          for (int i = 0; i < 3; i++) begin
            row_e[i] <= row_e[i] + wide(t.dx[i]);
            cur_e[i] <= row_e[i] + wide(t.dx[i]);
          end
          row_z <= row_z + t.zy;
          cur_z <= row_z + t.zy;
          sx <= t.x0[9:3];
          y <= y + 9'd1;
          seen <= 1'b0;
        end else begin
          for (int i = 0; i < 3; i++) cur_e[i] <= cur_e[i] - (wide(t.dy[i]) <<< 3);
          cur_z <= cur_z + {t.zx[52:0], 3'b0};
          sx <= sx + 7'd1;
          seen <= seen || mask != 8'd0;
        end
      end
      default: ;
    endcase
    if (rst) walk <= IDLE;
    else
      case (walk)
        IDLE: if (tri_valid) walk <= PREPARE;
        PREPARE: walk <= WALK;
        WALK: if (tri_end && (mask == 8'd0 || span_ready)) walk <= FINISH;
        default: if (span_ready) walk <= IDLE;
      endcase
  end

  //--------------------------------------------------------------------
  // Emitters
  //--------------------------------------------------------------------
  logic [PIPES-1:0] ready;
  assign span_ready = &ready;
  for (genvar p = 0; p < PIPES; p++) begin : g_pipe
    localparam logic [7:0] OWN = PIPES == 1 ? 8'hff : p == 0 ? 8'h33 : 8'hcc;
    span_t part;
    always_comb begin
      part = span;
      part.mask = span.mask & OWN;
    end
    kv_emit emitter (
      .clk, .rst, .tri_enter(tri_valid && tri_ready), .edges, .lower, .tri_slot,
      .in_valid(span_valid && span_ready && (part.last || part.mask != 8'd0)), .in_ready(ready[p]), .in(part),
      .out_valid(out_valid[p]), .out_ready(out_ready[p]), .out(out[p]), .out_e(out_e[p])
    );
  end
endmodule
