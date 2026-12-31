// SPDX-License-Identifier: Apache-2.0
// Valid bit travelling along a pipeline of N stages, cleared by reset.
module kv_valid #(
  parameter int N = 1
) (
  input  logic clk,
  input  logic rst,
  input  logic d,
  output logic q
);
  logic [N-1:0] line;
  always_ff @(posedge clk) begin
    if (rst) line <= '0;
    else line <= N'({line, d});
  end
  assign q = line[N-1];
endmodule
