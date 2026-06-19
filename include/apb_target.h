// apb_target.h
//
// TLM-2.0 model of the APB4 register-file slave used in the real
// tb_ahb_to_apb.sv testbench: an 8 x 32-bit register file at a configurable
// base address, with two runtime knobs that mirror the testbench's BFM
// exactly:
//   - pready_dly    : extra ACCESS-phase wait cycles before PREADY (models
//                      `pready_dly` in tb_ahb_to_apb.sv)
//   - force_error    : inject PSLVERR on the next transfer (models
//                      `force_pslverr`)
#pragma once
#include <systemc.h>
#include <tlm.h>
#include <tlm_utils/simple_target_socket.h>
#include <array>
#include <vector>
#include <cstring>
#include <algorithm>
#include "bridge_timing.h"
#include "byte_enable.h"

class ApbTarget : public sc_core::sc_module {
public:
    tlm_utils::simple_target_socket<ApbTarget> target_socket;

    explicit ApbTarget(sc_core::sc_module_name name, uint32_t base_addr = 0x4000'0000u,
                        int num_regs = 8)
        : sc_module(name), target_socket("target_socket"), base_addr_(base_addr),
          regs_(static_cast<size_t>(num_regs), 0)
    {
        target_socket.register_b_transport(this, &ApbTarget::b_transport);
        for (size_t i = 0; i < regs_.size(); ++i)
            regs_[i] = 0xDEAD0000u | static_cast<uint32_t>(i);
    }

    // Extra ACCESS-phase wait states the slave will insert on the *next*
    // call (sticky until changed) -- mirrors tb_ahb_to_apb.sv `pready_dly`.
    void set_wait_states(int cycles) { pready_dly_ = cycles; }
    int  wait_states() const { return pready_dly_; }

    // Inject PSLVERR on the next single transfer only, then auto-clears --
    // mirrors the testbench's force_pslverr usage pattern (T7).
    void inject_error_once() { force_error_ = true; }

    uint32_t peek_reg(size_t idx) const { return regs_.at(idx); }

private:
    void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay) {
        const uint32_t addr = static_cast<uint32_t>(trans.get_address());
        const unsigned char* wdata = trans.get_data_ptr();
        const unsigned len = trans.get_data_length();
        const size_t idx = ((addr - base_addr_) >> 2) % regs_.size();

        // ACCESS phase: PREADY held low for `pready_dly_` extra cycles.
        delay += bridge_timing::cycles(pready_dly_);

        if (force_error_) {
            trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
            force_error_ = false; // single-shot, matches T7 usage
            return;
        }

        if (trans.get_command() == tlm::TLM_WRITE_COMMAND) {
            const uint8_t be = compute_byte_enables(addr, static_cast<uint8_t>(len));
            uint32_t word = regs_[idx];
            unsigned char* bytes = reinterpret_cast<unsigned char*>(&word);
            unsigned src = 0;
            for (int lane = 0; lane < 4; ++lane) {
                if (be & (1u << lane)) {
                    bytes[lane] = (src < len) ? wdata[src] : 0;
                    ++src;
                }
            }
            regs_[idx] = word;
        } else { // READ
            uint32_t word = regs_[idx];
            std::memcpy(trans.get_data_ptr(), &word, std::min<unsigned>(len, 4));
        }

        trans.set_response_status(tlm::TLM_OK_RESPONSE);
    }

    uint32_t base_addr_;
    std::vector<uint32_t> regs_;
    int  pready_dly_  = 0;
    bool force_error_ = false;
};
