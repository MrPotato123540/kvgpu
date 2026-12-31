// SPDX-License-Identifier: Apache-2.0
// Remembers the places of the last N clocks. `conflict`: `at` is among them.
module kv_hazard
  import kv_types_pkg::*;
#(
  parameter int N = 4
) (
  input  logic   clk,
  input  logic   rst,
  input  logic   active,
  input  place_t at,
  input  logic   enter,
  output logic   conflict
);
  logic [N-1:0] valid;
  place_t line[N];
  always_ff @(posedge clk) begin
    line[0] <= at;
    for (int i = 1; i < N; i++) line[i] <= line[i-1];
    if (rst) valid <= '0;
    else valid <= N'({valid, enter && active});
  end
  always_comb begin
    conflict = 1'b0;
    for (int i = 0; i < N; i++) conflict |= valid[i] && line[i] == at;
  end
endmodule
