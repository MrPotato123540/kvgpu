// SPDX-License-Identifier: Apache-2.0
// Small floating point numbers of the mip level path. docs/SPEC.md, section 10.
package kv_mini_pkg;
  import kv_types_pkg::*;
  localparam int MINI_MUL_LAT = 2;
  localparam int MINI_SUB_LAT = 3;

  // Position of the leading one, 0 for 0.
  function automatic logic [4:0] top_bit(logic [31:0] v);
    top_bit = '0;
    for (int i = 0; i < 32; i++) if (v[i]) top_bit = 5'(i);
  endfunction
  // m * 2^e with the leading one of m at bit `top`, cut to 12 bits.
  function automatic mini_t mini(logic neg, logic signed [11:0] e, logic [31:0] m, logic [4:0] top);
    logic [42:0] wide;
    wide = {m, 11'b0} >> top;
    if (m == '0) return '0;
    return '{neg: neg, e: e + 12'(top) - 12'sd11, m: wide[11:0]};
  endfunction
  function automatic logic mini_less(mini_t a, mini_t b);  // magnitudes
    return b.m != '0 && (a.m == '0 || a.e < b.e || (a.e == b.e && a.m < b.m));
  endfunction
endpackage
