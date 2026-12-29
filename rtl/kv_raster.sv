// Finds the pixels of a triangle. The walker tests eight neighbouring pixels
// per clock with the edge functions, row by row, and leaves a row behind the
// last covered span. The emitter turns the spans into one pixel per clock with
// its depth and edge values. A mark with `last` follows each triangle.
module kv_raster
  import kv_types_pkg::*;
(
  input  logic              clk,
  input  logic              rst,
  input  logic              tri_valid,
  output logic              tri_ready,
  input  edges_t            edges,
  input  slot_t             tri_slot,
  output logic              out_valid,
  input  logic              out_ready,
  output pixel_t            out,
  output logic [2:0][42:0]  out_e,     // edge functions, not negative
  output logic              walking
);
  // The low 8 bits of an edge function are the same for all pixels. The sign
  // test works on the upper 36 bits, lowered by one where the edge is open
  // and the low bits are zero.
  typedef logic signed [35:0] edge_t;
  typedef logic signed [20:0] slope_t;
  typedef struct packed {
    logic last;
    slot_t slot;
    logic [6:0] sx;
    logic [8:0] y;
    logic [7:0] mask;
    logic [2:0][35:0] e;
    logic [55:0] z;
  } span_t;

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
  // Emitter
  //--------------------------------------------------------------------
  span_t head;
  logic head_valid, head_done, emit;
  logic [4:0] waiting;
  kv_fifo #(.W($bits(span_t)), .LOG2(4)) fifo (
    .clk, .rst, .in_valid(span_valid), .in_ready(span_ready), .in_data(span),
    .out_valid(head_valid), .out_ready(head_done), .out_data(head)
  );
  logic [7:0] taken, left, pick;
  logic [2:0] k;
  assign left = head.mask & ~taken;
  assign pick = left & (~left + 8'd1);
  always_comb begin
    k = '0;
    for (int i = 0; i < 8; i++) if (pick[i]) k |= 3'(i);
  end
  assign emit = head_valid && waiting < 5'd12;
  assign head_done = emit && (head.last || (left & ~pick) == 8'd0);
  always_ff @(posedge clk)
    if (rst) taken <= '0;
    else if (emit) taken <= head_done ? '0 : taken | pick;

  // Values of the pixel's triangle, then value + k * slope in two additions.
  typedef struct packed {
    logic [2:0] lower;
    logic [2:0][7:0] low;
    logic [2:0][20:0] dy;
    logic [55:0] zx;
  } fixed_t;
  fixed_t fixed_in, fixed_q, f1, f2, f3;
  assign fixed_in = {lower, edges.e[2][7:0], edges.e[1][7:0], edges.e[0][7:0], edges.dy, edges.zx};
  kv_slots #(.W($bits(fixed_t))) slots (
    .clk, .we(tri_valid && tri_ready), .waddr(tri_slot), .d(fixed_in), .raddr(head.slot), .q(fixed_q)
  );
  pixel_t p1, p2, p3;
  logic v1, v2, v3;
  logic [2:0] k1;
  edge_t e1[3], ea2[3], eb2[3], e3[3];
  logic [55:0] z1, za2, zb2, z3;
  always_ff @(posedge clk) begin
    p1 <= {head.last, head.slot, head.sx, k, head.y, 24'd0};
    k1 <= k;
    f1 <= fixed_q;
    for (int i = 0; i < 3; i++) e1[i] <= head.e[i];
    z1 <= head.z;

    p2 <= p1;
    f2 <= f1;
    for (int i = 0; i < 3; i++) begin
      ea2[i] <= e1[i] - (k1[2] ? wide(f1.dy[i]) <<< 2 : 36'sd0);
      eb2[i] <= (k1[0] ? wide(f1.dy[i]) : 36'sd0) + (k1[1] ? wide(f1.dy[i]) <<< 1 : 36'sd0) - 36'(f1.lower[i]);
    end
    za2 <= z1 + (k1[2] ? {f1.zx[53:0], 2'b0} : 56'd0);
    zb2 <= (k1[0] ? f1.zx : 56'd0) + (k1[1] ? {f1.zx[54:0], 1'b0} : 56'd0);

    p3 <= p2;
    f3 <= f2;
    for (int i = 0; i < 3; i++) e3[i] <= ea2[i] - eb2[i];
    z3 <= za2 + zb2;
    if (rst) {v1, v2, v3} <= '0;
    else {v1, v2, v3} <= {emit, v1, v2};
  end

  pixel_t done;
  logic [2:0][42:0] done_e;
  always_comb begin
    done = p3;
    done.z = z3[55] ? 24'd0 : z3[54:40] != 15'd0 ? 24'hffffff : z3[39:16];
    for (int i = 0; i < 3; i++) done_e[i] = {e3[i][34:0], f3.low[i]};
  end
  logic unused_ready;
  kv_fifo #(.W($bits(pixel_t) + 129), .LOG2(4)) pixels (
    .clk, .rst, .in_valid(v3), .in_ready(unused_ready), .in_data({done, done_e}),
    .out_valid, .out_ready, .out_data({out, out_e})
  );
  // Pixels between `emit` and the output.
  always_ff @(posedge clk)
    if (rst) waiting <= '0;
    else waiting <= waiting + 5'(emit) - 5'(out_valid && out_ready);
endmodule
