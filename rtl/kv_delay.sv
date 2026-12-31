// SPDX-License-Identifier: Apache-2.0
// Shift register: q is d from N clocks ago. No reset, so that it maps to SRLs.
module kv_delay #(
  parameter int W = 1,
  parameter int N = 1
) (
  input  logic         clk,
  input  logic [W-1:0] d,
  output logic [W-1:0] q
);
  if (N == 0) begin : g_wire
    logic unused;
    assign unused = clk;
    assign q = d;
  end else begin : g_shift
    logic [W-1:0] line[N];
    always_ff @(posedge clk) begin
      line[0] <= d;
      for (int i = 1; i < N; i++) line[i] <= line[i-1];
    end
    assign q = line[N-1];
  end
endmodule
