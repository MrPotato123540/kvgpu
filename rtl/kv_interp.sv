// Perspective correct attributes and the mip level of a pixel, INTERP_LAT
// clocks, one pixel per clock. docs/SPEC.md, sections 6 and 7. The comments
// give the clock at which a register holds its value, the input is at 0.
module kv_interp
  import kv_types_pkg::*, kv_mini_pkg::*;
(
  input  logic                             clk,
  input  logic                             rst,
  input  logic                             tri_we,
  input  slot_t                            tri_slot,
  input  weights_t                         tri_weights,
  input  attribute_t     [ATTRIBUTES-1:0]  tri_a,
  input  logic           [11:0]            tex0_w,     // size - 1
  input  logic           [11:0]            tex0_h,
  input  logic                             in_valid,
  input  pixel_t                           in,
  input  logic           [2:0][42:0]       in_e,
  output logic                             out_valid,
  output pixel_t                           out,
  output values_t                          out_v,
  output logic signed    [11:0]            out_lod     // 1/64 levels
);
  // The slot at the clocks that read triangle values.
  slot_t slot[INTERP_LAT+1];
  assign slot[0] = in.slot;
  always_ff @(posedge clk) for (int i = 1; i <= INTERP_LAT; i++) slot[i] <= slot[i-1];

  //--------------------------------------------------------------------
  // Barycentric weights
  //--------------------------------------------------------------------
  logic [2:0][23:0] q_read, q1;
  logic [2:0][42:0] e1;
  kv_slots #(.W(72)) q_ram (.clk, .we(tri_we), .waddr(tri_slot), .d(tri_weights.q), .raddr(slot[0]), .q(q_read));
  always_ff @(posedge clk) begin
    q1 <= q_read;
    e1 <= in_e;
  end
  logic signed [68:0] n5[3];
  for (genvar i = 0; i < 3; i++) begin : g_n
    kv_mul #(.AW(44), .BW(25), .LAT(4)) m (.clk, .a({1'b0, e1[i]}), .b({1'b0, q1[i]}), .p(n5[i]));
  end
  logic [68:0] s6, s7, n16, n26, n17, n27;
  always_ff @(posedge clk) begin
    s6 <= n5[0] + n5[1];
    {n16, n26} <= {n5[1], n5[2]};
    s7 <= s6 + n26;
    {n17, n27} <= {n16, n26};
  end
  logic [24:0] s10, n110, n210, n120, n220;
  logic [6:0] top10;
  kv_normalize normalize (.clk, .s(s7), .n1(n17), .n2(n27), .ns(s10), .nn1(n110), .nn2(n210), .top(top10));
  logic [25:0] r20;
  kv_recip recip (.clk, .x(s10), .y(r20));
  kv_delay #(.W(50), .N(10)) dn (.clk, .d({n110, n210}), .q({n120, n220}));
  logic signed [52:0] p24[2];
  kv_mul #(.AW(26), .BW(27), .LAT(4)) m1 (.clk, .a({1'b0, n120}), .b({1'b0, r20}), .p(p24[0]));
  kv_mul #(.AW(26), .BW(27), .LAT(4)) m2 (.clk, .a({1'b0, n220}), .b({1'b0, r20}), .p(p24[1]));
  logic [24:0] b25[2];
  logic [17:0] c26[2];
  always_ff @(posedge clk)
    for (int i = 0; i < 2; i++) begin
      b25[i] <= p24[i][52:49] != '0 ? 25'h1000000 : p24[i][49:25];
      c26[i] <= 18'((b25[i] + 25'd64) >> 7);
    end

  //--------------------------------------------------------------------
  // Attributes
  //--------------------------------------------------------------------
  logic signed [26:0] slope30[ATTRIBUTES];
  values_t v31;
  for (genvar i = 0; i < ATTRIBUTES; i++) begin : g_a
    localparam bit FINE = i < AT_NX;  // position and texture use all bits
    localparam int AT = FINE ? 25 : 26;
    localparam int SHIFT = FINE ? 24 : 17;
    localparam int CW = FINE ? 26 : 19;
    logic signed [24:0] m0_read, m1_read, m2_read, m0, m1_r, m2_r;
    logic signed [CW-1:0] w1, w2;
    logic signed [CW+24:0] p1, p2;
    kv_slots #(.W(50)) ram_m (
      .clk, .we(tri_we), .waddr(tri_slot), .d({tri_a[i].m1, tri_a[i].m2}), .raddr(slot[AT-1]), .q({m1_read, m2_read})
    );
    kv_slots #(.W(25)) ram_0 (.clk, .we(tri_we), .waddr(tri_slot), .d(tri_a[i].m0), .raddr(slot[29]), .q(m0_read));
    if (FINE) begin : g_fine
      assign w1 = {1'b0, b25[0]};
      assign w2 = {1'b0, b25[1]};
    end else begin : g_coarse
      assign w1 = {1'b0, c26[0]};
      assign w2 = {1'b0, c26[1]};
    end
    kv_mul #(.AW(CW), .BW(25), .LAT(29 - AT)) mul1 (.clk, .a(w1), .b(m1_r), .p(p1));
    kv_mul #(.AW(CW), .BW(25), .LAT(29 - AT)) mul2 (.clk, .a(w2), .b(m2_r), .p(p2));
    always_ff @(posedge clk) begin
      m1_r <= m1_read;
      m2_r <= m2_read;
      m0 <= m0_read;
      slope30[i] <= 27'(((CW + 26)'(p1) + (CW + 26)'(p2)) >>> SHIFT);
      v31[i] <= 27'(m0) + slope30[i];
    end
  end
  kv_delay #(.W($bits(values_t)), .N(INTERP_LAT - 31)) dv (.clk, .d(v31), .q(out_v));

  //--------------------------------------------------------------------
  // Mip level
  //--------------------------------------------------------------------
  typedef struct packed {
    logic signed [8:0] eu;
    logic signed [8:0] ev;
  } scale_t;
  scale_t e_read, e32;
  mini_t size[2];
  always_ff @(posedge clk) begin
    size[0] <= mini(1'b0, 12'sd0, 32'(tex0_w) + 32'd1, top_bit(32'(tex0_w) + 32'd1));
    size[1] <= mini(1'b0, 12'sd0, 32'(tex0_h) + 32'd1, top_bit(32'(tex0_h) + 32'd1));
    e32 <= e_read;
  end
  kv_slots #(.W(18)) ram_e (
    .clk, .we(tri_we), .waddr(tri_slot), .d({tri_a[AT_U].e, tri_a[AT_V].e}), .raddr(slot[31]), .q(e_read)
  );
  mini_t step33[2], scaled35[2];
  for (genvar i = 0; i < 2; i++) begin : g_step
    logic neg31, neg32;
    logic [26:0] m31, m32;
    logic [4:0] top32;
    always_ff @(posedge clk) begin
      neg31 <= slope30[i][26];
      m31 <= slope30[i][26] ? -slope30[i] : slope30[i];
      {neg32, m32} <= {neg31, m31};
      top32 <= top_bit(32'(m31));
      step33[i] <= mini(neg32, 12'(i == 0 ? e32.eu : e32.ev) - 12'sd23, 32'(m32), top32);
    end
    kv_mini_mul to_texels (.clk, .a(step33[i]), .b(size[i]), .q(scaled35[i]));
  end

  mini_t [1:0] gs_read, gs35;       // d(1/w): x, y
  mini_t [1:0][1:0] gt_read, gt37;  // d(uv/w): [x, y][u, v]
  kv_slots #(.W(50)) ram_s (
    .clk, .we(tri_we), .waddr(tri_slot), .d({tri_weights.gsy, tri_weights.gsx}), .raddr(slot[34]), .q(gs_read)
  );
  kv_slots #(.W(100)) ram_t (
    .clk, .we(tri_we), .waddr(tri_slot), .d({tri_weights.gvy, tri_weights.guy, tri_weights.gvx, tri_weights.gux}),
    .raddr(slot[36]), .q(gt_read)
  );
  always_ff @(posedge clk) begin
    gs35 <= gs_read;
    gt37 <= gt_read;
  end
  mini_t length45[2];
  for (genvar i = 0; i < 2; i++) begin : g_direction
    mini_t square42[2];
    for (genvar j = 0; j < 2; j++) begin : g_uv
      mini_t moved37, slope40;
      kv_mini_mul move (.clk, .a(scaled35[j]), .b(gs35[i]), .q(moved37));
      kv_mini_sub to_slope (.clk, .a(gt37[i][j]), .b(moved37), .q(slope40));
      kv_mini_mul square (.clk, .a(slope40), .b(slope40), .q(square42[j]));
    end
    mini_t minus;  // for a sum
    assign minus = {!square42[1].neg, square42[1].e, square42[1].m};
    kv_mini_sub total (.clk, .a(square42[0]), .b(minus), .q(length45[i]));
  end

  // round(64 log2(1 + (i + 1/2) / 64)), by repeated squaring
  function automatic logic [6:0] log2_entry(int i);
    longint x;
    int r;
    x = longint'(129 + 2 * i) << 24;
    r = 0;
    for (int k = 0; k < 7; k++) begin
      x = (x * x) >> 31;
      r = r * 2;
      if (x >= (longint'(1) << 32)) begin
        x = x >> 1;
        r = r + 1;
      end
    end
    return 7'((r + 1) >> 1);
  endfunction
  logic [6:0] log2_rom[64];
  initial for (int i = 0; i < 64; i++) log2_rom[i] = log2_entry(i);

  mini_t rho46;
  logic none47;
  logic signed [18:0] log47, lod48;
  logic signed [8:0] s_exp_read, s_exp10;
  logic signed [16:0] log_s11, log_s47;
  kv_slots #(.W(9)) ram_x (
    .clk, .we(tri_we), .waddr(tri_slot), .d(tri_weights.s_exp), .raddr(slot[9]), .q(s_exp_read)
  );
  kv_delay #(.W(17), .N(36)) dl (.clk, .d(log_s11), .q(log_s47));
  assign lod48 = (log47 >>> 1) - 19'(log_s47);
  always_ff @(posedge clk) begin
    s_exp10 <= s_exp_read;
    log_s11 <= ((17'(s_exp10) + $signed({10'b0, top10})) <<< 6) + $signed({10'b0, log2_rom[s10[23:18]]});
    rho46 <= mini_less(length45[0], length45[1]) ? length45[1] : length45[0];
    none47 <= rho46.m == '0;
    log47 <= ((19'(rho46.e) + 19'sd11) <<< 6) + $signed({12'b0, log2_rom[rho46.m[10:5]]});
    out_lod <= none47 || lod48 < -19'sd2048 ? 12'sh800 : lod48 > 19'sd2047 ? 12'sd2047 : lod48[11:0];
  end

  kv_delay #(.W($bits(pixel_t)), .N(INTERP_LAT)) dp (.clk, .d(in), .q(out));
  kv_valid #(.N(INTERP_LAT)) valid (.clk, .rst, .d(in_valid), .q(out_valid));
endmodule
