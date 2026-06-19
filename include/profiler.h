// profiler.h
// Records every transaction issued through the platform and writes it to
// CSV for the offline Python analysis in scripts/generate_report.py.
#pragma once
#include <vector>
#include <fstream>
#include <iomanip>
#include "transaction.h"

class Profiler {
public:
    void record(const TxnRecord& rec) { txns_.push_back(rec); }

    const std::vector<TxnRecord>& transactions() const { return txns_; }

    void write_csv(const std::string& path, const std::string& scenario_tag) const {
        std::ofstream f(path);
        f << "scenario,start_ns,end_ns,latency_ns,kind,source,addr_hex,size_bytes,result,wait_states\n";
        for (const auto& t : txns_) {
            f << scenario_tag << ","
              << std::fixed << std::setprecision(2) << (t.start_time.to_seconds() * 1e9) << ","
              << (t.end_time.to_seconds() * 1e9) << ","
              << t.latency_ns() << ","
              << to_string(t.kind) << ","
              << to_string(t.source) << ","
              << "0x" << std::hex << t.addr << std::dec << ","
              << static_cast<int>(t.size_bytes) << ","
              << to_string(t.result) << ","
              << t.wait_states << "\n";
        }
    }

private:
    std::vector<TxnRecord> txns_;
};
