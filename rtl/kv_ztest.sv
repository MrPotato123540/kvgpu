// SPDX-License-Identifier: Apache-2.0
// Early depth test and dithering, before anything is computed for a pixel.
// Depth is read, compared and written here when no later stage can drop the
// pixel. Otherwise (`late`) kv_rop does it. A pixel waits while an earlier one
// at the same place has not been written yet.
module kv_ztest
  import kv_types_pkg::*;
(
  input  logic             clk,
  input  logic             rst,
  input  logic             test,       // test here
  input  logic             write,
  input  logic [2:0]       compare,
  input  logic             dither,
  input  logic [23:0]      coverage,
  input  logic [11:0]      tile_x,
  input  logic [11:0]      tile_y,
  input  logic             in_valid,
  output logic             in_ready,
  input  pixel_t           in,
  input  logic [2:0][42:0] in_e,
  output logic             out_valid,  // the caller must have room
  output pixel_t           out,
  output logic [2:0][42:0] out_e,
  output logic             dropped,    // the pixel that could come out now did not
  output logic             depth_re,
  output logic [15:0]      depth_raddr,
  input  logic [95:0]      depth_rdata,
  output logic [3:0]       depth_we,
  output logic [15:0]      depth_waddr,
  output logic [95:0]      depth_wdata
);
  place_t at;
  logic conflict, take;
  assign at = place(in.x, in.y);
  assign in_ready = !conflict;
  assign take = in_valid && in_ready;
  assign depth_re = take && test;
  assign depth_raddr = at[17:2];
  kv_hazard #(.N(FB_LAT + 1)) hazard (.clk, .rst, .active(test), .at, .enter(take && !in.last), .conflict);

  // Clock FB_LAT: the stored depth is here.
  pixel_t p;
  logic [2:0][42:0] e;
  place_t place_q;
  logic v, pass, drop;
  logic [23:0] stored;
  kv_delay #(.W($bits(pixel_t) + 129 + 18), .N(FB_LAT)) d_in (.clk, .d({in, in_e, at}), .q({p, e, place_q}));
  kv_valid #(.N(FB_LAT)) dv (.clk, .rst, .d(take), .q(v));
  assign stored = depth_rdata[24*place_q[1:0]+:24];
  assign pass = !test || (compare[0] && p.z < stored) || (compare[1] && p.z == stored) || (compare[2] && p.z > stored);

  // Clocks 1, 4, 5 of the dither pattern.
  logic [11:0] sx, sy;
  logic signed [37:0] px, py;
  logic [23:0] phase;
  kv_mul #(.AW(25), .BW(13), .LAT(3)) mx (.clk, .a(25'sd12664746), .b({1'b0, sx}), .p(px));
  kv_mul #(.AW(25), .BW(13), .LAT(3)) my (.clk, .a(25'sd9560334), .b({1'b0, sy}), .p(py));
  always_ff @(posedge clk) begin
    sx <= tile_x + 12'(in.x);
    sy <= tile_y + 12'(in.y);
    phase <= px[23:0] + py[23:0] + 24'd11112540;
  end
  if (FB_LAT == 5) begin : g_phase
    assign drop = dither && phase > coverage;
  end else begin : g_phase_late
    logic [23:0] q;
    kv_delay #(.W(24), .N(FB_LAT - 5)) dq (.clk, .d(phase), .q);
    assign drop = dither && q > coverage;
  end

  always_ff @(posedge clk) begin
    out <= p;
    out_e <= e;
    depth_waddr <= place_q[17:2];
    depth_wdata <= {4{p.z}};
    if (rst) begin
      out_valid <= 1'b0;
      dropped <= 1'b0;
      depth_we <= '0;
    end else begin
      out_valid <= v && (p.last || (pass && !drop));
      dropped <= v && !p.last && (!pass || drop);
      depth_we <= v && !p.last && test && write && pass && !drop ? 4'b1 << place_q[1:0] : '0;
    end
  end
endmodule
