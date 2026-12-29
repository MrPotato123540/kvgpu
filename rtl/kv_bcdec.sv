// Decodes a compressed 4 x 4 block to RGBA8, texel y * 4 + x in bits 32 i.
// 3 clocks. docs/SPEC.md, section 7.
module kv_bcdec
  import kvgpu_pkg::*;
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
  // Exact for the sums that occur here.
  function automatic logic [7:0] third(logic [9:0] x);
    return 8'((21'(x) * 21'd683) >> 11);
  endfunction
  function automatic logic [7:0] seventh(logic [10:0] x);
    return 8'((23'(x) * 23'd2341) >> 14);
  endfunction
  function automatic logic [7:0] fifth(logic [10:0] x);
    return 8'((23'(x) * 23'd3277) >> 14);
  endfunction

  logic [63:0] color;
  assign color = format == FORMAT_BC1 ? block[63:0] : block[127:64];

  rgb_t a1, b1;
  rgb_t p2[4];
  logic four1, clear2;  // four opaque colors; color 3 is transparent
  logic [31:0] index1, index2;
  logic [63:0] alpha1;
  logic [47:0] alpha_index2;
  logic [63:0] alpha4_2;
  logic [7:0] av2[8];
  logic more1;
  format_e f1, f2;
  always_ff @(posedge clk) begin
    a1 <= expand(color[15:0]);
    b1 <= expand(color[31:16]);
    four1 <= format != FORMAT_BC1 || color[15:0] > color[31:16];
    index1 <= color[63:32];
    alpha1 <= block[63:0];
    more1 <= block[7:0] > block[15:8];
    f1 <= format;

    p2[0] <= a1;
    p2[1] <= b1;
    for (int k = 0; k < 3; k++) begin
      p2[2][k] <= four1 ? third({1'b0, a1[k], 1'b0} + {2'b0, b1[k]} + 10'd1) : 8'(({1'b0, a1[k]} + {1'b0, b1[k]} + 9'd1) >> 1);
      p2[3][k] <= four1 ? third({2'b0, a1[k]} + {1'b0, b1[k], 1'b0} + 10'd1) : 8'd0;
    end
    clear2 <= !four1;
    index2 <= index1;
    alpha4_2 <= alpha1;
    alpha_index2 <= alpha1[63:16];
    av2[0] <= alpha1[7:0];
    av2[1] <= alpha1[15:8];
    for (int k = 1; k < 7; k++)
      av2[k+1] <= more1 ? seventh(11'(7 - k) * 11'(alpha1[7:0]) + 11'(k) * 11'(alpha1[15:8]) + 11'd3)
                : k == 5 ? 8'd0 : k == 6 ? 8'd255
                : fifth(11'(5 - k) * 11'(alpha1[7:0]) + 11'(k) * 11'(alpha1[15:8]) + 11'd2);
    f2 <= f1;

    for (int i = 0; i < 16; i++) begin
      logic [1:0] c;
      c = index2[2*i+:2];
      rgba[32*i+:24] <= p2[c];
      case (f2)
        FORMAT_BC2: rgba[32*i+24+:8] <= {2{alpha4_2[4*i+:4]}};
        FORMAT_BC3: rgba[32*i+24+:8] <= av2[alpha_index2[3*i+:3]];
        default: rgba[32*i+24+:8] <= clear2 && c == 2'd3 ? 8'd0 : 8'd255;
      endcase
    end
  end
endmodule
