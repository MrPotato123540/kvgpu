// SPDX-License-Identifier: Apache-2.0
// AXI4 read master, 128 bits, 40-bit addresses. Clients ask for up to 16
// words of 16 bytes and must be able to take the answer at any time, so the
// read channel never waits. The client number is the AXI ID: answers of one
// client keep their order. Bursts are split at 4 KB.
module kv_axi_read #(
  parameter int N = 5
) (
  input  logic              clk,
  input  logic              rst,
  input  logic              hold,       // start nothing new
  output logic              idle,       // every answer has arrived
  input  logic [N-1:0]      req_valid,
  output logic [N-1:0]      req_ready,
  input  logic [N-1:0][35:0] req_addr,  // 16 byte units
  input  logic [N-1:0][3:0] req_len,    // words - 1
  output logic [N-1:0]      rsp_valid,
  output logic [127:0]      rsp_data,
  output logic              error,
  output logic [31:0]       error_addr, // near this address, 64 byte units
  output logic [3:0]        arid,
  output logic [39:0]       araddr,
  output logic [7:0]        arlen,
  output logic              arvalid,
  input  logic              arready,
  input  logic [3:0]        rid,
  input  logic [127:0]      rdata,
  input  logic [1:0]        rresp,
  input  logic              rlast,
  input  logic              rvalid,
  output logic              rready
);
  localparam int B = N > 1 ? $clog2(N) : 1;
  logic [B-1:0] turn, pick;
  logic any, free, crosses;
  logic rest_valid;       // second half of a split request
  logic [3:0] rest_id;
  logic [35:0] rest_addr, addr;
  logic [3:0] rest_len, len, first;
  logic [8:0] open;
  logic [31:0] last_addr[N];

  // The first waiting client from `turn` on.
  always_comb begin
    pick = '0;
    any = 1'b0;
    for (int i = N - 1; i >= 0; i--) if (req_valid[i]) begin
      pick = B'(i);
      any = 1'b1;
    end
    for (int i = N - 1; i >= 0; i--) if (req_valid[i] && B'(i) >= turn) pick = B'(i);
  end
  assign addr = req_addr[pick];
  assign len = req_len[pick];
  assign crosses = {1'b0, addr[7:0]} + {5'b0, len} > 9'd255;
  assign first = 4'(8'd255 - addr[7:0]);  // words - 1 up to the boundary
  assign free = !arvalid || arready;
  always_comb begin
    req_ready = '0;
    if (any && free && !rest_valid && !hold && open < 9'd200) req_ready[pick] = 1'b1;
  end
  assign rready = 1'b1;
  assign idle = open == '0 && !arvalid && !rest_valid;

  always_ff @(posedge clk) begin
    if (free) begin
      if (rest_valid) begin
        arid <= rest_id;
        araddr <= {rest_addr, 4'b0};
        arlen <= {4'b0, rest_len};
      end else begin
        arid <= 4'(pick);
        araddr <= {addr, 4'b0};
        arlen <= {4'b0, crosses ? first : len};
      end
    end
    if (req_ready != '0) begin
      rest_id <= 4'(pick);
      rest_addr <= {addr[35:8] + 28'd1, 8'b0};
      rest_len <= len - first - 4'd1;
      last_addr[pick] <= addr[33:2];
    end
    rsp_data <= rdata;
    error_addr <= last_addr[B'(rid)];
    if (rst) begin
      turn <= '0;
      arvalid <= 1'b0;
      rest_valid <= 1'b0;
      open <= '0;
      rsp_valid <= '0;
      error <= 1'b0;
    end else begin
      if (free) arvalid <= rest_valid || req_ready != '0;
      if (free && rest_valid) rest_valid <= 1'b0;
      else if (req_ready != '0) rest_valid <= crosses;
      if (req_ready != '0) turn <= pick == B'(N - 1) ? '0 : pick + 1'b1;
      open <= open + 9'(free && (rest_valid || req_ready != '0)) - 9'(rvalid && rlast);
      for (int i = 0; i < N; i++) rsp_valid[i] <= rvalid && rid == 4'(i);
      error <= rvalid && rresp[1];
    end
  end
endmodule
