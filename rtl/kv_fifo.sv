// SPDX-License-Identifier: Apache-2.0
// First word fall through FIFO in distributed RAM, 2**LOG2 words plus the
// output register.
module kv_fifo #(
  parameter int W = 8,
  parameter int LOG2 = 4
) (
  input  logic            clk,
  input  logic            rst,
  input  logic            in_valid,
  output logic            in_ready,
  input  logic [W-1:0]    in_data,
  output logic            out_valid,
  input  logic            out_ready,
  output logic [W-1:0]    out_data
);
  (* ram_style = "distributed" *) logic [W-1:0] mem[2**LOG2];
  logic [LOG2:0] wr, rd;
  logic stored, push, pull;

  assign stored = wr != rd;
  assign in_ready = (wr[LOG2-1:0] != rd[LOG2-1:0]) || (wr[LOG2] == rd[LOG2]);
  assign push = in_valid && in_ready;
  assign pull = stored && (!out_valid || out_ready);

  always_ff @(posedge clk) begin
    if (push) mem[wr[LOG2-1:0]] <= in_data;
    if (pull) out_data <= mem[rd[LOG2-1:0]];
    if (rst) begin
      wr <= '0;
      rd <= '0;
      out_valid <= 1'b0;
    end else begin
      if (push) wr <= wr + 1'b1;
      if (pull) rd <= rd + 1'b1;
      out_valid <= pull || (out_valid && !out_ready);
    end
  end
endmodule
