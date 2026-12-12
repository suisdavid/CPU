// Simulation-only RAM and AXI4-Lite slave. The DUT needs no debug ports.
#include "Vstudent_top.h"
#include "Vstudent_top___024root.h"
#include "verilated.h"
#include "verilated_vcd_c.h"
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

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

// Optional simulation-only observations. Counters overlap; they are not a
// partition of cycles and do not alter DUT inputs or the scoring protocol.
struct PipelineStats {
    bool available=false;
    uint64_t cycles=0, issued=0, rob_full=0, rob_unready=0, issue_empty=0, issue_blocked=0;
    uint64_t fetch_wait=0, fetch_blocked=0, redirects=0, load_wait=0, replay_wait=0;
    uint64_t store_busy=0, write_busy=0, rob_occupancy=0, read_occupancy=0;
    template<typename Root> static auto fetchBlocked(Root* r,unsigned,int)
      -> decltype(r->student_top__DOT__cpu__DOT__fetch_space,bool()) {
        return !r->student_top__DOT__cpu__DOT__fetch_space;
    }
    // With direct decode Verilator can inline the four-free-entry check.
    template<typename Root> static bool fetchBlocked(Root*,unsigned queued,long) {
        return queued>11;
    }
    template<typename Root> static auto writeBusy(Root* r,int)
      -> decltype(r->student_top__DOT__cpu__DOT__write_count,bool()) {
        return r->student_top__DOT__cpu__DOT__write_count!=0;
    }
    template<typename Root> static auto writeBusy(Root* r,long)
      -> decltype(r->student_top__DOT__cpu__DOT__Dcache_waiting,bool()) {
        return r->student_top__DOT__cpu__DOT__Dcache_waiting!=0;
    }
    template<typename Root>
    auto sample(Root* r,int) -> decltype(r->student_top__DOT__cpu__DOT__load_stage,
                                       r->student_top__DOT__cpu__DOT__committer__DOT__robs,void()) {
        available=true; ++cycles;
        auto bit=[&](unsigned n){return (r->student_top__DOT__cpu__DOT__committer__DOT__robs[n/32]>>(n%32))&1u;};
        unsigned head=r->student_top__DOT__cpu__DOT__committer__DOT__l;
        unsigned used=(r->student_top__DOT__cpu__DOT__committer__DOT__r-head)&15u;
        unsigned queued=(r->student_top__DOT__cpu__DOT__issuer__DOT__r-r->student_top__DOT__cpu__DOT__issuer__DOT__l)&15u;
        unsigned issue=r->student_top__DOT__cpu__DOT___issuer_io_out_valid;
        issued+=issue;rob_occupancy+=used;rob_full+=used==15;
        rob_unready+=used && !bit(129*head);issue_empty+=queued==0;issue_blocked+=queued && !issue;
        fetch_wait+=r->student_top__DOT__cpu__DOT__fetch_active && !r->student_top__DOT__cpu__DOT__fetch_complete;
        fetch_blocked+=fetchBlocked(r,queued,0);
        redirects+=r->student_top__DOT__cpu__DOT__redirect;
        bool wait=false,replay=false;
        for(unsigned i=0;i<4;++i) if((r->student_top__DOT__cpu__DOT__load_valid>>i)&1u) {
            unsigned stage=(r->student_top__DOT__cpu__DOT__load_stage>>(2*i))&3u;
            wait|=stage==1;replay|=stage==2;
        }
        load_wait+=wait;replay_wait+=replay;
        store_busy+=r->student_top__DOT__cpu__DOT__committer_waiting;
        write_busy+=writeBusy(r,0);
        read_occupancy+=r->student_top__DOT__cpu__DOT__read_count;
    }
    template<typename Root> void sample(Root*,long) {}
    void print() const {
        std::cerr << "PIPELINE available=" << available << " cycles=" << cycles << " issued=" << issued
          << " rob_full=" << rob_full << " rob_unready=" << rob_unready << " issue_empty=" << issue_empty
          << " issue_blocked=" << issue_blocked << " fetch_wait=" << fetch_wait << " fetch_blocked=" << fetch_blocked
          << " redirects=" << redirects << " load_wait=" << load_wait << " replay_wait=" << replay_wait
          << " store_busy=" << store_busy << " write_busy=" << write_busy << " rob_occupancy=" << rob_occupancy
          << " read_occupancy=" << read_occupancy << '\n';
    }
};

constexpr uint32_t EXIT_ADDRESS = 0x80000000;
constexpr size_t DEPTH = 16;
constexpr unsigned BUS_BYTES = 4;
constexpr size_t RAM_BYTES = 256 * 1024 * 1024;

struct Memory {
    struct Data { uint32_t data; uint32_t strobe; };
    struct Read { uint32_t data; uint32_t response; uint64_t due; };
    struct Write { uint32_t response, result; uint64_t due; bool exit; };
    std::vector<uint8_t> bytes = std::vector<uint8_t>(RAM_BYTES);
    std::deque<uint32_t> ar, aw;
    std::deque<Data> w;
    std::deque<Read> r;
    std::deque<Write> b;
    uint64_t cycle = 0;
    uint32_t random = 1, result = 0;
    bool done = false;

    void load(const std::string &path) {
        std::ifstream file(path, std::ios::binary);
        if (!file) throw std::runtime_error("cannot open image: " + path);
        if (path.size() >= 4 && path.substr(path.size() - 4) == ".bin") {
            file.read(reinterpret_cast<char *>(bytes.data()), bytes.size());
            if (file.peek() != std::char_traits<char>::eof())
                throw std::runtime_error("image exceeds 256 MiB RAM");
            return;
        }
        load_text(file);
    }

    void load_text(std::istream &file) {
        uint64_t address = 0;
        std::string line, token;
        while (std::getline(file, line)) {
            auto comment = line.find("//");
            if (comment != std::string::npos) line.resize(comment);
            comment = line.find('#');
            if (comment != std::string::npos) line.resize(comment);
            std::istringstream words(line);
            while (words >> token) {
                bool location = token[0] == '@';
                std::string digits = location ? token.substr(1) : token;
                if (digits.empty() || digits.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
                    throw std::runtime_error("invalid image token: " + token);
                uint64_t value = std::stoull(digits, nullptr, 16);
                if (location) {
                    if (value >= bytes.size()) throw std::runtime_error("image address out of range");
                    address = value;
                } else {
                    if (value > 255 || address >= bytes.size())
                        throw std::runtime_error("image byte/address out of range");
                    bytes[address++] = uint8_t(value);
                }
            }
        }
    }

    uint32_t response(uint32_t address) const {
        if (address & (BUS_BYTES - 1)) return 2; // SLVERR
        return uint64_t(address) + BUS_BYTES > bytes.size() ? 3 : 0; // DECERR / OKAY
    }

    void read(unsigned latency) {
        uint32_t address = ar.front(), status = response(address);
        uint32_t data = 0;
        ar.pop_front();
        if (!status)
            for (unsigned i = 0; i < BUS_BYTES; ++i) data |= uint32_t(bytes[address + i]) << (8 * i);
        r.push_back({data, status, cycle + latency});
    }

    void write(unsigned latency) {
        uint32_t address = aw.front();
        Data data = w.front();
        aw.pop_front();
        w.pop_front();
        // RV32 exits with a word store covering all four byte lanes.
        bool exit = address == EXIT_ADDRESS && data.strobe == 0x0f;
        uint32_t status = address == EXIT_ADDRESS ? (exit ? 0 : 2) : response(address);
        if (!status && !exit)
            for (unsigned i = 0; i < BUS_BYTES; ++i)
                if (data.strobe & (1u << i)) bytes[address + i] = uint8_t(data.data >> (8 * i));
        b.push_back({status, uint32_t(data.data), cycle + latency, exit});
    }

    void drive(Vstudent_top &top) const {
        top.arready = !top.reset && ar.size() < DEPTH;
        top.awready = !top.reset && aw.size() < DEPTH;
        top.wready = !top.reset && w.size() < DEPTH;
        top.rvalid = !top.reset && !r.empty() && r.front().due <= cycle;
        top.rdata = r.empty() ? 0 : r.front().data;
        top.rresp = r.empty() ? 0 : r.front().response;
        top.bvalid = !top.reset && !b.empty() && b.front().due <= cycle;
        top.bresp = b.empty() ? 0 : b.front().response;
    }

    // Called once per rising edge with settled, pre-edge pin values.
    void step(const Vstudent_top &top, unsigned latency) {
        if (top.reset) {
            ar.clear(); aw.clear(); w.clear(); r.clear(); b.clear();
            cycle = 0; random = 1; done = false; result = 0;
            return;
        }
        ++cycle;
        if (top.rvalid && top.rready) r.pop_front();
        if (top.bvalid && top.bready) {
            if (b.front().exit) { done = true; result = b.front().result; }
            b.pop_front();
        }
        bool do_read = !ar.empty() && r.size() < DEPTH;
        bool do_write = !aw.empty() && !w.empty() && b.size() < DEPTH;
        bool write_first = false;
        if (do_read && do_write) {
            random ^= random << 13; random ^= random >> 17; random ^= random << 5;
            write_first = random & 1;
        }
        if (do_write && write_first) write(latency);
        if (do_read) read(latency);
        if (do_write && !write_first) write(latency);
        // Newly accepted requests become eligible on the following edge.
        if (top.arvalid && top.arready) ar.push_back(top.araddr);
        if (top.awvalid && top.awready) aw.push_back(top.awaddr);
        if (top.wvalid && top.wready) w.push_back({top.wdata, top.wstrb});
    }
};

uint64_t decimal(const std::string &text, const char *name, uint64_t maximum) {
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
        throw std::runtime_error(std::string("invalid ") + name);
    uint64_t value = std::stoull(text);
    if (value > maximum) throw std::runtime_error(std::string(name) + " out of range");
    return value;
}

int main(int argc, char **argv) {
    const bool oj = argc == 1;
    if (!oj && argc != 5 && argc != 6) {
        std::cerr << "usage: sim IMAGE EXPECTED MAX_CYCLES LATENCY [WAVE]\n"
                  << "       code < TEST.in  (OJ mode, no arguments)\n";
        return 2;
    }
    try {
        uint32_t expected = 0;
        std::string limit_text, latency_text;
        if (oj) {
            std::string magic, version;
            if (!(std::cin >> magic >> version >> limit_text >> latency_text)
                || magic != "CPU2026-OJ" || version != "1")
                throw std::runtime_error("expected CPU2026-OJ 1 header, cycle limit and latency");
        } else {
            expected = uint32_t(decimal(argv[2], "expected result", 0xffffffff));
            limit_text = argv[3];
            latency_text = argv[4];
        }
        uint64_t limit = decimal(limit_text, "cycle limit", (uint64_t(1) << 63) - 1);
        unsigned latency = unsigned(decimal(latency_text, "latency", 1000000));
        if (!limit || !latency) throw std::runtime_error("cycle limit and latency must be positive");
        Memory memory;
        if (oj) memory.load_text(std::cin);
        else memory.load(argv[1]);
        VerilatedContext context;
        context.commandArgs(argc, argv);
        context.traceEverOn(argc == 6);
        Vstudent_top top{&context};
        VerilatedVcdC trace;
        if (argc == 6) {
            top.trace(&trace, 99);
            trace.open(argv[5]);
            if (!trace.isOpen()) throw std::runtime_error("cannot open waveform");
        }
        PipelineStats pipeline;
        const bool cpu_stats=std::getenv("CPU_STATS")!=nullptr;
        const bool predictor_stats = std::getenv("PREDICTOR_STATS") != nullptr;
        uint64_t branches=0, mispredicts=0, taken=0, gshare_correct=0, local_correct=0;
        uint64_t gshare_selected=0, disagreements=0;
        auto tick = [&]() {
            top.clock = 0;
            memory.drive(top);
            top.eval();
            if(cpu_stats && !top.reset)pipeline.sample(top.rootp,0);
            uint32_t predictor_res=0;
            if(predictor_stats && predictorUpdate(top.rootp,predictor_res,0)) {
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
            if (argc == 6) trace.dump(context.time());
            context.timeInc(1);
            memory.step(top, latency);
            top.clock = 1;
            top.eval();
            if (argc == 6) trace.dump(context.time());
            context.timeInc(1);
        };
        top.reset = 1;
        for (unsigned i = 0; i < 5; ++i) tick();
        top.reset = 0;
        while (!memory.done && memory.cycle < limit && !context.gotFinish()) tick();
        top.final();
        if (argc == 6) trace.close();
        if (oj) {
            if (!memory.done) {
                std::cerr << "FAIL: timeout or finish before exit write response; cycles="
                          << memory.cycle << '\n';
                return 1;
            }
            std::cout << memory.result << '\n';
            std::cerr << "CPU2026 cycles=" << memory.cycle << '\n';
            if(cpu_stats)pipeline.print();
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
            return 0;
        }
        bool pass = memory.done && memory.result == expected;
        std::cout << (pass ? "PASS" : "FAIL") << " cycles=" << memory.cycle;
        if (memory.done) std::cout << " result=" << memory.result << " expected=" << expected;
        else std::cout << " (timeout or finish before exit write response)";
        std::cout << '\n';
        return pass ? 0 : 1;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
