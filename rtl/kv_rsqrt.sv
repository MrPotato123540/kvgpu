// SPDX-License-Identifier: Apache-2.0
// y = about 2^25 / sqrt(x) for x in [2^16, 2^18), RSQRT_LAT clocks. docs/SPEC.md, section 3.
module kv_rsqrt (
  input  logic        clk,
  input  logic [17:0] x,
  output logic [17:0] y
);
  // Y(j) and Y(j) - Y(j+1)
  function automatic logic [17:0] point(int j);
    longint n, lo, hi, mid;
    n = longint'(j);
    n = (longint'(1) << 44) / (j < 256 ? n + 256 : 2 * n);
    lo = 0;
    hi = longint'(1) << 19;
    for (int k = 0; k < 19; k++) begin
      mid = (lo + hi) / 2;
      if (mid * mid <= n) lo = mid;
      else hi = mid;
    end
    return 18'((lo + 1) >> 1);
  endfunction
  (* rom_style = "block" *) logic [26:0] rom[512];
  initial for (int j = 0; j < 512; j++) rom[j] = {point(j), 9'(point(j) - point(j + 1))};

  logic [26:0] r1, r2;
  logic [7:0] f1, f2;
  logic [16:0] p3;
  logic [17:0] y3;
  always_ff @(posedge clk) begin
    r1 <= rom[x[17] ? {1'b1, x[16:9]} : {1'b0, x[15:8]}];
    f1 <= x[17] ? x[8:1] : x[7:0];
    r2 <= r1;
    f2 <= f1;
    p3 <= r2[8:0] * f2;
    y3 <= r2[26:9];
    y  <= y3 - {9'b0, p3[16:8]};
  end
endmodule
