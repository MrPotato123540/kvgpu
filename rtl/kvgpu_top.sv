// SPDX-License-Identifier: Apache-2.0
// The GPU: AXI4-Lite registers in, one 128-bit AXI4 master to the memory, one
// interrupt. One clock. docs/SPEC.md says what it does.
module kvgpu_top
  import kv_types_pkg::*, kvgpu_pkg::*;
#(
  parameter bit ILA = 1'b0, // mark the signals below for a logic analyser
  parameter int PIPES = 1,  // pixel pipelines, 1 or 2
  parameter int UNITS = 1   // vertex units, 1 or 2
) (
  input  logic         clk,
  input  logic         rst_n,
  // registers
  input  logic [11:0]  s_axil_awaddr,
  input  logic         s_axil_awvalid,
  output logic         s_axil_awready,
  input  logic [31:0]  s_axil_wdata,
  input  logic [3:0]   s_axil_wstrb,
  input  logic         s_axil_wvalid,
  output logic         s_axil_wready,
  output logic [1:0]   s_axil_bresp,
  output logic         s_axil_bvalid,
  input  logic         s_axil_bready,
  input  logic [11:0]  s_axil_araddr,
  input  logic         s_axil_arvalid,
  output logic         s_axil_arready,
  output logic [31:0]  s_axil_rdata,
  output logic [1:0]   s_axil_rresp,
  output logic         s_axil_rvalid,
  input  logic         s_axil_rready,
  output logic         irq,
  // memory
  output logic [3:0]   m_axi_arid,
  output logic [39:0]  m_axi_araddr,
  output logic [7:0]   m_axi_arlen,
  output logic [2:0]   m_axi_arsize,
  output logic [1:0]   m_axi_arburst,
  output logic [3:0]   m_axi_arcache,
  output logic [2:0]   m_axi_arprot,
  output logic         m_axi_arvalid,
  input  logic         m_axi_arready,
  input  logic [3:0]   m_axi_rid,
  input  logic [127:0] m_axi_rdata,
  input  logic [1:0]   m_axi_rresp,
  input  logic         m_axi_rlast,
  input  logic         m_axi_rvalid,
  output logic         m_axi_rready,
  output logic [3:0]   m_axi_awid,
  output logic [39:0]  m_axi_awaddr,
  output logic [7:0]   m_axi_awlen,
  output logic [2:0]   m_axi_awsize,
  output logic [1:0]   m_axi_awburst,
  output logic [3:0]   m_axi_awcache,
  output logic [2:0]   m_axi_awprot,
  output logic         m_axi_awvalid,
  input  logic         m_axi_awready,
  output logic [127:0] m_axi_wdata,
  output logic [15:0]  m_axi_wstrb,
  output logic         m_axi_wlast,
  output logic         m_axi_wvalid,
  input  logic         m_axi_wready,
  input  logic [3:0]   m_axi_bid,
  input  logic [1:0]   m_axi_bresp,
  input  logic         m_axi_bvalid,
  output logic         m_axi_bready
);
  assign m_axi_arsize = 3'd4;
  assign m_axi_awsize = 3'd4;
  assign m_axi_arburst = 2'b01;
  assign m_axi_awburst = 2'b01;
  assign m_axi_arcache = 4'b0011;  // normal, not cached
  assign m_axi_awcache = 4'b0011;
  assign m_axi_arprot = 3'b010;
  assign m_axi_awprot = 3'b010;
  assign m_axi_awid = 4'd0;
  assign m_axi_wstrb = 16'hffff;

  //--------------------------------------------------------------------
  // Reset. CTRL.RESET waits until the bus is quiet, so that no answer of the
  // memory arrives in a unit that has forgotten its question.
  //--------------------------------------------------------------------
  logic rst, core_rst, soft_reset, stopping, no_bus, read_idle, write_idle, tile_busy, tile_stores;
  logic [3:0] rst_count;
  // Copies for the units, so that no wire has to cross the whole chip. They come
  // one clock later than core_rst, which holds the bus and the errors back.
  (* dont_touch = "true" *) logic cmd_rst, geometry_rst, pixel_rst, tile_rst;
  always_ff @(posedge clk) {cmd_rst, geometry_rst, pixel_rst, tile_rst} <= {4{core_rst}};
  assign no_bus = stopping || rst_count != '0 || core_rst;  // no gap before the units are reset
  always_ff @(posedge clk) begin
    rst <= !rst_n;
    if (rst) begin
      stopping <= 1'b0;
      rst_count <= 4'd15;
      core_rst <= 1'b1;
    end else begin
      if (soft_reset) stopping <= 1'b1;
      else if (stopping && read_idle && write_idle && !tile_stores) begin
        stopping <= 1'b0;
        rst_count <= 4'd15;
      end else if (rst_count != '0) rst_count <= rst_count - 4'd1;
      core_rst <= rst_count != '0;
    end
  end

  //--------------------------------------------------------------------
  // Registers and commands
  //--------------------------------------------------------------------
  logic enable, busy, cmd_busy, fence_we, fence_irq, error_we, error;
  logic [31:0] ring_base, ring_size, head, tail, timeout, fence_value, error_info;
  logic [3:0] error_code;
  logic [12:0][4:0] events;
  assign busy = cmd_busy || stopping || rst_count != '0;
  kv_csr csr (
    .clk, .rst, .awaddr(s_axil_awaddr), .awvalid(s_axil_awvalid), .awready(s_axil_awready), .wdata(s_axil_wdata),
    .wstrb(s_axil_wstrb), .wvalid(s_axil_wvalid), .wready(s_axil_wready), .bresp(s_axil_bresp), .bvalid(s_axil_bvalid),
    .bready(s_axil_bready), .araddr(s_axil_araddr), .arvalid(s_axil_arvalid), .arready(s_axil_arready), .rdata(s_axil_rdata),
    .rresp(s_axil_rresp), .rvalid(s_axil_rvalid), .rready(s_axil_rready), .irq,
    .enable, .reset(soft_reset), .ring_base, .ring_size, .tail, .timeout, .head, .busy, .fence_we, .fence_value, .fence_irq,
    .error_we(error_we && !soft_reset && !stopping && rst_count == '0), .error_code_in(error_code), .error_info_in(error_info), .error, .events
  );

  localparam int CMD = 0, INDEX = 1, TILE = 2, VERTEX = 3, TEXTURE = 3 + UNITS;
  localparam int CLIENTS = 3 + UNITS + PIPES;
  logic [CLIENTS-1:0] req_valid, req_ready, rsp_valid;
  logic [CLIENTS-1:0][35:0] req_addr;
  logic [CLIENTS-1:0][3:0] req_len;
  logic [127:0] rsp_data;

  logic [127:0][31:0] st;
  logic state_we, lut_we, draw, draw_ready, draw_idle, tile, flush, flushing;
  logic [6:0] state_addr;
  logic [31:0] state_data, lut_data;
  lut_e lut_table;
  logic [9:0] lut_addr;
  logic [23:0] draw_count;
  logic [1:0] tile_kind;
  logic [3:0] tile_flags;
  logic cmd_error, index_error, read_error, write_error;
  logic [3:0] cmd_code;
  logic [31:0] cmd_info, read_error_addr, write_error_addr;
  logic [15:0] error_index;
  kv_cmd cmd (
    .clk, .rst(cmd_rst), .reset_head(rst || soft_reset), .enable(enable && !stopping), .halted(error), .ring_base, .ring_size, .tail, .timeout,
    .head, .busy(cmd_busy), .fence_we, .fence_value, .fence_irq, .error(cmd_error), .error_code(cmd_code), .error_info(cmd_info),
    .req_valid(req_valid[CMD]), .req_ready(req_ready[CMD]), .req_addr(req_addr[CMD]), .req_len(req_len[CMD]),
    .rsp_valid(rsp_valid[CMD]), .rsp_data, .st, .state_we, .state_addr, .state_data, .lut_we, .lut_table, .lut_addr, .lut_data,
    .draw, .draw_ready, .draw_count, .draw_idle, .tile, .tile_kind, .tile_flags, .tile_busy, .writes_idle(write_idle), .flush, .flushing
  );
  always_ff @(posedge clk) begin
    error_we <= !core_rst && (cmd_error || index_error || read_error || write_error);
    if (index_error) begin
      error_code <= ERR_INDEX;
      error_info <= {16'b0, error_index};
    end else if (read_error || write_error) begin
      error_code <= ERR_BUS;
      error_info <= read_error ? read_error_addr : write_error_addr;
    end else begin
      error_code <= cmd_code;
      error_info <= cmd_info;
    end
  end

  //--------------------------------------------------------------------
  // Drawing
  //--------------------------------------------------------------------
  values_bus_t values;
  edges_t edges;
  slot_t tri_slot;
  logic tri_valid, tri_ready, free;
  logic count_vertex, count_triangle, count_setup, count_raster;
  logic [PIPES-1:0] count_fragment, count_shaded, count_written, count_texel, count_miss, count_stall_tex;
  assign req_len[INDEX][3:2] = 2'b0;
  logic [1:0] vertex_len;
  assign req_len[VERTEX+:UNITS] = {UNITS{2'b0, vertex_len}};
  logic [PIPES-1:0][1:0] tex_len;
  for (genvar p = 0; p < PIPES; p++) begin : g_tex_len
    assign req_len[TEXTURE+p] = {2'b0, tex_len[p]};
  end
  kv_geom #(.UNITS(UNITS)) geometry (
    .clk, .rst(geometry_rst), .st, .state_we, .state_addr, .state_data, .forget(flush), .start(draw), .start_ready(draw_ready),
    .start_count(draw_count), .index_error, .error_index, .idle(draw_idle),
    .index_req_valid(req_valid[INDEX]), .index_req_ready(req_ready[INDEX]), .index_req_addr(req_addr[INDEX]),
    .index_req_len(req_len[INDEX][1:0]), .index_rsp_valid(rsp_valid[INDEX]),
    .vertex_req_valid(req_valid[VERTEX+:UNITS]), .vertex_req_ready(req_ready[VERTEX+:UNITS]), .vertex_req_addr(req_addr[VERTEX+:UNITS]),
    .vertex_req_len(vertex_len), .vertex_rsp_valid(rsp_valid[VERTEX+:UNITS]),
    .rsp_data, .values, .tri_valid, .tri_ready, .edges, .tri_slot, .free, .count_vertex, .count_triangle, .count_setup
  );

  logic t_color_re, t_depth_re;
  logic [15:0] t_raddr, t_waddr, t_color_we;
  logic [3:0] t_depth_we;
  logic [127:0] t_color_wdata;
  logic [95:0] t_depth_wdata;
  logic [PIPES-1:0] p_color_re, p_depth_re;
  logic [PIPES-1:0][15:0] p_color_raddr, p_depth_raddr, p_color_waddr, p_depth_waddr, p_color_we;
  logic [PIPES-1:0][3:0] p_depth_we;
  logic [PIPES-1:0][127:0] p_color_wdata, color_rdata;
  logic [PIPES-1:0][95:0] p_depth_wdata, depth_rdata;
  kv_pixel #(.PIPES(PIPES)) pixels (
    .clk, .rst(pixel_rst), .st, .lut_we, .lut_table, .lut_addr, .lut_data, .flush, .flushing, .values, .tri_valid, .tri_ready, .edges,
    .tri_slot, .free, .color_re(p_color_re), .color_raddr(p_color_raddr), .color_rdata, .color_we(p_color_we),
    .color_waddr(p_color_waddr), .color_wdata(p_color_wdata), .depth_re(p_depth_re), .depth_raddr(p_depth_raddr), .depth_rdata,
    .depth_we(p_depth_we), .depth_waddr(p_depth_waddr), .depth_wdata(p_depth_wdata),
    .req_valid(req_valid[TEXTURE+:PIPES]), .req_ready(req_ready[TEXTURE+:PIPES]), .req_addr(req_addr[TEXTURE+:PIPES]), .req_len(tex_len),
    .rsp_valid(rsp_valid[TEXTURE+:PIPES]), .rsp_data, .count_raster, .count_fragment, .count_shaded, .count_written, .count_texel, .count_miss,
    .count_stall_tex
  );

  logic write_valid, write_ready, data_valid, data_ready;
  logic [35:0] write_addr;
  logic [3:0] write_len;
  logic [127:0] write_data;
  kv_tile tiles (
    .clk, .rst(tile_rst), .st, .start(tile), .kind(tile_kind), .do_color(tile_flags[0]), .do_depth(tile_flags[1]), .linear(tile_flags[2]),
    .swap_rb(tile_flags[3]), .busy(tile_busy), .stores(tile_stores), .color_re(t_color_re), .depth_re(t_depth_re), .raddr(t_raddr),
    .color_rdata({color_rdata[PIPES-1][127:64], color_rdata[0][63:0]}), .depth_rdata({depth_rdata[PIPES-1][95:48], depth_rdata[0][47:0]}),
    .color_we(t_color_we), .depth_we(t_depth_we), .waddr(t_waddr), .color_wdata(t_color_wdata),
    .depth_wdata(t_depth_wdata), .read_valid(req_valid[TILE]), .read_ready(req_ready[TILE]), .read_addr(req_addr[TILE]),
    .read_len(req_len[TILE]), .rsp_valid(rsp_valid[TILE]), .rsp_data, .write_valid, .write_ready, .write_addr, .write_len,
    .data_valid, .data_ready, .data(write_data)
  );
  // Tile operations only run while nothing is drawn. Their last write comes
  // one clock after `tile_busy` falls.
  logic tile_owns;
  always_ff @(posedge clk) tile_owns <= tile || tile_busy;
  // Several ports: a tile operation goes to all of them alike.
  kv_fbmem #(.PORTS(PIPES)) fbmem (
    .clk,
    .color_re(tile_owns ? {PIPES{t_color_re}} : p_color_re), .color_raddr(tile_owns ? {PIPES{t_raddr}} : p_color_raddr), .color_rdata,
    .color_we(tile_owns ? {PIPES{t_color_we}} : p_color_we), .color_waddr(tile_owns ? {PIPES{t_waddr}} : p_color_waddr),
    .color_wdata(tile_owns ? {PIPES{t_color_wdata}} : p_color_wdata),
    .depth_re(tile_owns ? {PIPES{t_depth_re}} : p_depth_re), .depth_raddr(tile_owns ? {PIPES{t_raddr}} : p_depth_raddr), .depth_rdata,
    .depth_we(tile_owns ? {PIPES{t_depth_we}} : p_depth_we), .depth_waddr(tile_owns ? {PIPES{t_waddr}} : p_depth_waddr),
    .depth_wdata(tile_owns ? {PIPES{t_depth_wdata}} : p_depth_wdata)
  );

  //--------------------------------------------------------------------
  // Memory
  //--------------------------------------------------------------------
  kv_axi_read #(.N(CLIENTS)) reader (
    .clk, .rst, .hold(no_bus), .idle(read_idle), .req_valid, .req_ready, .req_addr, .req_len, .rsp_valid, .rsp_data,
    .error(read_error), .error_addr(read_error_addr), .arid(m_axi_arid), .araddr(m_axi_araddr), .arlen(m_axi_arlen),
    .arvalid(m_axi_arvalid), .arready(m_axi_arready), .rid(m_axi_rid), .rdata(m_axi_rdata), .rresp(m_axi_rresp), .rlast(m_axi_rlast),
    .rvalid(m_axi_rvalid), .rready(m_axi_rready)
  );
  kv_axi_write writer (
    .clk, .rst, .idle(write_idle), .req_valid(write_valid && !core_rst && rst_count == '0), .req_ready(write_ready), .req_addr(write_addr), .req_len(write_len),
    .data_valid, .data_ready, .data(write_data), .error(write_error), .error_addr(write_error_addr),
    .awaddr(m_axi_awaddr), .awlen(m_axi_awlen), .awvalid(m_axi_awvalid), .awready(m_axi_awready), .wdata(m_axi_wdata),
    .wlast(m_axi_wlast), .wvalid(m_axi_wvalid), .wready(m_axi_wready), .bresp(m_axi_bresp), .bvalid(m_axi_bvalid), .bready(m_axi_bready)
  );

  // PERF_VERTICES and what follows
  logic pixels_empty;
  assign pixels_empty = !count_raster && !tri_valid;
  assign events = {
    m_axi_wvalid && m_axi_wready ? 5'd1 : 5'd0,   // AXI_WRITE
    m_axi_rvalid ? 5'd1 : 5'd0,                   // AXI_READ
    5'(!draw_idle && pixels_empty),               // STALL_GEOM
    5'(count_stall_tex != '0), 5'($countones(count_miss)), 5'($countones(count_texel)), 5'($countones(count_written)),
    5'($countones(count_shaded)), 5'($countones(count_fragment)),
    5'(count_raster), 5'(count_setup), 5'(count_triangle), 5'(count_vertex)
  };
  // Signals that show where the GPU waits, for an ILA core in Vivado.
  if (ILA) begin : g_ila
    (* mark_debug = "true" *) logic [31:0] probe;
    always_ff @(posedge clk)
      probe <= {
        cmd_busy, stopping, error, draw, draw_ready, draw_idle, tile, tile_busy, flush, flushing, read_idle, write_idle,
        tri_valid, tri_ready, free, count_raster, count_fragment[0], count_shaded[0], count_written[0], count_miss[0], count_stall_tex[0], count_vertex,
        m_axi_arvalid, m_axi_arready, m_axi_rvalid, m_axi_rlast, m_axi_awvalid, m_axi_awready, m_axi_wvalid, m_axi_wready, m_axi_bvalid, irq
      };
  end
  logic unused;
  assign unused = &m_axi_bid;
endmodule
