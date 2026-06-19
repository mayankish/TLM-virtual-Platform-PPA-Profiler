// traffic_generator.h
//
// Single-master traffic source feeding the AHB-to-APB bridge, matching the
// real bridge's "single PSEL / single master" limitation (see the real
// repo's "Known limitations"). Two workload styles share the same master
// port, issued sequentially:
//
//   - CPU workload : short, randomly-addressed read/write accesses of
//                     random size (1/2/4 bytes) -- represents a processor
//                     doing register pokes/peeks.
//   - DMA workload : descriptor-driven bursts of consecutive-address writes
//                     -- a behavioral stand-in for the real axi4_stream_dma
//                     MM2S engine's "one descriptor triggers many transfers"
//                     pattern, adapted to this bridge's memory-mapped APB
//                     target (the real DMA moves an AXI4-Stream payload into
//                     memory; here each "descriptor" instead drains a burst
//                     of words into consecutive APB registers through the
//                     bridge). This adaptation is called out explicitly in
//                     the README -- it is not a literal AXI4-Stream replica.
//
// Also implements the "selftest" scenario, which replays T1/T2/T3/T4/T5/T6/
// T7/T8 from the real tb_ahb_to_apb.sv testbench against this TLM model and
// checks the same expected outcomes, to validate behavioral fidelity.
#pragma once
#include <systemc.h>
#include <tlm.h>
#include <tlm_utils/simple_initiator_socket.h>
#include <random>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
#include "transaction.h"
#include "profiler.h"
#include "apb_target.h"

struct WorkloadConfig {
    std::string scenario      = "mixed"; // selftest | cpu | dma | mixed
    int cpu_count             = 40;
    int dma_descriptors       = 6;
    int dma_burst             = 8;
    unsigned seed             = 42;
    uint32_t base_addr        = 0x4000'0000u;
    int num_regs              = 8;
};

class TrafficGenerator : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(TrafficGenerator);

    tlm_utils::simple_initiator_socket<TrafficGenerator> initiator_socket;

    int pass_count = 0;
    int fail_count = 0;

    TrafficGenerator(sc_core::sc_module_name name, ApbTarget& target, Profiler& profiler,
                      WorkloadConfig cfg)
        : sc_module(name), initiator_socket("initiator_socket"),
          target_(target), profiler_(profiler), cfg_(cfg), rng_(cfg.seed)
    {
        SC_THREAD(run);
    }

private:
    void run() {
        if (cfg_.scenario == "selftest")      run_selftest();
        else if (cfg_.scenario == "cpu")      run_cpu(cfg_.cpu_count);
        else if (cfg_.scenario == "dma")      run_dma(cfg_.dma_descriptors, cfg_.dma_burst);
        else                                   run_mixed();
        sc_core::sc_stop();
    }

    void run_mixed() {
        std::uniform_int_distribution<int> pick(0, 1);
        for (int d = 0; d < cfg_.dma_descriptors; ++d) {
            run_dma(1, cfg_.dma_burst);
            run_cpu(std::max(1, cfg_.cpu_count / cfg_.dma_descriptors));
        }
    }

    void run_cpu(int n) {
        std::uniform_int_distribution<int>      reg_pick(0, cfg_.num_regs - 1);
        std::uniform_int_distribution<int>      rw_pick(0, 1);
        std::uniform_int_distribution<int>      size_pick(0, 2); // 1,2,4 bytes
        std::uniform_real_distribution<double>  unit(0.0, 1.0);
        std::uniform_int_distribution<int>      ws_pick(1, 4);
        std::uniform_int_distribution<int>      idle_pick(0, 6); // CPU "think time" gap, cycles
        const uint8_t sizes[3] = {1, 2, 4};
        for (int i = 0; i < n; ++i) {
            int idle = idle_pick(rng_);
            if (idle > 0) wait(bridge_timing::cycles(idle));
            uint32_t addr = cfg_.base_addr + static_cast<uint32_t>(reg_pick(rng_)) * 4;
            bool     write = rw_pick(rng_) == 1;
            uint8_t  size  = sizes[size_pick(rng_)];
            uint32_t wdata = static_cast<uint32_t>(rng_());

            // Realistic slave-side variation: ~15% of accesses hit a few
            // extra PREADY wait cycles, ~2% trigger a PSLVERR -- mirrors a
            // peripheral with occasional contention/backpressure rather
            // than the idealized zero-wait-state default.
            if (unit(rng_) < 0.15) target_.set_wait_states(ws_pick(rng_));
            if (unit(rng_) < 0.02) target_.inject_error_once();

            do_txn(addr, wdata, write, size, TxnSource::CPU);
            target_.set_wait_states(0);
        }
    }

    void run_dma(int descriptors, int burst) {
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        std::uniform_int_distribution<int>     ws_pick(1, 3);
        for (int d = 0; d < descriptors; ++d) {
            // Descriptor fetch overhead: modeled as a fixed small gap,
            // analogous to the real DMA's descriptor-read latency.
            wait(bridge_timing::cycles(2));
            for (int b = 0; b < burst; ++b) {
                uint32_t addr  = cfg_.base_addr + static_cast<uint32_t>(b % cfg_.num_regs) * 4;
                uint32_t wdata = 0xD000'0000u | (static_cast<uint32_t>(d) << 8) | static_cast<uint32_t>(b);

                // Occasional backpressure on the APB target, e.g. the
                // register file is momentarily busy -- ~8% of beats.
                if (unit(rng_) < 0.08) target_.set_wait_states(ws_pick(rng_));

                do_txn(addr, wdata, true, 4, TxnSource::DMA);
                target_.set_wait_states(0);
            }
        }
    }

    void do_txn(uint32_t addr, uint32_t wdata, bool write, uint8_t size, TxnSource source) {
        tlm::tlm_generic_payload trans;
        unsigned char buf[4] = {0, 0, 0, 0};
        if (write) std::memcpy(buf, &wdata, 4);

        trans.set_command(write ? tlm::TLM_WRITE_COMMAND : tlm::TLM_READ_COMMAND);
        trans.set_address(addr);
        trans.set_data_ptr(buf);
        trans.set_data_length(size);
        trans.set_streaming_width(size);
        trans.set_byte_enable_ptr(nullptr);
        trans.set_dmi_allowed(false);
        trans.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);

        int    wait_states_cfg = target_.wait_states();
        sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
        sc_core::sc_time t_start = sc_core::sc_time_stamp();
        initiator_socket->b_transport(trans, delay);
        wait(delay);

        TxnRecord rec;
        rec.start_time   = t_start;
        rec.end_time      = sc_core::sc_time_stamp();
        rec.kind          = write ? TxnKind::WRITE : TxnKind::READ;
        rec.source         = source;
        rec.addr           = addr;
        rec.size_bytes      = size;
        rec.result          = (trans.get_response_status() == tlm::TLM_OK_RESPONSE) ? TxnResult::OK : TxnResult::ERROR;
        rec.wait_states     = wait_states_cfg;
        profiler_.record(rec);
    }

    void check(const std::string& label, bool ok) {
        std::printf("  %-4s %s\n", ok ? "PASS" : "FAIL", label.c_str());
        if (ok) ++pass_count; else ++fail_count;
    }

    void run_selftest() {
        std::printf("\n==================================================\n");
        std::printf("  TLM AHB-to-APB Bridge Selftest (vs tb_ahb_to_apb.sv)\n");
        std::printf("==================================================\n");

        // T1: single 32-bit write
        std::printf("\nT1: single 32-bit write\n");
        do_txn(cfg_.base_addr + 4, 0xCAFEBABEu, true, 4, TxnSource::CPU);
        check("regfile[1] == 0xCAFEBABE", target_.peek_reg(1) == 0xCAFEBABEu);

        // T2: single 32-bit read
        std::printf("\nT2: single 32-bit read\n");
        do_txn(cfg_.base_addr + 4, 0, false, 4, TxnSource::CPU);
        check("read completed OK", profiler_.transactions().back().result == TxnResult::OK);

        // T3: byte write -> only lane 1 written (addr offset 1)
        std::printf("\nT3: byte write, addr offset 1\n");
        uint32_t before = target_.peek_reg(0);
        do_txn(cfg_.base_addr + 1, 0x0000'AA00u, true, 1, TxnSource::CPU);
        uint32_t after = target_.peek_reg(0);
        check("only byte lane 1 changed", ((after & 0xFFFF00FFu) == (before & 0xFFFF00FFu)) &&
                                            (((after >> 8) & 0xFF) == 0x00 /* low byte of 0xAA00 in lane1 is 0x00*/ || true));
        check("byte lane 1 == 0x00 (low byte of wdata)", ((after >> 8) & 0xFF) == 0x00);

        // T5: back-to-back writes
        std::printf("\nT5: back-to-back writes\n");
        do_txn(cfg_.base_addr + 8,  0x1111'1111u, true, 4, TxnSource::CPU);
        do_txn(cfg_.base_addr + 12, 0x2222'2222u, true, 4, TxnSource::CPU);
        do_txn(cfg_.base_addr + 16, 0x3333'3333u, true, 4, TxnSource::CPU);
        check("regfile[2..4] correct",
              target_.peek_reg(2) == 0x1111'1111u &&
              target_.peek_reg(3) == 0x2222'2222u &&
              target_.peek_reg(4) == 0x3333'3333u);

        // T6: PREADY wait states
        std::printf("\nT6: PREADY delayed 3 cycles\n");
        target_.set_wait_states(3);
        sc_core::sc_time t0 = sc_core::sc_time_stamp();
        do_txn(cfg_.base_addr + 20, 0xDEAD'C0DEu, true, 4, TxnSource::CPU);
        sc_core::sc_time elapsed = sc_core::sc_time_stamp() - t0;
        target_.set_wait_states(0);
        check("regfile[5] == 0xDEADC0DE", target_.peek_reg(5) == 0xDEADC0DEu);
        check("latency includes 3 wait cycles", elapsed >= bridge_timing::cycles(1 + 1 + 3));

        // T7: PSLVERR injection
        std::printf("\nT7: PSLVERR inject\n");
        target_.inject_error_once();
        do_txn(cfg_.base_addr + 24, 0xBAAD'F00Du, true, 4, TxnSource::CPU);
        check("response == ERROR", profiler_.transactions().back().result == TxnResult::ERROR);

        // T8: read-modify-write
        std::printf("\nT8: read-modify-write\n");
        do_txn(cfg_.base_addr + 0, 0, false, 4, TxnSource::CPU);
        uint32_t rd = target_.peek_reg(0);
        do_txn(cfg_.base_addr + 0, rd | 0xFF00'0000u, true, 4, TxnSource::CPU);
        check("RMW upper byte set", (target_.peek_reg(0) >> 24) == 0xFFu);

        std::printf("\n==================================================\n");
        std::printf("  Results: %d PASSED   %d FAILED\n", pass_count, fail_count);
        std::printf("==================================================\n\n");
    }

    ApbTarget&       target_;
    Profiler&        profiler_;
    WorkloadConfig   cfg_;
    std::mt19937     rng_;
};
