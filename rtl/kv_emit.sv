// SPDX-License-Identifier: Apache-2.0
// Turns the spans of the rasteriser into one pixel per clock.
module kv_emit
  import kv_types_pkg::*;
(
  input  logic             clk,
  input  logic             rst,
  input  logic             tri_enter,  // the values of a triangle, before its spans
  input  edges_t           edges,
  input  logic [2:0]       lower,
  input  slot_t            tri_slot,
  input  logic             in_valid,
  output logic             in_ready,
  input  span_t            in,
  output logic             out_valid,
  input  logic             out_ready,
  output pixel_t           out,
  output logic [2:0][42:0] out_e
);
  typedef logic signed [35:0] edge_t;
  typedef logic signed [20:0] slope_t;
  function automatic edge_t wide(logic [20:0] v);
    return edge_t'(slope_t'(v));
  endfunction

  span_t head;
  logic head_valid, head_done, emit;
  logic [4:0] waiting;
  kv_fifo #(.W($bits(span_t)), .LOG2(4)) fifo (
    .clk, .rst, .in_valid, .in_ready, .in_data(in),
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
    .clk, .we(tri_enter), .waddr(tri_slot), .d(fixed_in), .raddr(head.slot), .q(fixed_q)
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
