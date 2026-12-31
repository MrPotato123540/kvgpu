// SPDX-License-Identifier: Apache-2.0
// Number formats shared by the geometry unit. docs/SPEC.md, section 3: IEEE-754
// single precision without denormals, infinities and NaN; zero is always +0.
package kv_fp_pkg;
  typedef logic [31:0] f32_t;
  localparam f32_t FP_ONE = 32'h3f800000;
  localparam f32_t FP_HALF = 32'h3f000000;
  localparam f32_t FP_MAX = 32'h7f7fffff;

  // Latency of the pipelined units in clocks.
  localparam int MUL_LAT = 5;
  localparam int ADD_LAT = 6;
  localparam int RECIP_LAT = 10;
  localparam int RSQRT_LAT = 4;

  function automatic f32_t fp_read(f32_t a);
    if (a[30:23] == 8'd0) return 32'd0;
    if (a[30:23] == 8'd255) return {a[31], FP_MAX[30:0]};
    return a;
  endfunction
  function automatic f32_t fp_negate(f32_t a);
    return a == 32'd0 ? 32'd0 : {~a[31], a[30:0]};
  endfunction
  function automatic f32_t fp_abs(f32_t a);
    return {1'b0, a[30:0]};
  endfunction
  // Arguments already read.
  function automatic logic fp_less(f32_t a, f32_t b);
    if (a[31] != b[31]) return a[31];
    return a[31] ? a[30:0] > b[30:0] : a[30:0] < b[30:0];
  endfunction
  // a * 2^n
  function automatic f32_t fp_scale2(f32_t a, logic signed [7:0] n);
    logic signed [9:0] e;
    e = $signed({2'b00, a[30:23]}) + 10'(n);
    if (a == 32'd0 || e <= 0) return 32'd0;
    if (e >= 10'sd255) return {a[31], FP_MAX[30:0]};
    return {a[31], e[7:0], a[22:0]};
  endfunction
  // Assembles a result: e may be out of range, m without the leading one.
  function automatic f32_t fp_pack(logic s, logic signed [10:0] e, logic [22:0] m);
    if (e <= 0) return 32'd0;
    if (e >= 11'sd255) return {s, FP_MAX[30:0]};
    return {s, e[7:0], m};
  endfunction
endpackage
