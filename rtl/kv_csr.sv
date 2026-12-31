// SPDX-License-Identifier: Apache-2.0
// AXI4-Lite registers, interrupt and performance counters. One access at a
// time. The register list is spec/kvgpu.yaml.
module kv_csr
  import kvgpu_pkg::*;
(
  input  logic              clk,
  input  logic              rst,
  input  logic [11:0]       awaddr,
  input  logic              awvalid,
  output logic              awready,
  input  logic [31:0]       wdata,
  input  logic [3:0]        wstrb,
  input  logic              wvalid,
  output logic              wready,
  output logic [1:0]        bresp,
  output logic              bvalid,
  input  logic              bready,
  input  logic [11:0]       araddr,
  input  logic              arvalid,
  output logic              arready,
  output logic [31:0]       rdata,
  output logic [1:0]        rresp,
  output logic              rvalid,
  input  logic              rready,
  output logic              irq,
  // to and from the command processor
  output logic              enable,
  output logic              reset,        // one clock
  output logic [31:0]       ring_base,
  output logic [31:0]       ring_size,
  output logic [31:0]       tail,
  output logic [31:0]       timeout,
  input  logic [31:0]       head,
  input  logic              busy,
  input  logic              fence_we,
  input  logic [31:0]       fence_value,
  input  logic              fence_irq,
  input  logic              error_we,     // only the first one counts
  input  logic [3:0]        error_code_in,
  input  logic [31:0]       error_info_in,
  output logic              error,
  // counters: added every clock, order of the registers from PERF_VERTICES on
  input  logic [12:0][4:0]  events
);
  logic [31:0] fence, error_info;
  logic [3:0] error_code;
  logic [1:0] irq_status, irq_enable;
  logic [31:0] cycles, busy_clocks, counter[13];
  logic we, clear;
  assign we = awvalid && wvalid && !bvalid;
  assign awready = we;
  assign wready = we;
  assign bresp = 2'b00;
  assign rresp = 2'b00;
  assign error = error_code != ERR_NONE;
  assign arready = !rvalid;
  assign clear = we && awaddr == REG_PERF_CTRL && wdata[0];
  ctrl_t control;
  assign control = wdata;

  function automatic logic [31:0] merged(logic [31:0] old, logic [31:0] new_, logic [3:0] strobe);
    for (int i = 0; i < 4; i++) merged[8*i+:8] = strobe[i] ? new_[8*i+:8] : old[8*i+:8];
  endfunction

  always_ff @(posedge clk) begin
    if (rst) begin
      enable <= 1'b0;
      reset <= 1'b0;
      bvalid <= 1'b0;
      rvalid <= 1'b0;
      ring_base <= '0;
      ring_size <= '0;
      tail <= '0;
      timeout <= 32'h0BEBC200;
      fence <= '0;
      error_code <= ERR_NONE;
      error_info <= '0;
      irq_status <= '0;
      irq_enable <= '0;
      irq <= 1'b0;
    end else begin
      bvalid <= we || (bvalid && !bready);
      reset <= 1'b0;
      if (fence_we) begin
        fence <= fence_value;
        if (fence_irq) irq_status[0] <= 1'b1;
      end
      if (error_we && !error) begin
        error_code <= error_code_in;
        error_info <= error_info_in;
        irq_status[1] <= 1'b1;
      end
      if (we)
        case (awaddr)
          REG_CTRL:
          if (wstrb[0]) begin
            enable <= control.enable;
            reset <= control.reset;
            if (control.reset) begin
              tail <= '0;
              error_code <= ERR_NONE;
              error_info <= '0;
              irq_status <= '0;
            end
          end
          REG_IRQ_STATUS:
          if (wstrb[0]) irq_status <= (irq_status & ~wdata[1:0]) | {error_we && !error, fence_we && fence_irq};
          REG_IRQ_ENABLE: if (wstrb[0]) irq_enable <= wdata[1:0];
          REG_RING_BASE: ring_base <= merged(ring_base, wdata, wstrb);
          REG_RING_SIZE: ring_size <= merged(ring_size, wdata, wstrb);
          REG_RING_TAIL: tail <= merged(tail, wdata, wstrb);
          REG_TIMEOUT: timeout <= merged(timeout, wdata, wstrb);
          default: ;
        endcase
      irq <= (irq_status & irq_enable) != '0;

      if (arvalid && arready) rvalid <= 1'b1;
      else if (rready) rvalid <= 1'b0;
    end
  end

  always_ff @(posedge clk) begin
    if (arvalid && arready) begin
      case (araddr)
        REG_ID: rdata <= RESET_ID;
        REG_VERSION: rdata <= RESET_VERSION;
        REG_CAPS: rdata <= RESET_CAPS;
        REG_CTRL: rdata <= {31'b0, enable};
        REG_STATUS: rdata <= {30'b0, error, busy};
        REG_IRQ_STATUS: rdata <= {30'b0, irq_status};
        REG_IRQ_ENABLE: rdata <= {30'b0, irq_enable};
        REG_RING_BASE: rdata <= ring_base;
        REG_RING_SIZE: rdata <= ring_size;
        REG_RING_HEAD: rdata <= head;
        REG_RING_TAIL: rdata <= tail;
        REG_FENCE: rdata <= fence;
        REG_ERROR_CODE: rdata <= {28'b0, error_code};
        REG_ERROR_INFO: rdata <= error_info;
        REG_TIMEOUT: rdata <= timeout;
        REG_PERF_CYCLES: rdata <= cycles;
        REG_PERF_BUSY: rdata <= busy_clocks;
        default: begin
          rdata <= '0;
          for (int i = 0; i < 13; i++) if (araddr == REG_PERF_VERTICES + 12'(4 * i)) rdata <= counter[i];
        end
      endcase
    end
    cycles <= rst || clear ? '0 : cycles + 32'd1;
    busy_clocks <= rst || clear ? '0 : busy_clocks + 32'(busy);
    for (int i = 0; i < 13; i++) counter[i] <= rst || clear ? '0 : counter[i] + 32'(events[i]);
  end
endmodule
