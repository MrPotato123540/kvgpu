// SPDX-License-Identifier: Apache-2.0
// AXI4 write master for one client: requests of up to 16 words of 16 bytes and
// their data in the same order. Bursts are split at 4 KB. `idle` when the
// memory has confirmed every write.
module kv_axi_write (
  input  logic         clk,
  input  logic         rst,
  output logic         idle,
  input  logic         req_valid,
  output logic         req_ready,
  input  logic [35:0]  req_addr,
  input  logic [3:0]   req_len,
  input  logic         data_valid,
  output logic         data_ready,
  input  logic [127:0] data,
  output logic         error,
  output logic [31:0]  error_addr,
  output logic [39:0]  awaddr,
  output logic [7:0]   awlen,
  output logic         awvalid,
  input  logic         awready,
  output logic [127:0] wdata,
  output logic         wlast,
  output logic         wvalid,
  input  logic         wready,
  input  logic [1:0]   bresp,
  input  logic         bvalid,
  output logic         bready
);
  logic crosses, rest_valid, free, issue, len_ready, len_valid, burst_end, last;
  logic [35:0] rest_addr;
  logic [3:0] first, rest_len, len_now, burst_len, beat;
  logic [5:0] open;
  assign crosses = {1'b0, req_addr[7:0]} + {5'b0, req_len} > 9'd255;
  assign first = 4'(8'd255 - req_addr[7:0]);
  assign free = !awvalid || awready;
  assign issue = free && len_ready && open < 6'd32 && (rest_valid || req_valid);
  assign req_ready = free && len_ready && open < 6'd32 && !rest_valid;
  assign len_now = rest_valid ? rest_len : crosses ? first : req_len;
  assign bready = 1'b1;
  assign idle = open == '0 && !rest_valid;

  // Lengths for the data channel.
  kv_fifo #(.W(4), .LOG2(3)) lens (
    .clk, .rst, .in_valid(issue), .in_ready(len_ready), .in_data(len_now),
    .out_valid(len_valid), .out_ready(burst_end), .out_data(burst_len)
  );
  assign data_ready = len_valid && (!wvalid || wready);
  assign last = beat == burst_len;
  assign burst_end = data_ready && data_valid && last;
  always_ff @(posedge clk) begin
    if (free) begin
      awaddr <= {rest_valid ? rest_addr : req_addr, 4'b0};
      awlen <= {4'b0, len_now};
    end
    if (issue && !rest_valid) begin
      rest_addr <= {req_addr[35:8] + 28'd1, 8'b0};
      rest_len <= req_len - first - 4'd1;
    end
    if (data_ready) begin
      wdata <= data;
      wlast <= last;
    end
    if (rst) begin
      awvalid <= 1'b0;
      wvalid <= 1'b0;
      rest_valid <= 1'b0;
      beat <= '0;
      open <= '0;
      error <= 1'b0;
    end else begin
      if (free) awvalid <= issue;
      if (issue) rest_valid <= !rest_valid && crosses;
      if (!wvalid || wready) wvalid <= data_ready && data_valid;
      if (data_ready && data_valid) beat <= last ? '0 : beat + 4'd1;
      open <= open + 6'(issue) - 6'(bvalid);
      error <= bvalid && bresp[1];
    end
    error_addr <= awaddr[37:6];
  end
endmodule
