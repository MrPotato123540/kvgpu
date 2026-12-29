module tb_interp
  import kv_types_pkg::*;
(
  input  logic                            clk,
  input  logic                            rst,
  input  logic                            tri_we,
  input  slot_t                           tri_slot,
  input  weights_t                        tri_weights,
  input  attribute_t     [ATTRIBUTES-1:0] tri_a,
  input  logic           [11:0]           tex0_w,
  input  logic           [11:0]           tex0_h,
  input  logic                            in_valid,
  input  pixel_t                          in,
  input  logic           [2:0][42:0]      in_e,
  output logic                            out_valid,
  output pixel_t                          out,
  output values_t                         out_v,
  output logic signed    [11:0]           out_lod
);
  kv_interp dut (.*);
endmodule
