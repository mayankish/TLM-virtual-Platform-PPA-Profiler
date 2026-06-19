// byte_enable.h
//
// Reproduces the byte-enable (PSTRB) generation logic of the real
// ahb_to_apb_bridge.sv `gen_pstrb()` function: given a transfer size
// (1, 2, or 4 bytes) and the low address bits, compute which of the
// 4 byte lanes in a 32-bit word are written.
#pragma once
#include <cstdint>

inline uint8_t compute_byte_enables(uint32_t addr, uint8_t size_bytes) {
    uint32_t off = addr & 0x3u;
    switch (size_bytes) {
        case 1:  return static_cast<uint8_t>(1u << off);
        case 2:  return static_cast<uint8_t>(0x3u << (off & 0x2u));
        case 4:  return 0xFu;
        default: return 0xFu;
    }
}
