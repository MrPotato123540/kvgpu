// SPDX-License-Identifier: Apache-2.0
// Last stage: the late depth test, blending and the writes to the tile
// memory. docs/SPEC.md, section 9. A pixel waits while an earlier one at the
// same place is still on its way to the memory.
module kv_rop
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic         clk,
  input  logic         rst,
  input  logic         test,        // test depth here
  input  logic         write,
  input  logic [  2:0] compare,
  input  blend_e       blend,
  input  logic [  3:0] color_mask,
  input  logic         in_valid,
  output logic         in_ready,
  input  shaded_t      in,
  output logic         free,        // a triangle's last pixel has been written
  output logic         written,     // counter
  output logic         color_re,
  output logic [ 15:0] color_raddr,
  input  logic [127:0] color_rdata,
  output logic [ 15:0] color_we,
  output logic [ 15:0] color_waddr,
  output logic [127:0] color_wdata,
  output logic         depth_re,
  output logic [ 15:0] depth_raddr,
  input  logic [ 95:0] depth_rdata,
  output logic [  3:0] depth_we,
  output logic [ 15:0] depth_waddr,
  output logic [ 95:0] depth_wdata
);
  logic reads, conflict, take;
  place_t at;
  assign reads = blend != BLEND_NONE;
  assign at = place(in.p.x, in.p.y);
  assign in_ready = !conflict;
  assign take = in_valid && in_ready;
  assign color_re = take && reads;
  assign color_raddr = at[17:2];
  assign depth_re = take && test;
  assign depth_raddr = at[17:2];
  kv_hazard #(.N(FB_LAT + 4)) hazard (
    .clk, .rst, .active(reads || test), .at, .enter(take && !in.p.last && !in.drop), .conflict
  );

  // Clock L = FB_LAT: the stored values are here.
  shaded_t s;
  place_t place_q;
  logic v, pass;
  logic [23:0] stored;
  logic [31:0] old;
  kv_delay #(.W($bits(shaded_t) + 18), .N(FB_LAT)) d_in (.clk, .d({in, at}), .q({s, place_q}));
  kv_valid #(.N(FB_LAT)) dv (.clk, .rst, .d(take), .q(v));
  assign stored = depth_rdata[24*place_q[1:0]+:24];
  assign old = color_rdata[32*place_q[1:0]+:32];
  assign pass = !test || (compare[0] && s.p.z < stored) || (compare[1] && s.p.z == stored) || (compare[2] && s.p.z > stored);

  // L + 1: result = k * fk + h * fh in units of 1/255; L + 2: products;
  // L + 3: sum; L + 4: divided by 255.
  logic [3:0][7:0] k1, h1;
  logic [3:0][8:0] fk1;
  logic [7:0] fh1;
  logic [3:0][16:0] pk2;
  logic [3:0][15:0] ph2;
  logic [3:0][16:0] sum3;
  logic [3:0][7:0] r4;
  logic v1, v4, last1, last4;
  logic [23:0] z4;
  place_t place4;
  always_ff @(posedge clk) begin
    fh1 <= blend == BLEND_ADD ? 8'd255 : blend == BLEND_ALPHA || blend == BLEND_PREMUL ? 8'd255 - s.rgba[31:24] : 8'd0;
    for (int i = 0; i < 4; i++) begin
      logic [17:0] sum;
      logic [16:0] y;
      k1[i] <= s.rgba[8*i+:8];
      h1[i] <= old[8*i+:8];
      case (blend)
        BLEND_MUL: fk1[i] <= {1'b0, old[8*i+:8]};
        BLEND_MULX2: fk1[i] <= {old[8*i+:8], 1'b0};
        BLEND_ALPHA: fk1[i] <= {1'b0, s.rgba[31:24]};
        default: fk1[i] <= 9'd255;
      endcase
      pk2[i] <= k1[i] * fk1[i];
      ph2[i] <= h1[i] * fh1;
      sum = {1'b0, pk2[i]} + {2'b0, ph2[i]};
      sum3[i] <= (sum > 18'd65025 ? 17'd65025 : sum[16:0]) + 17'd128;
      y = sum3[i] + {8'b0, sum3[i][16:8]};
      r4[i] <= y[15:8];
    end
    if (rst) {v1, last1} <= '0;
    else begin
      v1 <= v && !s.p.last && !s.drop && pass;
      last1 <= v && s.p.last;
    end
  end
  kv_delay #(.W(42), .N(4)) d4 (.clk, .d({s.p.z, place_q}), .q({z4, place4}));
  kv_valid #(.N(3)) dv4 (.clk, .rst, .d(v1), .q(v4));
  kv_valid #(.N(3)) dl4 (.clk, .rst, .d(last1), .q(last4));

  assign written = v4;
  assign free = last4;
  assign color_we = v4 ? 16'(color_mask) << {place4[1:0], 2'b0} : '0;
  assign color_waddr = place4[17:2];
  assign color_wdata = {4{r4}};
  assign depth_we = v4 && test && write ? 4'b1 << place4[1:0] : '0;
  assign depth_waddr = place4[17:2];
  assign depth_wdata = {4{z4}};
endmodule
