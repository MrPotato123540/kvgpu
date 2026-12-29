// Half of a tile memory plane: one read and one write port, bytes written
// separately. Infers UltraRAM.
module kv_fbram
  import kv_types_pkg::*;
#(
  parameter int BYTES = 8,
  parameter int DEPTH = 57600
) (
  input  logic               clk,
  input  logic               re,
  input  logic [       15:0] raddr,
  output logic [8*BYTES-1:0] rdata,
  input  logic [  BYTES-1:0] we,
  input  logic [       15:0] waddr,
  input  logic [8*BYTES-1:0] wdata
);
  (* ram_style = "ultra" *) logic [8*BYTES-1:0] mem[DEPTH];
  logic re1;
  logic [15:0] raddr1, waddr1;
  logic [BYTES-1:0] we1;
  logic [8*BYTES-1:0] wdata1;
  logic [8*BYTES-1:0] line[FB_LAT-1];  // the read register and those of the cascade
  always_ff @(posedge clk) begin
    {re1, raddr1} <= {re, raddr};
    {we1, waddr1, wdata1} <= {we, waddr, wdata};
    for (int i = 0; i < BYTES; i++) if (we1[i]) mem[waddr1][8*i+:8] <= wdata1[8*i+:8];
    if (re1) line[0] <= mem[raddr1];
    for (int i = 1; i < FB_LAT - 1; i++) line[i] <= line[i-1];
  end
  assign rdata = line[FB_LAT-2];
endmodule
