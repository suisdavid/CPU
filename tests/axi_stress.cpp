// Independent AXI4-Lite slave: separate AW/W stalls, delayed held responses,
// and stability checks on every stalled master channel. Uses the OJ input format.
#include "Vstudent_top.h"
#include "Vstudent_top___024root.h"
#include "verilated.h"
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

template <typename Root>
auto predictorUpdate(Root* root, uint32_t& res, int)
    -> decltype(root->student_top__DOT__cpu__DOT__committer__DOT__io_out_predictor_valid,
                root->student_top__DOT__cpu__DOT__committer__DOT__io_out_predictor_res, bool()) {
    if (!root->student_top__DOT__cpu__DOT__committer__DOT__io_out_predictor_valid) return false;
    res = root->student_top__DOT__cpu__DOT__committer__DOT__io_out_predictor_res;
    return true;
}
template <typename Root>
auto predictorUpdate(Root* root, uint32_t& res, long)
    -> decltype(root->student_top__DOT__cpu__DOT___committer_io_out_predictor_valid,
                root->student_top__DOT__cpu__DOT___committer_io_out_predictor_res, bool()) {
    if (!root->student_top__DOT__cpu__DOT___committer_io_out_predictor_valid) return false;
    res = root->student_top__DOT__cpu__DOT___committer_io_out_predictor_res;
    return true;
}
template <typename Root>
bool predictorUpdate(Root*, uint32_t& res, ...) {
    res = 0;
    return false;
}

// Observe the default four-bank, four-load configuration without changing
// bus behavior. Older RTL can still run when these signals are absent.
struct PrefetchStats {
  bool available=false;
  uint64_t requests=0, joined=0, shared=0, killed_ready=0, killed_pending=0;
  template<typename Root> auto sample(Root* r,int)
    -> decltype(r->student_top__DOT__cpu__DOT__prefetch_invalidate,
                r->student_top__DOT__cpu__DOT__prefetch_valid,
                r->student_top__DOT__cpu__DOT__load_returns,
                r->student_top__DOT__cpu__DOT__read_busy,
                r->student_top__DOT__cpu__DOT__read_ar_fire,
                r->student_top__DOT__cpu__DOT__read_owner,
                r->student_top__DOT__cpu__DOT__read_r_fire,
                r->student_top__DOT__cpu__DOT__read_owners,
                r->student_top__DOT__cpu__DOT__read_head,void()) {
    available=true;
    constexpr unsigned first_prefetch=9; // 4 instruction, 4 load, 1 store
    requests+=r->student_top__DOT__cpu__DOT__read_ar_fire &&
              r->student_top__DOT__cpu__DOT__read_owner>=first_prefetch;
    if(r->student_top__DOT__cpu__DOT__read_r_fire) {
      unsigned owner=(r->student_top__DOT__cpu__DOT__read_owners >>
                     (4*r->student_top__DOT__cpu__DOT__read_head)) & 15;
      if(owner>=first_prefetch) {
        unsigned loads=__builtin_popcount(r->student_top__DOT__cpu__DOT__load_returns);
        joined+=loads;
        shared+=loads>1;
      }
    }
    unsigned invalid=r->student_top__DOT__cpu__DOT__prefetch_invalidate &
                     r->student_top__DOT__cpu__DOT__prefetch_valid;
    unsigned busy=r->student_top__DOT__cpu__DOT__read_busy>>first_prefetch;
    killed_pending+=__builtin_popcount(invalid & busy);
    killed_ready+=__builtin_popcount(invalid & ~busy);
  }
  template<typename Root> void sample(Root*,long) {}
  void print() const {
    std::cerr << "PREFETCH available=" << available << " requests=" << requests
              << " joined_loads=" << joined << " shared_returns=" << shared
              << " invalidated_ready=" << killed_ready
              << " invalidated_pending=" << killed_pending << '\n';
  }
};

static void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}
int main(int argc, char** argv) {
  try {
    Verilated::commandArgs(argc, argv);
    std::mt19937 random(argc > 1 ? std::stoul(argv[1]) : 1);
    std::string magic; int version, latency; uint64_t max_cycles;
    std::cin >> magic >> version >> max_cycles >> latency;
    require(magic == "CPU2026-OJ" && version == 1, "bad input header");
    std::unordered_map<uint32_t, uint8_t> mem;
    std::string line; uint32_t addr = 0;
    while (std::getline(std::cin, line)) {
      auto comment = line.find_first_of("#/");
      if (comment != std::string::npos) line.resize(comment);
      std::istringstream words(line); std::string word;
      while (words >> word) {
        if (word[0] == '@') addr = std::stoul(word.substr(1), nullptr, 16);
        else mem[addr++] = std::stoul(word, nullptr, 16);
      }
    }
    Vstudent_top d;
    d.reset = 1; d.clock = 0;
    d.arready = d.awready = d.wready = d.rvalid = d.bvalid = 0;
    d.rdata = d.rresp = d.bresp = 0;
    for(int i=0;i<5;++i) { d.clock=0; d.eval(); d.clock=1; d.eval(); }
    d.reset = 0;
    bool ar_wait=false, aw_wait=false, w_wait=false;
    uint32_t old_ar=0, old_aw=0, old_wdata=0; unsigned old_mask=0;
    struct Read { uint32_t addr, data; uint64_t due; };
    std::deque<Read> reads;
    const char* depth_env = std::getenv("AXI_READ_DEPTH");
    const size_t read_depth = depth_env ? std::stoul(depth_env) : 4;
    require(read_depth >= 1 && read_depth <= 16, "AXI_READ_DEPTH must be 1..16");
    struct Write { uint64_t due; bool exit; uint32_t addr, data; unsigned mask; };
    std::deque<Write> writes;
    const char* write_depth_env=std::getenv("AXI_WRITE_DEPTH");
    const size_t write_depth=write_depth_env ? std::stoul(write_depth_env) : 1;
    require(write_depth>=1 && write_depth<=16, "AXI_WRITE_DEPTH must be 1..16");
    const char* b_delay_env=std::getenv("AXI_B_DELAY");
    const uint64_t b_delay=b_delay_env ? std::stoul(b_delay_env) : latency+1;
    require(b_delay>=1 && b_delay<=10000, "AXI_B_DELAY must be 1..10000");
    const bool write_on_b=std::getenv("AXI_WRITE_ON_B")!=nullptr;
    bool have_aw=false, have_w=false;
    uint32_t write_addr=0, write_data=0; unsigned write_mask=0;
    size_t max_writes=0;
    uint64_t separated=0, instruction_during_data=0, data_during_data=0;
    PrefetchStats prefetch;
    const bool prefetch_stats=std::getenv("PREFETCH_STATS")!=nullptr;
    size_t max_reads=0, max_data_reads=0;
    const bool predictor_stats = std::getenv("PREDICTOR_STATS") != nullptr;
    uint64_t branches=0, mispredicts=0, taken=0, gshare_correct=0, local_correct=0;
    uint64_t gshare_selected=0, disagreements=0;
    for(uint64_t cycle=0;cycle<max_cycles;++cycle) {
      // Long, independent backpressure; neither ready depends on valid.
      d.arready = reads.size() < read_depth && random()%4 == 0;
      d.awready = !have_aw && writes.size()<write_depth && random()%5 == 0;
      d.wready = !have_w && writes.size()<write_depth && random()%3 == 0;
      d.rvalid = !reads.empty() && cycle >= reads.front().due;
      d.bvalid = !writes.empty() && cycle >= writes.front().due;
      // Capture each word once; hold both RVALID and RDATA until its handshake.
      d.rdata = reads.empty() ? 0 : reads.front().data;
      d.clock=0; d.eval();
      if(prefetch_stats)prefetch.sample(d.rootp,0);
      uint32_t predictor_res=0;
      if(predictor_stats && predictorUpdate(d.rootp,predictor_res,0)) {
        const uint32_t res=predictor_res;
        const bool mispredict=res&1, predicted=(res>>1)&1;
        const bool used_gshare=(res>>2)&1, disagree=(res>>3)&1;
        const bool actual=predicted!=mispredict;
        const bool gshare_prediction=predicted!=(!used_gshare && disagree);
        const bool local_prediction=predicted!=(used_gshare && disagree);
        ++branches; mispredicts+=mispredict; taken+=actual;
        gshare_correct+=gshare_prediction==actual;
        local_correct+=local_prediction==actual;
        gshare_selected+=used_gshare; disagreements+=disagree;
      }
      require(!ar_wait || (d.arvalid && d.araddr==old_ar), "AR changed while stalled");
      require(!aw_wait || (d.awvalid && d.awaddr==old_aw), "AW changed while stalled");
      require(!w_wait || (d.wvalid && d.wdata==old_wdata && d.wstrb==old_mask), "W changed while stalled");
      ar_wait = d.arvalid && !d.arready; old_ar=d.araddr;
      aw_wait = d.awvalid && !d.awready; old_aw=d.awaddr;
      w_wait = d.wvalid && !d.wready; old_wdata=d.wdata; old_mask=d.wstrb;
      const bool ar=d.arvalid&&d.arready, aw=d.awvalid&&d.awready, w=d.wvalid&&d.wready;
      const bool r=d.rvalid&&d.rready, b=d.bvalid&&d.bready;
      const bool exit_now=b && writes.front().exit;
      const uint32_t exit_value=b ? writes.front().data : 0;
      if(r) reads.pop_front();
      if(b) {
        // An AXI slave may defer the memory effect until the write response.
        // This catches reads that incorrectly pass a queued dirty writeback.
        const auto& completed=writes.front();
        if(write_on_b && !completed.exit)
          for(int j=0;j<4;++j) if(completed.mask&(1<<j))
            mem[completed.addr+j]=completed.data>>(8*j);
        writes.pop_front();
      }
      if(ar) {
        require(reads.size() < read_depth && !(d.araddr&3) && d.araddr<0x10000000, "invalid AR");
        // Regression programs place code below 1 MiB and data at/above 1 MiB.
        if(d.araddr < 0x100000) {
          for(const auto& old : reads) if(old.addr >= 0x100000) { ++instruction_during_data; break; }
        } else {
          for(const auto& old : reads) if(old.addr >= 0x100000) { ++data_during_data; break; }
        }
        uint32_t data=0;
        for(int j=0;j<4;++j) data |= uint32_t(mem[d.araddr+j]) << (8*j);
        reads.push_back({d.araddr, data, cycle+latency+1+random()%19});
        if(reads.size() > max_reads) max_reads = reads.size();
        size_t data_reads=0;
        for(const auto& read : reads) if(read.addr >= 0x100000) ++data_reads;
        if(data_reads > max_data_reads) max_data_reads = data_reads;
      }
      if(aw) { require(!have_aw, "duplicate AW"); have_aw=true; write_addr=d.awaddr; }
      if(w) { require(!have_w, "duplicate W"); have_w=true; write_data=d.wdata; write_mask=d.wstrb; }
      if(aw != w) ++separated;
      if(have_aw && have_w) {
        require(writes.size()<write_depth && !(write_addr&3), "bad write transaction");
        if(write_addr==0x80000000) {
          require(write_mask==15, "partial MMIO exit");
        } else {
          require(write_addr<0x10000000, "write outside RAM");
          if(!write_on_b)
            for(int j=0;j<4;++j) if(write_mask&(1<<j)) mem[write_addr+j]=write_data>>(8*j);
        }
        have_aw=have_w=false;
        writes.push_back({cycle+b_delay+random()%19,write_addr==0x80000000,write_addr,write_data,write_mask});
        if(writes.size()>max_writes)max_writes=writes.size();
      }
      d.clock=1; d.eval();
      if(exit_now) {
        std::cout << exit_value << '\n';
        std::cerr << "CPU2026 cycles=" << cycle+1 << "\nAXI separated_handshakes=" << separated << '\n';
        if(prefetch_stats)prefetch.print();
        std::cerr << "AXI max_outstanding_writes=" << max_writes << '\n';
        std::cerr << "AXI max_outstanding_reads=" << max_reads
                  << " max_outstanding_data=" << max_data_reads
                  << " instruction_during_data=" << instruction_during_data
                  << " data_during_data=" << data_during_data << '\n';
        if(predictor_stats) {
          const auto percent=[&](uint64_t value) {
            return branches ? 100.0*value/branches : 0.0;
          };
          std::cerr << std::fixed << std::setprecision(2)
                    << "PREDICTOR branches=" << branches << " mispredicts=" << mispredicts
                    << " accuracy=" << percent(branches-mispredicts) << "%"
                    << " taken=" << percent(taken) << "%\n"
                    << "PREDICTOR local_accuracy=" << percent(local_correct)
                    << "% gshare_accuracy=" << percent(gshare_correct)
                    << "% gshare_selected=" << percent(gshare_selected)
                    << "% disagreements=" << percent(disagreements) << "%\n";
        }
        d.final(); return 0;
      }
    }
    throw std::runtime_error("cycle limit exceeded");
  } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
