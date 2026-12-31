// SPDX-License-Identifier: Apache-2.0
// Three numbers shifted together so that the leading one of `s` arrives at
// bit 24. NORM_LAT clocks. s = 0 gives 2^24.
module kv_normalize (
  input  logic        clk,
  input  logic [68:0] s,
  input  logic [68:0] n1,
  input  logic [68:0] n2,
  output logic [24:0] ns,
  output logic [24:0] nn1,
  output logic [24:0] nn2,
  output logic [ 6:0] top
);
  function automatic logic [6:0] leading(logic [68:0] v);
    leading = '0;
    for (int i = 0; i < 69; i++) if (v[i]) leading = 7'(i);
  endfunction
  function automatic logic [39:0] coarse(logic [68:0] v, logic [2:0] n);
    logic [116:0] w;
    w = {24'b0, v, 24'b0} >> {n, 4'b0};
    return w[39:0];
  endfunction
  function automatic logic [24:0] fine(logic [39:0] v, logic [3:0] n);
    return 25'(v >> n);
  endfunction
  logic [68:0] s1, a1, b1;
  logic [39:0] s2, a2, b2;
  logic [6:0] t1, t2;
  logic z1, z2;
  always_ff @(posedge clk) begin
    t1 <= leading(s);
    z1 <= s == '0;
    {s1, a1, b1} <= {s, n1, n2};
    s2 <= coarse(s1, t1[6:4]);
    a2 <= coarse(a1, t1[6:4]);
    b2 <= coarse(b1, t1[6:4]);
    {t2, z2} <= {t1, z1};
    ns <= z2 ? 25'h1000000 : fine(s2, t2[3:0]);
    nn1 <= fine(a2, t2[3:0]);
    nn2 <= fine(b2, t2[3:0]);
    top <= t2;
  end
endmodule
