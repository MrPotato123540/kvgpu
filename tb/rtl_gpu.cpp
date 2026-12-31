// SPDX-License-Identifier: Apache-2.0
#include "rtl_gpu.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <random>

#include "Vkvgpu_top.h"

namespace kv {

static int from_environment(const char* name, int standard)
{
	const char* v = getenv(name);
	return v ? atoi(v) : standard;
}
RtlOptions rtl_options = { from_environment("KVGPU_SIM_LATENCY", 40), from_environment("KVGPU_SIM_STALL", 0) };
long rtl_clocks = 0;

namespace {

class RtlGpu : public Gpu
{
public:
	explicit RtlGpu(Memory& m) : Gpu(m), options_(rtl_options), random_(rtl_options.seed)
	{
		top_.rst_n = 0;
		for(int i = 0; i < 8; ++i) tick();
		top_.rst_n = 1;
		for(int i = 0; i < 40; ++i) tick();
	}
	uint32_t read_reg(uint32_t offset) const override { return const_cast<RtlGpu*>(this)->read(offset); }
	void write_reg(uint32_t offset, uint32_t value) override
	{
		top_.s_axil_awaddr = static_cast<uint16_t>(offset); top_.s_axil_awvalid = 1;
		top_.s_axil_wdata = value; top_.s_axil_wstrb = 15; top_.s_axil_wvalid = 1; top_.s_axil_bready = 1;
		do evaluate(); while(!top_.s_axil_awready && (tick(), true));
		tick();
		top_.s_axil_awvalid = top_.s_axil_wvalid = 0;
		do evaluate(); while(!top_.s_axil_bvalid && (tick(), true));
		tick();
		// Like the models: back when everything is done.
		for(long n = 0; ; ++n)
		{
			const uint32_t status = read(KVGPU_REG_STATUS);
			if(!(status & 1) || (status & 2)) break;
			if(n * 40 > options_.limit) { fprintf(stderr, "RTL: still busy after %ld clocks\n", options_.limit); exit(1); }
			for(int i = 0; i < 40; ++i) tick();
		}
	}
	bool irq() const override { return top_.irq; }

private:
	void draw(uint32_t) override {}
	bool wait() { return options_.stall && static_cast<int>(random_() % 100) < options_.stall; }
	uint32_t read(uint32_t offset)
	{
		top_.s_axil_araddr = static_cast<uint16_t>(offset); top_.s_axil_arvalid = 1; top_.s_axil_rready = 1;
		do evaluate(); while(!top_.s_axil_arready && (tick(), true));
		tick();
		top_.s_axil_arvalid = 0;
		do evaluate(); while(!top_.s_axil_rvalid && (tick(), true));
		const uint32_t v = top_.s_axil_rdata;
		tick();
		return v;
	}
	void evaluate() { top_.clk = 0; top_.eval(); }
	void tick()
	{
		// What the memory shows in this clock was decided in the last one.
		evaluate();
		if(top_.m_axi_arvalid && top_.m_axi_arready)
		{
			const long due = std::max(last_due_[top_.m_axi_arid], now_ + options_.latency + (options_.stall ? static_cast<long>(random_() % 30) : 0));
			last_due_[top_.m_axi_arid] = due;
			reads_[top_.m_axi_arid].push_back(Burst{ top_.m_axi_araddr, top_.m_axi_arlen + 1, due });
			if(top_.m_axi_arlen > 15 || (top_.m_axi_araddr & 15) || (top_.m_axi_araddr >> 12) != ((top_.m_axi_araddr + 16 * top_.m_axi_arlen) >> 12)) bad("read burst");
		}
		if(top_.m_axi_awvalid && top_.m_axi_awready)
		{
			writes_.push_back(Burst{ top_.m_axi_awaddr, top_.m_axi_awlen + 1, 0 });
			if(top_.m_axi_awlen > 15 || (top_.m_axi_awaddr & 15) || (top_.m_axi_awaddr >> 12) != ((top_.m_axi_awaddr + 16 * top_.m_axi_awlen) >> 12)) bad("write burst");
		}
		if(top_.m_axi_wvalid && top_.m_axi_wready) data_.push_back(Word{ { top_.m_axi_wdata[0], top_.m_axi_wdata[1], top_.m_axi_wdata[2], top_.m_axi_wdata[3] }, top_.m_axi_wlast != 0 });
		const bool r_taken = top_.m_axi_rvalid && top_.m_axi_rready, b_taken = top_.m_axi_bvalid && top_.m_axi_bready;
		top_.clk = 1;
		top_.eval();
		++now_; ++rtl_clocks;

		top_.m_axi_arready = !wait();
		top_.m_axi_awready = !wait();
		top_.m_axi_wready = !wait();
		while(!writes_.empty() && !data_.empty())
		{
			Burst& w = writes_.front();
			if(!memory.write(w.addr, data_.front().w, 16)) write_error_ = true;
			w.addr += 16;
			if(data_.front().last != (--w.words == 0)) bad("last word of a write");
			data_.pop_front();
			if(w.words == 0) { answers_.push_back(Answer{ now_ + options_.latency / 2, write_error_ }); write_error_ = false; writes_.pop_front(); }
		}
		if(b_taken || !top_.m_axi_bvalid)
		{
			top_.m_axi_bvalid = 0;
			if(!answers_.empty() && answers_.front().due <= now_ && !wait())
			{
				top_.m_axi_bvalid = 1; top_.m_axi_bresp = answers_.front().error ? 2 : 0; top_.m_axi_bid = 0;
				answers_.pop_front();
			}
		}
		if(r_taken || !top_.m_axi_rvalid)
		{
			top_.m_axi_rvalid = 0;
			if(wait()) return;
			// Another ID may come between the words of a burst.
			for(int k = 0; k < 16; ++k)
			{
				const int id = (turn_ + k) & 15;
				if(reads_[id].empty() || reads_[id].front().due > now_) continue;
				Burst& b = reads_[id].front();
				uint32_t w[4] = {};
				top_.m_axi_rresp = memory.read(b.addr, w, 16) ? 0 : 2;
				memcpy(&top_.m_axi_rdata[0], w, 16);
				b.addr += 16;
				top_.m_axi_rlast = --b.words == 0;
				top_.m_axi_rid = static_cast<uint8_t>(id);
				top_.m_axi_rvalid = 1;
				if(b.words == 0) reads_[id].pop_front();
				turn_ = options_.stall && random_() % 4 == 0 ? id + 1 : id;
				break;
			}
		}
	}
	void bad(const char* what) { fprintf(stderr, "RTL: wrong %s\n", what); exit(1); }

	struct Burst { uint64_t addr; int words; long due; };
	struct Word { uint32_t w[4]; bool last; };
	struct Answer { long due; bool error; };
	RtlOptions options_;
	Vkvgpu_top top_;
	std::mt19937 random_;
	std::deque<Burst> reads_[16], writes_;
	std::deque<Word> data_;
	std::deque<Answer> answers_;
	long now_ = 0, last_due_[16] = {};
	int turn_ = 0;
	bool write_error_ = false;
};

} // namespace

std::unique_ptr<Gpu> make_rtl_gpu(Memory& memory) { return std::unique_ptr<Gpu>(new RtlGpu(memory)); }

} // namespace kv
