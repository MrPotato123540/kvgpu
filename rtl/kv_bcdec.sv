// SPDX-License-Identifier: Apache-2.0
// Decodes a compressed 4 x 4 block to RGBA8, texel y * 4 + x in bits 32 i.
// BCDEC_LAT clocks. docs/SPEC.md, section 7.
module kv_bcdec
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic         clk,
  input  format_e      format,
  input  logic [127:0] block,   // BC1 in the low half
  output logic [511:0] rgba
);
  typedef logic [2:0][7:0] rgb_t;
  function automatic rgb_t expand(logic [15:0] c);
    return {c[4:0], c[4:2], c[10:5], c[10:9], c[15:11], c[15:13]};  // b, g, r
  endfunction
  // The divisions are products with a constant, exact for the sums that occur
  // here. Every product has registers on both sides and one more behind it, all
  // of which fit into a DSP slice.
  localparam logic [11:0] THIRD = 12'd2732, SEVENTH = 12'd2341, FIFTH = 12'd3277;

  logic [63:0] color;
  assign color = format == FORMAT_BC1 ? block[63:0] : block[127:64];

  // 1: what the block says
  rgb_t a1, b1;
  logic four1;   // four opaque colors; color 3 is transparent otherwise
  logic more1;   // eight steps between the alphas, otherwise six, 0 and 255
  logic [63:0] alpha1;
  // 2: sums
  logic [2:0][9:0] near2, far2;
  logic [2:0][8:0] half2;
  logic [6:1][10:0] steps2;
  logic [11:0] factor2;
  // 3, 4: divided
  logic [2:0][21:0] near3, near4, far3, far4;
  logic [6:1][22:0] steps3, steps4;
  // 4: the colors and alphas to choose from
  rgb_t a4, b4;
  logic [2:0][7:0] half4;
  rgb_t color4[4];
  logic [7:0][7:0] step4;
  logic four4, more4;
  logic [31:0] index4;
  logic [63:0] alpha4;
  format_e f4;

  kv_delay #(.W(32 + $bits(format_e)), .N(4)) d_index (.clk, .d({color[63:32], format}), .q({index4, f4}));
  kv_delay #(.W(48 + 1 + 1 + 64), .N(3)) d_block (.clk, .d({a1, b1, four1, more1, alpha1}), .q({a4, b4, four4, more4, alpha4}));
  kv_delay #(.W(24), .N(2)) d_half (.clk, .d({half2[2][8:1], half2[1][8:1], half2[0][8:1]}), .q(half4));

  always_comb begin
    color4[0] = a4;
    color4[1] = b4;
    for (int k = 0; k < 3; k++) begin
      color4[2][k] = four4 ? near4[k][20:13] : half4[k];
      color4[3][k] = four4 ? far4[k][20:13] : 8'd0;
    end
    step4[0] = alpha4[7:0];
    step4[1] = alpha4[15:8];
    for (int k = 1; k < 7; k++) step4[k+1] = more4 || k < 5 ? steps4[k][21:14] : k == 5 ? 8'd0 : 8'd255;
  end

  always_ff @(posedge clk) begin
    a1 <= expand(color[15:0]);
    b1 <= expand(color[31:16]);
    four1 <= format != FORMAT_BC1 || color[15:0] > color[31:16];
    more1 <= block[7:0] > block[15:8];
    alpha1 <= block[63:0];

    for (int k = 0; k < 3; k++) begin
      near2[k] <= {1'b0, a1[k], 1'b0} + {2'b0, b1[k]} + 10'd1;
      far2[k] <= {2'b0, a1[k]} + {1'b0, b1[k], 1'b0} + 10'd1;
      half2[k] <= {1'b0, a1[k]} + {1'b0, b1[k]} + 9'd1;
    end
    for (int k = 1; k < 7; k++)
      steps2[k] <= more1 ? 11'(7 - k) * 11'(alpha1[7:0]) + 11'(k) * 11'(alpha1[15:8]) + 11'd3
                 : k < 5 ? 11'(5 - k) * 11'(alpha1[7:0]) + 11'(k) * 11'(alpha1[15:8]) + 11'd2 : 11'd0;

    for (int k = 0; k < 3; k++) begin
      near3[k] <= near2[k] * THIRD;
      far3[k] <= far2[k] * THIRD;
    end
    for (int k = 1; k < 7; k++) steps3[k] <= steps2[k] * factor2;
    factor2 <= more1 ? SEVENTH : FIFTH;
    near4 <= near3;
    far4 <= far3;
    steps4 <= steps3;

    for (int i = 0; i < 16; i++) begin
      logic [1:0] c;
      c = index4[2*i+:2];
      rgba[32*i+:24] <= color4[c];
      case (f4)
        FORMAT_BC2: rgba[32*i+24+:8] <= {2{alpha4[4*i+:4]}};
        FORMAT_BC3: rgba[32*i+24+:8] <= step4[alpha4[16+3*i+:3]];
        default: rgba[32*i+24+:8] <= !four4 && c == 2'd3 ? 8'd0 : 8'd255;
      endcase
    end
  end
endmodule
