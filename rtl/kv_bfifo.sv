// SPDX-License-Identifier: Apache-2.0
// First word fall through FIFO in block RAM, 2**LOG2 words. The writer keeps
// track of the room itself (`in_ready` does not exist).
module kv_bfifo #(
  parameter int W = 72,
  parameter int LOG2 = 9
) (
  input  logic         clk,
  input  logic         rst,
  input  logic         in_valid,
  input  logic [W-1:0] in_data,
  output logic         out_valid,
  input  logic         out_ready,
  output logic [W-1:0] out_data
);
  (* ram_style = "block" *) logic [W-1:0] mem[2**LOG2];
  logic [LOG2:0] wr, rd;
  logic mid_valid, pull, move;
  logic [W-1:0] mid;
  // Two registers behind the memory: its own output and the word shown.
  assign move = mid_valid && (!out_valid || out_ready);
  assign pull = wr != rd && (!mid_valid || move);
  always_ff @(posedge clk) begin
    if (in_valid) mem[wr[LOG2-1:0]] <= in_data;
    if (pull) mid <= mem[rd[LOG2-1:0]];
    if (move) out_data <= mid;
    if (rst) begin
      wr <= '0;
      rd <= '0;
      mid_valid <= 1'b0;
      out_valid <= 1'b0;
    end else begin
      if (in_valid) wr <= wr + 1'b1;
      if (pull) rd <= rd + 1'b1;
      mid_valid <= pull || (mid_valid && !move);
      out_valid <= move || (out_valid && !out_ready);
    end
  end
endmodule
