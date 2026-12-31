// SPDX-License-Identifier: Apache-2.0
// From triangles to the tile memory: the rasteriser and PIPES pixel pipelines.
// Two pipelines share the screen by columns, so a pixel always goes through the
// same one: its triangles stay in order, and each pipeline has the bank of the
// tile memory with its columns for itself.
module kv_pixel
  import kv_types_pkg::*, kvgpu_pkg::*;
#(
  parameter int PIPES = 1  // 1 or 2
) (
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,        // constant unless idle
  input  logic               lut_we,
  input  lut_e               lut_table,
  input  logic [9:0]         lut_addr,
  input  logic [31:0]        lut_data,
  input  logic               flush,     // forget textures
  output logic               flushing,
  input  values_bus_t        values,    // of a triangle, before its edges
  input  logic               tri_valid,
  output logic               tri_ready,
  input  edges_t             edges,
  input  slot_t              tri_slot,
  output logic               free,      // the oldest slot is empty again
  // tile memory, a port for each pipeline
  output logic [PIPES-1:0]        color_re,
  output logic [PIPES-1:0][15:0]  color_raddr,
  input  logic [PIPES-1:0][127:0] color_rdata,
  output logic [PIPES-1:0][15:0]  color_we,
  output logic [PIPES-1:0][15:0]  color_waddr,
  output logic [PIPES-1:0][127:0] color_wdata,
  output logic [PIPES-1:0]        depth_re,
  output logic [PIPES-1:0][15:0]  depth_raddr,
  input  logic [PIPES-1:0][95:0]  depth_rdata,
  output logic [PIPES-1:0][3:0]   depth_we,
  output logic [PIPES-1:0][15:0]  depth_waddr,
  output logic [PIPES-1:0][95:0]  depth_wdata,
  // texture reads
  output logic [PIPES-1:0]        req_valid,
  input  logic [PIPES-1:0]        req_ready,
  output logic [PIPES-1:0][35:0]  req_addr,
  output logic [PIPES-1:0][1:0]   req_len,
  input  logic [PIPES-1:0]        rsp_valid,
  input  logic [127:0]            rsp_data,
  // counters
  output logic                    count_raster,
  output logic [PIPES-1:0]        count_fragment,
  output logic [PIPES-1:0]        count_shaded,
  output logic [PIPES-1:0]        count_written,
  output logic [PIPES-1:0]        count_texel,
  output logic [PIPES-1:0]        count_miss,
  output logic [PIPES-1:0]        count_stall_tex
);
  logic [PIPES-1:0] pixel_valid, pixel_ready, pipe_flushing, pipe_free, have;
  pixel_t [PIPES-1:0] pixel;
  logic [PIPES-1:0][2:0][42:0] pixel_e;
  kv_raster #(.PIPES(PIPES)) rasteriser (
    .clk, .rst, .tri_valid, .tri_ready, .edges, .tri_slot,
    .out_valid(pixel_valid), .out_ready(pixel_ready), .out(pixel), .out_e(pixel_e), .walking(count_raster)
  );
  assign flushing = pipe_flushing != '0;

  for (genvar p = 0; p < PIPES; p++) begin : g_pipe
    kv_pipe pipe (
      .clk, .reset(rst), .st, .lut_write(lut_we), .lut_write_table(lut_table), .lut_write_addr(lut_addr), .lut_write_data(lut_data),
      .flush, .flushing(pipe_flushing[p]), .values,
      .in_valid(pixel_valid[p]), .in_ready(pixel_ready[p]), .in(pixel[p]), .in_e(pixel_e[p]), .free(pipe_free[p]),
      .color_re(color_re[p]), .color_raddr(color_raddr[p]), .color_rdata(color_rdata[p]), .color_we(color_we[p]),
      .color_waddr(color_waddr[p]), .color_wdata(color_wdata[p]), .depth_re(depth_re[p]), .depth_raddr(depth_raddr[p]),
      .depth_rdata(depth_rdata[p]), .depth_we(depth_we[p]), .depth_waddr(depth_waddr[p]), .depth_wdata(depth_wdata[p]),
      .req_valid(req_valid[p]), .req_ready(req_ready[p]), .req_addr(req_addr[p]), .req_len(req_len[p]), .rsp_valid(rsp_valid[p]), .rsp_data,
      .count_fragment(count_fragment[p]), .count_shaded(count_shaded[p]), .count_written(count_written[p]), .count_texel(count_texel[p]),
      .count_miss(count_miss[p]), .count_stall_tex(count_stall_tex[p])
    );
  end

  // A slot is empty when every pipeline has finished the triangle.
  if (PIPES == 1) begin : g_free
    assign have = '0;
    assign free = pipe_free[0];
  end else begin : g_free_all
    logic [PIPES-1:0][SLOT_LOG2:0] finished;  // triangles that wait for the other pipelines
    for (genvar p = 0; p < PIPES; p++) begin : g_have
      assign have[p] = finished[p] != '0;
      always_ff @(posedge clk)
        if (rst) finished[p] <= '0;
        else finished[p] <= finished[p] + (SLOT_LOG2 + 1)'(pipe_free[p]) - (SLOT_LOG2 + 1)'(free);
    end
    assign free = &have;
  end
  logic unused;
  assign unused = &have;
endmodule
