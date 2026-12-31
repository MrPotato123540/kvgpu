// SPDX-License-Identifier: Apache-2.0
// Cube map face and coordinates of a direction. CUBE_LAT clocks.
// docs/SPEC.md, section 7.
module kv_cube
  import kv_types_pkg::*;
(
  input  logic              clk,
  input  logic [2:0][18:0]  d,     // signed
  output logic [ 2:0]       face,
  output logic [24:0]       u,     // u1.24, up to 1
  output logic [24:0]       v
);
  logic [18:0] m[3], m1[3];
  logic signed [18:0] d1[3];
  always_comb for (int i = 0; i < 3; i++) m[i] = d[i][18] ? -d[i] : d[i];
  logic [1:0] axis;
  logic neg;
  always_comb begin
    axis = m1[0] >= m1[1] && m1[0] >= m1[2] ? 2'd0 : m1[1] >= m1[2] ? 2'd1 : 2'd2;
    neg = d1[axis][18];
  end
  logic [18:0] major2;
  logic signed [18:0] s2, t2;
  logic [2:0] face2;
  logic signed [37:0] square5;
  logic signed [5:0] k11;
  logic [17:0] r11, r12;
  logic signed [18:0] st11[2], st12[2];
  logic signed [37:0] p15[2];
  always_ff @(posedge clk) begin
    for (int i = 0; i < 3; i++) begin
      m1[i] <= m[i];
      d1[i] <= d[i];
    end
    major2 <= m1[axis];
    face2 <= {axis, neg};
    s2 <= axis == 2'd0 ? (neg ? d1[2] : -d1[2]) : axis == 2'd1 ? d1[0] : (neg ? -d1[0] : d1[0]);
    t2 <= axis == 2'd1 ? (neg ? -d1[2] : d1[2]) : -d1[1];
    // (c * 2^16) >> (k + 8)
    for (int i = 0; i < 2; i++) st12[i] <= 19'($signed({st11[i], 16'b0}) >>> 5'(k11 + 6'sd8));
    r12 <= r11;
  end
  kv_mul #(.AW(19), .BW(19), .LAT(3)) square (.clk, .a(major2), .b(major2), .p(square5));
  kv_inverse_root root (.clk, .v(square5), .k(k11), .r(r11));
  kv_delay #(.W(38), .N(9)) ds (.clk, .d({t2, s2}), .q({st11[1], st11[0]}));
  kv_delay #(.W(3), .N(CUBE_LAT - 2)) df (.clk, .d(face2), .q(face));
  for (genvar i = 0; i < 2; i++) begin : g_unit
    logic signed [28:0] sum;
    logic [24:0] limited;
    kv_mul #(.AW(19), .BW(19), .LAT(3)) scale (.clk, .a(st12[i]), .b({1'b0, r12}), .p(p15[i]));
    assign sum = 29'(p15[i] >>> 10) + 29'sd8388608;
    always_ff @(posedge clk) limited <= sum < 0 ? 25'd0 : sum > 29'sd16777216 ? 25'h1000000 : sum[24:0];
  end
  assign u = g_unit[0].limited;
  assign v = g_unit[1].limited;
endmodule
