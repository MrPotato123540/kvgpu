// SPDX-License-Identifier: Apache-2.0
// Point and cone light, clocks 5 to 41 of kv_frag. docs/SPEC.md, section 8.1.
// A number behind a name is the clock at which it is there.
module kv_light
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic               clk,
  input  logic [127:0][31:0] st,
  input  logic               lut_we,
  input  lut_e               lut_table,
  input  logic [9:0]         lut_addr,
  input  logic [31:0]        lut_data,
  input  logic [2:0][17:0]   q5,        // light vector, s1.16
  input  logic [2:0][17:0]   n5,        // normal
  output logic [16:0]        light41    // u1.16
);
  shade_t shade;
  assign shade = st[ST_SHADE];
  logic signed [35:0] qq8[3], nn8[3], nq8[3], qa8[3];
  for (genvar i = 0; i < 3; i++) begin : g_product
    kv_mul m0 (.clk, .a(q5[i]), .b(q5[i]), .p(qq8[i]));
    kv_mul m1 (.clk, .a(n5[i]), .b(n5[i]), .p(nn8[i]));
    kv_mul m2 (.clk, .a(n5[i]), .b(q5[i]), .p(nq8[i]));
    kv_mul m3 (.clk, .a(q5[i]), .b(st[ST_SPOT_AXIS+7'(i)][17:0]), .p(qa8[i]));
  end
  function automatic logic signed [37:0] wide(logic signed [35:0] v);
    return 38'(v);
  endfunction
  logic signed [37:0] qq9[2], nn9[2], nq9[2], qa9[2];
  logic signed [37:0] distance10, normal10, facing10, along10, facing16, along16;
  always_ff @(posedge clk) begin
    qq9[0] <= wide(qq8[0]) + wide(qq8[1]);
    qq9[1] <= wide(qq8[2]);
    nn9[0] <= wide(nn8[0]) + wide(nn8[1]);
    nn9[1] <= wide(nn8[2]);
    nq9[0] <= wide(nq8[0]) + wide(nq8[1]);
    nq9[1] <= wide(nq8[2]);
    qa9[0] <= wide(qa8[0]) + wide(qa8[1]);
    qa9[1] <= wide(qa8[2]);
    distance10 <= qq9[0] + qq9[1];
    normal10 <= nn9[0] + nn9[1];
    facing10 <= -(nq9[0] + nq9[1]);
    along10 <= -(qa9[0] + qa9[1]);
  end
  kv_delay #(.W(76), .N(6)) d_dot (.clk, .d({facing10, along10}), .q({facing16, along16}));

  logic signed [5:0] kd16, kn16;
  logic [17:0] rd16, rn16, rd19, rn22, rd17;
  kv_inverse_root root_d (.clk, .v(distance10), .k(kd16), .r(rd16));
  kv_inverse_root root_n (.clk, .v(normal10), .k(kn16), .r(rn16));
  kv_delay #(.W(18), .N(1)) d_rd17 (.clk, .d(rd16), .q(rd17));
  kv_delay #(.W(18), .N(2)) d_rd (.clk, .d(rd17), .q(rd19));
  kv_delay #(.W(18), .N(6)) d_rn (.clk, .d(rn16), .q(rn22));

  // facing / (|q| |n|)
  logic [5:0] by17;
  logic [2:0] by18;
  logic signed [61:0] facing17, facing18;
  logic signed [26:0] facing19;
  logic signed [45:0] p22, p25;
  logic [16:0] diffuse26, diffuse37;
  always_ff @(posedge clk) begin
    by17 <= 6'(kd16 + kn16 + 6'sd16);
    facing17 <= {facing16, 24'b0};
    facing18 <= facing17 >>> {by17[5:3], 3'b0};
    by18 <= by17[2:0];
    facing19 <= 27'(facing18 >>> by18);
    diffuse26 <= p25[45:41] != '0 ? 17'd65536 : p25[41:25];
  end
  kv_mul #(.AW(27), .BW(19)) by_rd (.clk, .a(facing19), .b({1'b0, rd19}), .p(p22));
  kv_mul #(.AW(27), .BW(19)) by_rn (.clk, .a(p22[43:17]), .b({1'b0, rn22}), .p(p25));
  kv_delay #(.W(17), .N(11)) d_diffuse (.clk, .d(diffuse26), .q(diffuse37));

  // The curve over the distance
  logic signed [17:0] radial16, radial33;
  kv_lut radial (
    .clk, .we(lut_we && lut_table == LUT_RADIAL), .waddr(lut_addr), .wdata(lut_data), .bank(shade.radial_bank),
    .x(distance10[31:16]), .y(radial16)
  );
  kv_delay #(.W(18), .N(17)) d_radial (.clk, .d(radial16), .q(radial33));

  // The cone
  logic signed [19:0] along17;
  logic signed [38:0] p20;
  logic signed [20:0] inside21;
  logic signed [45:0] p25s;
  logic [16:0] cone26;
  logic [15:0] edge27;
  logic signed [17:0] spot33;
  logic signed [35:0] p36;
  logic signed [17:0] radial36, curve37;
  logic outside22, outside26, outside27, outside40;
  always_ff @(posedge clk) begin
    along17 <= 20'(along16 >>> 5'(kd16 + 6'sd8));
    inside21 <= 21'($signed(p20[38:17])) - 21'($signed(st[ST_SPOT_COS][17:0]));
    outside22 <= inside21 <= 0;
    cone26 <= p25s[45:26] != '0 ? 17'd65536 : p25s[26:10];
    edge27 <= 16'(17'd65536 - cone26);
    outside27 <= outside26 || cone26 == '0;
    curve37 <= shade.spot ? p36[33:16] : radial36;
  end
  kv_delay #(.W(1), .N(4)) d_o26 (.clk, .d(outside22), .q(outside26));
  kv_delay #(.W(1), .N(13)) d_o40 (.clk, .d(outside27), .q(outside40));
  kv_mul #(.AW(20), .BW(19)) angle (.clk, .a(along17), .b({1'b0, rd17}), .p(p20));
  kv_mul #(.AW(21), .BW(25), .LAT(4)) cone (.clk, .a(inside21), .b({1'b0, st[ST_SPOT_SCALE][23:0]}), .p(p25s));
  kv_lut spot (
    .clk, .we(lut_we && lut_table == LUT_SPOT), .waddr(lut_addr), .wdata(lut_data), .bank(shade.spot_bank), .x(edge27), .y(spot33)
  );
  kv_mul both (.clk, .a(radial33), .b(spot33), .p(p36));
  kv_delay #(.W(18), .N(3)) d_radial2 (.clk, .d(radial33), .q(radial36));

  logic signed [35:0] p40;
  logic dark11, dark40;
  kv_mul amount (.clk, .a({1'b0, diffuse37}), .b(curve37), .p(p40));
  kv_delay #(.W(1), .N(29)) d_dark (.clk, .d(dark11), .q(dark40));
  always_ff @(posedge clk) begin
    dark11 <= distance10[37:32] != '0 || facing10 <= 0;
    light41 <= !shade.light || dark40 || (shade.spot && outside40) ? 17'd0 : p40[32:16];
  end
endmodule
