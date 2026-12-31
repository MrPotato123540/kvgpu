// SPDX-License-Identifier: Apache-2.0
// Small memory of 32-bit words, read in one clock.
module kv_ram32 #(
  parameter int LOG2 = 7
) (
  input  logic            clk,
  input  logic            we,
  input  logic [LOG2-1:0] waddr,
  input  logic [    31:0] d,
  input  logic [LOG2-1:0] raddr,
  output logic [    31:0] q
);
  (* ram_style = "distributed" *) logic [31:0] mem[2**LOG2];
  always_ff @(posedge clk) begin
    if (we) mem[waddr] <= d;
    q <= mem[raddr];
  end
endmodule
