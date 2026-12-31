// SPDX-License-Identifier: Apache-2.0
// Culling and setup with the vertex memory in front.
module tb_setup
  import kv_types_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,
  input  logic               const_we,
  input  logic [6:0]         const_addr,
  input  logic [31:0]        const_data,
  input  logic               vertex_we,
  input  logic [8:0]         vertex_addr,
  input  logic [31:0]        vertex_data,
  input  logic               in_valid,
  output logic               in_ready,
  input  logic               in_drop,
  input  vertex_t [2:0]      in_corner,
  input  logic [2:0][19:0]   in_x,
  input  logic [2:0][19:0]   in_y,
  output logic               give_back,
  output vertex_t [2:0]      give_corner,
  output values_bus_t        values,
  output logic               out_valid,
  input  logic               out_ready,
  output edges_t             out,
  output slot_t              out_slot,
  input  logic               free,
  output logic               idle
);
  logic valid, ready, give_borrowed, count_setup;
  screen_triangle_t t;
  vertex_t [2:0] read_vertex;
  logic [3:0] read_index;
  logic [2:0][31:0] read_data;
  kv_cull cull (.clk, .rst, .st, .in_valid, .in_ready, .in_drop, .in_borrowed(1'b0), .in_corner, .in_x, .in_y,
    .out_valid(valid), .out_ready(ready), .out(t));
  for (genvar i = 0; i < 3; i++) begin : g_read
    kv_vread r (.clk, .a_we(vertex_we), .a_addr(vertex_addr), .a_data(vertex_data), .b_we(1'b0), .b_addr('0), .b_data('0),
      .vertex(read_vertex[i]), .index(read_index), .q(read_data[i]));
  end
  kv_setup setup (.clk, .rst, .st, .const_we, .const_addr, .const_data, .in_valid(valid), .in_ready(ready), .in(t),
    .give_back, .give_borrowed, .give_corner, .read_vertex, .read_index, .read_data, .values, .out_valid, .out_ready, .out, .out_slot,
    .free, .idle, .count_setup);
  logic unused;
  assign unused = give_borrowed ^ count_setup;
endmodule
