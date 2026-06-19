// sc_main.cpp
// Top-level virtual platform: TrafficGenerator -> AhbApbBridge -> ApbTarget.
//
// Usage:
//   platform --scenario {selftest|cpu|dma|mixed} [--cpu-count N]
//            [--dma-descriptors N] [--dma-burst N] [--seed N]
//            [--out results/transactions.csv] [--tag label]
#include <systemc.h>
#include "apb_target.h"
#include "ahb_apb_bridge.h"
#include "traffic_generator.h"
#include "profiler.h"
#include <cstring>
#include <string>
#include <iostream>

int sc_main(int argc, char* argv[]) {
    WorkloadConfig cfg;
    std::string out_path = "results/transactions.csv";
    std::string tag = "";

    for (int i = 1; i < argc; ++i) {
        auto arg = [&](const char* flag) { return std::strcmp(argv[i], flag) == 0 && i + 1 < argc; };
        if (arg("--scenario"))        cfg.scenario = argv[++i];
        else if (arg("--cpu-count"))   cfg.cpu_count = std::atoi(argv[++i]);
        else if (arg("--dma-descriptors")) cfg.dma_descriptors = std::atoi(argv[++i]);
        else if (arg("--dma-burst"))   cfg.dma_burst = std::atoi(argv[++i]);
        else if (arg("--seed"))        cfg.seed = static_cast<unsigned>(std::atoi(argv[++i]));
        else if (arg("--out"))         out_path = argv[++i];
        else if (arg("--tag"))          tag = argv[++i];
    }
    if (tag.empty()) tag = cfg.scenario;

    ApbTarget        target("apb_target", cfg.base_addr, cfg.num_regs);
    AhbApbBridge      bridge("bridge");
    Profiler          profiler;
    TrafficGenerator  gen("traffic_gen", target, profiler, cfg);

    gen.initiator_socket.bind(bridge.ahb_target_socket);
    bridge.apb_initiator_socket.bind(target.target_socket);

    sc_start();

    profiler.write_csv(out_path, tag);

    std::cout << "\n[platform] scenario=" << cfg.scenario
              << " transactions=" << profiler.transactions().size()
              << " bridge_errors=" << bridge.error_count()
              << " sim_time=" << sc_time_stamp()
              << " csv=" << out_path << "\n";

    if (cfg.scenario == "selftest")
        return gen.fail_count > 0 ? 1 : 0;
    return 0;
}
