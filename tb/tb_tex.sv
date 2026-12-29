module tb_tex
  import kv_types_pkg::*;
(
  input  logic               clk,
  input  logic               rst,
  input  logic [127:0][31:0] st,
  input  logic               flush,
  output logic               flushing,
  input  logic               tri_we,
  input  slot_t              tri_slot,
  input  logic signed [8:0]  tri_eu,
  input  logic signed [8:0]  tri_ev,
  input  logic               in_valid,
  input  slot_t              in_slot,
  input  logic [4:0][26:0]   in_v,
  input  logic signed [11:0] in_lod,
  output logic               taken,
  output logic               out_valid,
  input  logic               out_ready,
  output logic [3:0][12:0]   out_t0,
  output logic [3:0][12:0]   out_t1,
  output logic               count_texel,
  output logic               count_miss,
  output logic               req_valid,
  input  logic               req_ready,
  output logic [35:0]        req_addr,
  output logic [1:0]         req_len,
  input  logic               rsp_valid,
  input  logic [127:0]       rsp_data
);
  kv_tex dut (.*);
endmodule
