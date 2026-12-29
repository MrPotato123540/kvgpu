// High while something put in at `d` is among the N stages of a pipeline.
module kv_busy #(
  parameter int N = 4
) (
  input  logic clk,
  input  logic rst,
  input  logic d,
  output logic busy
);
  logic [N-1:0] line;
  always_ff @(posedge clk)
    if (rst) line <= '0;
    else line <= N'({line, d});
  assign busy = line != '0;
endmodule
