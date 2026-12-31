// SPDX-License-Identifier: Apache-2.0
// For v = x * 2^(2 k + 16) with x in [1, 4): k and r = about 2^17 / sqrt(x).
// v = 0 gives 0, 0. 6 clocks. docs/SPEC.md, section 8.1.
module kv_inverse_root
  import kv_fp_pkg::*;
(
  input  logic               clk,
  input  logic        [37:0] v,
  output logic signed [ 5:0] k,
  output logic        [17:0] r
);
  function automatic logic [4:0] half_top(logic [37:0] x);
    half_top = '0;
    for (int i = 0; i < 38; i++) if (x[i]) half_top = 5'(i / 2);
  endfunction
  logic [37:0] v1;
  logic [4:0] t1, t6;
  logic none1, none6;
  logic [17:0] x2, y6;
  logic [53:0] shifted;
  assign shifted = {v1, 16'b0} >> {t1, 1'b0};
  always_ff @(posedge clk) begin
    v1 <= v;
    t1 <= half_top(v);
    none1 <= v == '0;
    x2 <= shifted[17:0];
  end
  kv_rsqrt root (.clk, .x(x2), .y(y6));
  kv_delay #(.W(6), .N(1 + RSQRT_LAT)) dt (.clk, .d({none1, t1}), .q({none6, t6}));
  assign k = none6 ? 6'sd0 : $signed({1'b0, t6}) - 6'sd8;
  assign r = none6 ? '0 : y6;
endmodule
