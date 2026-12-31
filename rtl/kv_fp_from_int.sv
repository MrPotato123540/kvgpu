// SPDX-License-Identifier: Apache-2.0
// Integer to f32, cut off towards zero, 3 clocks.
module kv_fp_from_int
  import kv_fp_pkg::*;
(
  input  logic               clk,
  input  logic signed [43:0] v,
  output f32_t               q
);
  logic [43:0] m1, m2;
  logic s1, s2;
  logic [5:0] top;
  logic [66:0] shifted;
  function automatic logic [5:0] leading(logic [43:0] x);
    leading = '0;
    for (int i = 0; i < 44; i++) if (x[i]) leading = 6'(i);
  endfunction
  assign shifted = {m2, 23'b0} >> top;
  always_ff @(posedge clk) begin
    m1 <= v[43] ? -v : v;
    s1 <= v[43];
    m2 <= m1;
    s2 <= s1;
    top <= leading(m1);
    q <= m2 == '0 ? 32'd0 : {s2, 8'd127 + 8'(top), shifted[22:0]};
  end
endmodule
