// transaction.h
// Plain transaction record used by the profiler and the CSV writers.
#pragma once
#include <systemc.h>
#include <string>
#include <cstdint>

enum class TxnKind   { READ, WRITE };
enum class TxnSource { CPU, DMA };
enum class TxnResult { OK, ERROR };

struct TxnRecord {
    sc_core::sc_time start_time;
    sc_core::sc_time end_time;
    TxnKind          kind;
    TxnSource        source;
    uint32_t         addr;
    uint8_t          size_bytes;
    TxnResult        result;
    int              wait_states; // extra ACCESS-phase wait cycles seen

    double latency_ns() const {
        return (end_time - start_time).to_seconds() * 1e9;
    }
};

inline const char* to_string(TxnKind k)   { return k == TxnKind::READ  ? "READ"  : "WRITE"; }
inline const char* to_string(TxnSource s) { return s == TxnSource::CPU ? "CPU"   : "DMA";    }
inline const char* to_string(TxnResult r) { return r == TxnResult::OK  ? "OK"    : "ERROR";  }
