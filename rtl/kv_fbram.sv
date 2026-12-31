// SPDX-License-Identifier: Apache-2.0
// Half of a tile memory plane: one read and one write port, bytes written
// separately. Each UltraRAM is a memory of its own with its output register,
// and two registered multiplexers choose between them. Left to synthesis, the
// 15 blocks become chains of eight, and data needs most of a clock to pass one.
module kv_fbram
  import kv_types_pkg::*;
#(
  parameter int BYTES = 8,
  parameter int DEPTH = 57600
) (
  input  logic               clk,
  input  logic               re,
  input  logic [       15:0] raddr,
  output logic [8*BYTES-1:0] rdata,  // FB_LAT = 5 clocks later
  input  logic [  BYTES-1:0] we,
  input  logic [       15:0] waddr,
  input  logic [8*BYTES-1:0] wdata
);
  localparam int BLOCKS = (DEPTH + 4095) / 4096;
  if (FB_LAT != 5 || BLOCKS > 16) begin : g_check
    $error("kv_fbram has five registers and up to 16 blocks");
  end

  // 1
  logic re1;
  logic [15:0] raddr1, waddr1;
  logic [BYTES-1:0] we1;
  logic [8*BYTES-1:0] wdata1;
  always_ff @(posedge clk) begin
    {re1, raddr1} <= {re, raddr};
    {we1, waddr1, wdata1} <= {we, waddr, wdata};
  end

  // 2, 3
  logic [15:0][8*BYTES-1:0] word3;
  logic [3:0] block2, block3;
  for (genvar b = 0; b < 16; b++) begin : g_block
    if (b < BLOCKS) begin : g_ram
      (* ram_style = "ultra" *) logic [8*BYTES-1:0] mem[4096];
      logic [8*BYTES-1:0] word2, out;
      always_ff @(posedge clk) begin
        for (int i = 0; i < BYTES; i++) if (we1[i] && waddr1[15:12] == 4'(b)) mem[waddr1[11:0]][8*i+:8] <= wdata1[8*i+:8];
        if (re1 && raddr1[15:12] == 4'(b)) word2 <= mem[raddr1[11:0]];
        out <= word2;
      end
      assign word3[b] = out;
    end else begin : g_none
      assign word3[b] = '0;
    end
  end

  // 4, 5
  logic [3:0][8*BYTES-1:0] word4;
  logic [1:0] group4;
  always_ff @(posedge clk) begin
    if (re1) block2 <= raddr1[15:12];
    block3 <= block2;
    for (int g = 0; g < 4; g++) word4[g] <= word3[{2'(g), block3[1:0]}];
    group4 <= block3[3:2];
    rdata <= word4[group4];
  end
endmodule
