// The fragment equations: interpolated values and texels in, an RGBA8 color or
// the mark that the pixel is dropped out. One pixel per clock, FRAG_LAT clocks.
// docs/SPEC.md, section 8. A number behind a name is the clock at which it is
// there, the input is at 0.
module kv_frag
  import kv_types_pkg::*, kvgpu_pkg::*;
(
  input  logic                             clk,
  input  logic                             rst,
  input  logic       [127:0][31:0]         st,
  input  logic                             lut_we,
  input  lut_e                             lut_table,
  input  logic       [9:0]                 lut_addr,
  input  logic       [31:0]                lut_data,
  input  logic                             tri_we,
  input  slot_t                            tri_slot,
  input  attribute_t [ATTRIBUTES-1:0]      tri_a,
  input  logic                             in_valid,
  input  pixel_t                           in,
  input  values_t                          in_v,
  input  logic       [3:0][12:0]           in_t0,
  input  logic       [3:0][12:0]           in_t1,
  output logic                             out_valid,
  output shaded_t                          out
);
  shade_t shade;
  assign shade = st[ST_SHADE];
  logic lit, mixing;
  assign lit = shade.mode == MODE_LIT;
  assign mixing = shade.mode == MODE_BLEND;

  //--------------------------------------------------------------------
  // Attributes as fixed point numbers
  //--------------------------------------------------------------------
  function automatic logic [17:0] limit18(logic signed [44:0] v);
    return v < -45'sd131072 ? 18'h20000 : v > 45'sd131071 ? 18'h1ffff : v[17:0];
  endfunction
  function automatic logic [14:0] limit15(logic signed [41:0] v);
    return v < 0 ? 15'd0 : v > 42'sd32767 ? 15'h7fff : v[14:0];
  endfunction
  function automatic logic [15:0] limit16(logic signed [42:0] v);
    return v < 0 ? 16'd0 : v > 43'sd65535 ? 16'hffff : v[15:0];
  endfunction
  logic signed [8:0] scale_read[ATTRIBUTES], scale1[ATTRIBUTES];
  logic signed [26:0] v1[ATTRIBUTES];
  for (genvar i = 0; i < ATTRIBUTES; i++) begin : g_scale
    if ((i >= AT_QX && i < AT_NX) || i >= AT_R) begin : g_used
      kv_slots #(.W(9)) ram (.clk, .we(tri_we), .waddr(tri_slot), .d(tri_a[i].e), .raddr(in.slot), .q(scale_read[i]));
    end else begin : g_unused
      assign scale_read[i] = '0;
    end
    always_ff @(posedge clk) begin
      scale1[i] <= scale_read[i];
      v1[i] <= in_v[i];
    end
  end
  logic [2:0][17:0] q5, n5;
  logic [3:0][14:0] vertex5;
  logic [15:0] fog5;
  for (genvar i = 0; i < 3; i++) begin : g_light_vector
    logic signed [44:0] q4;
    kv_scale #(.FRAC(16), .OUTW(18)) s (.clk, .v(v1[AT_QX+i]), .e(scale1[AT_QX+i]), .q(q4));
    always_ff @(posedge clk) q5[i] <= limit18(q4);
    kv_delay #(.W(18), .N(5)) n (.clk, .d(in_v[AT_NX+i][25:8]), .q(n5[i]));
  end
  for (genvar i = 0; i < 4; i++) begin : g_vertex_color
    logic signed [41:0] c4;
    kv_scale #(.FRAC(12), .OUTW(15)) s (.clk, .v(v1[AT_R+i]), .e(scale1[AT_R+i]), .q(c4));
    always_ff @(posedge clk) vertex5[i] <= limit15(c4);
  end
  logic signed [42:0] fog4;
  kv_scale #(.FRAC(16), .OUTW(16)) s_fog (.clk, .v(v1[AT_FOG]), .e(scale1[AT_FOG]), .q(fog4));
  always_ff @(posedge clk) fog5 <= limit16(fog4);

  //--------------------------------------------------------------------
  // Material color, fog and light
  //--------------------------------------------------------------------
  logic [3:0][12:0] t0_6, t1_6;
  logic [3:0][14:0] factor6, c10;
  logic drop10;
  kv_delay #(.W(104), .N(6)) d_t (.clk, .d({in_t1, in_t0}), .q({t1_6, t0_6}));
  for (genvar i = 0; i < 4; i++) begin : g_material
    logic signed [29:0] p9;
    logic [16:0] c9;
    always_ff @(posedge clk) begin
      factor6[i] <= shade.vertex_color ? vertex5[i] : st[ST_COLOR+7'(i/2)][16*(i%2)+:15];
      c10[i] <= c9[16:15] != '0 ? 15'h7fff : c9[14:0];
    end
    kv_mul #(.AW(14), .BW(16)) m (.clk, .a({1'b0, t0_6[i]}), .b({1'b0, factor6[i]}), .p(p9));
    assign c9 = 17'((29'(p9[27:0]) + 29'd2048) >> 12);
  end
  kv_delay #(.W(1), .N(4)) d_kill (
    .clk, .d((shade.kill_tex0 && t0_6[3] < 13'd2048) || (shade.kill_tex1 && t1_6[3] < 13'd2048)), .q(drop10)
  );

  logic signed [17:0] fog11;
  logic [16:0] fog12;
  kv_lut fog (
    .clk, .we(lut_we && lut_table == LUT_FOG), .waddr(lut_addr), .wdata(lut_data), .bank(shade.fog_bank), .x(fog5), .y(fog11)
  );
  always_ff @(posedge clk) fog12 <= shade.fog ? fog11[16:0] : 17'd0;

  logic [16:0] light41;
  kv_light light (.clk, .st, .lut_we, .lut_table, .lut_addr, .lut_data, .q5, .n5, .light41);

  //--------------------------------------------------------------------
  // LIT: ambient and light, emission, fog
  //--------------------------------------------------------------------
  logic [2:0][14:0] c45;
  logic [16:0] fog51;
  logic [2:0][16:0] v55;
  kv_delay #(.W(45), .N(35)) d_c45 (.clk, .d(c10[2:0]), .q(c45));
  kv_delay #(.W(17), .N(39)) d_fog (.clk, .d(fog12), .q(fog51));
  for (genvar i = 0; i < 3; i++) begin : g_lit
    logic signed [35:0] p44;
    logic signed [32:0] p48;
    logic signed [30:0] glow9;
    logic [17:0] arriving, sum;
    logic [19:0] material;
    logic [15:0] arriving45, v49, v50, v51;
    logic [16:0] glow10, glow49;
    logic signed [17:0] toward51;
    logic signed [36:0] p54;
    kv_mul lm (.clk, .a({1'b0, light41}), .b({2'b0, st[ST_LIGHT+7'(i/2)][16*(i%2)+:16]}), .p(p44));
    assign arriving = {2'b0, st[ST_AMBIENT+7'(i/2)][16*(i%2)+:16]} + p44[33:16];
    kv_mul #(.AW(17), .BW(16)) cm (.clk, .a({1'b0, arriving45}), .b({1'b0, c45[i]}), .p(p48));
    assign material = 20'((32'(p48[30:0]) + 32'd2048) >> 12);
    kv_mul #(.AW(14), .BW(17)) gm (.clk, .a({1'b0, t1_6[i]}), .b({1'b0, st[ST_EMISSION][15:0]}), .p(glow9));
    kv_delay #(.W(17), .N(39)) d_glow (.clk, .d(glow10), .q(glow49));
    assign sum = {2'b0, v49} + {1'b0, glow49};
    kv_mul #(.AW(18), .BW(19)) fm (.clk, .a(toward51), .b({2'b0, fog51}), .p(p54));
    logic [15:0] v54;
    kv_delay #(.W(16), .N(3)) d_v (.clk, .d(v51), .q(v54));
    always_ff @(posedge clk) begin
      arriving45 <= arriving[17:16] != '0 ? 16'hffff : arriving[15:0];
      glow10 <= 17'((30'(glow9[28:0]) + 30'd2048) >> 12);
      v49 <= material[19:16] != '0 ? 16'hffff : material[15:0];
      v50 <= shade.emission && sum[17:16] != '0 ? 16'hffff : shade.emission ? sum[15:0] : v49;
      v51 <= v50;
      toward51 <= $signed({5'b0, st[ST_FOG_COLOR+7'(i/2)][16*(i%2)+:13]}) - $signed({2'b0, v50});
      v55[i] <= 17'($signed({21'b0, v54}) + ((p54 + 37'sd32768) >>> 16));
    end
  end

  //--------------------------------------------------------------------
  // Gamma, opacity, 8 bits
  //--------------------------------------------------------------------
  logic [12:0] opacity, a16, rest17, a63, rest66;
  logic [16:0] clear12;
  logic signed [31:0] p15;
  assign opacity = st[ST_OPACITY][12:0] > 13'd4096 ? 13'd4096 : st[ST_OPACITY][12:0];
  always_ff @(posedge clk) begin
    clear12 <= 17'd65536 - (shade.fog ? fog11[16:0] : 17'd0);
    a16 <= 13'((p15 + 32'sd32768) >>> 16);
    rest17 <= shade.mix == MIX_TO_ONE ? 13'd4096 - a16 : shade.mix == MIX_TO_HALF ? (13'd4096 - a16) >> 1 : 13'd0;
  end
  kv_mul #(.AW(14), .BW(18)) om (.clk, .a({1'b0, opacity}), .b({1'b0, clear12}), .p(p15));
  kv_delay #(.W(13), .N(47)) d_a (.clk, .d(a16), .q(a63));
  kv_delay #(.W(13), .N(49)) d_rest (.clk, .d(rest17), .q(rest66));

  logic [2:0][14:0] c55;
  logic [14:0] alpha63;
  logic [3:0][12:0] c68;
  logic drop11, drop69;
  logic [31:0] rgba69;
  pixel_t p69;
  kv_delay #(.W(45), .N(10)) d_c55 (.clk, .d(c45), .q(c55));
  kv_delay #(.W(15), .N(53)) d_alpha (.clk, .d(c10[3]), .q(alpha63));
  always_ff @(posedge clk) drop11 <= drop10 || (shade.kill_alpha && c10[3] < 15'd41);
  kv_delay #(.W(1), .N(FRAG_LAT - 11)) d_drop (.clk, .d(drop11), .q(drop69));
  function automatic logic [12:0] to_one(logic [16:0] v);
    return v > 17'd4096 ? 13'd4096 : v[12:0];
  endfunction
  for (genvar i = 0; i < 3; i++) begin : g_out
    logic [12:0] g56, g62, g63, g66, c67;
    logic signed [17:0] curve62;
    logic signed [27:0] p66;
    kv_lut #(.LOG2(8)) gamma (
      .clk, .we(lut_we && lut_table == LUT_GAMMA), .waddr(lut_addr[7:0]), .wdata(lut_data), .bank(2'b0),
      .x({g56[12] ? 12'hfff : g56[11:0], 4'b0}), .y(curve62)
    );
    kv_delay #(.W(13), .N(6)) d_g (.clk, .d(g56), .q(g62));
    kv_delay #(.W(13), .N(3)) d_g66 (.clk, .d(g63), .q(g66));
    kv_mul #(.AW(14), .BW(14)) m (.clk, .a({1'b0, g63}), .b({1'b0, a63}), .p(p66));
    always_ff @(posedge clk) begin
      g56 <= to_one(lit ? v55[i] : {2'b0, c55[i]});
      g63 <= shade.gamma ? 13'((curve62 + 18'sd8) >>> 4) : g62;
      c67 <= mixing && shade.mix != MIX_ALPHA_ONLY ? 13'((p66 + 28'sd2048) >>> 12) + rest66 : g66;
      c68[i] <= to_one({4'b0, c67});
    end
  end
  logic signed [29:0] pa66;
  logic [14:0] alpha66, alpha67;
  kv_mul #(.AW(16), .BW(14)) am (.clk, .a({1'b0, alpha63}), .b({1'b0, a63}), .p(pa66));
  kv_delay #(.W(15), .N(3)) d_alpha2 (.clk, .d(alpha63), .q(alpha66));
  always_ff @(posedge clk) begin
    alpha67 <= shade.opaque ? 15'd4096 : mixing && (shade.mix == MIX_ALPHA_ONLY || shade.mix == MIX_SCALE_ALL)
        ? 15'((pa66 + 30'sd2048) >>> 12) : alpha66;
    c68[3] <= to_one({2'b0, alpha67});
    for (int i = 0; i < 4; i++) rgba69[8*i+:8] <= 8'(({c68[i], 8'b0} - {8'b0, c68[i]} + 21'd2048) >> 12);
  end
  assign out = {p69, drop69, rgba69};
  kv_delay #(.W($bits(pixel_t)), .N(FRAG_LAT)) d_p (.clk, .d(in), .q(p69));
  kv_valid #(.N(FRAG_LAT)) d_valid (.clk, .rst, .d(in_valid), .q(out_valid));
endmodule
