// SPDX-License-Identifier: Apache-2.0
module tb_geom
  import kv_types_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,
  input  logic               state_we,
  input  logic [6:0]         state_addr,
  input  logic [31:0]        state_data,
  input  logic               forget,
  input  logic               start,
  output logic               start_ready,
  input  logic [23:0]        start_count,
  output logic               index_error,
  output logic [15:0]        error_index,
  output logic               idle,
  output logic               index_req_valid,
  input  logic               index_req_ready,
  output logic [35:0]        index_req_addr,
  output logic [1:0]         index_req_len,
  input  logic               index_rsp_valid,
  output logic               vertex_req_valid,
  input  logic               vertex_req_ready,
  output logic [35:0]        vertex_req_addr,
  output logic [1:0]         vertex_req_len,
  input  logic               vertex_rsp_valid,
  input  logic [127:0]       rsp_data,
  output values_bus_t        values,
  output logic               tri_valid,
  input  logic               tri_ready,
  output edges_t             edges,
  output slot_t              tri_slot,
  input  logic               free,
  output logic               count_vertex,
  output logic               count_triangle,
  output logic               count_setup
);
  kv_geom dut (.*);
endmodule
