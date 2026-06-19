// ahb_apb_bridge.h
//
// TLM-2.0 behavioral model of the real ahb_to_apb_bridge.sv FSM
// (IDLE -> SETUP -> ACCESS [-> ERR]). Sits between an upstream AHB-Lite-style
// initiator (the traffic generator) and a downstream APB4 target.
//
// Timing model (see bridge_timing.h for derivation from the real RTL):
//   1. SETUP_CYCLES fixed delay  (address phase -> APB SETUP)
//   2. forward transaction to the APB target, which adds its own
//      ACCESS-phase wait-state delay (PREADY)
//   3. if the target returned an error response, add ERROR_EXTRA_CYCLES
//      and remap the response to TLM_GENERIC_ERROR_RESPONSE (== PSLVERR)
//
// This is a synchronous (LT-style) b_transport chain: the bridge is a
// pure pass-through in terms of payload contents, and only adds timing +
// the error-extension behavior that the real FSM implements in hardware.
#pragma once
#include <systemc.h>
#include <tlm.h>
#include <tlm_utils/simple_target_socket.h>
#include <tlm_utils/simple_initiator_socket.h>
#include "bridge_timing.h"

class AhbApbBridge : public sc_core::sc_module {
public:
    tlm_utils::simple_target_socket<AhbApbBridge>    ahb_target_socket;   // upstream (AHB side)
    tlm_utils::simple_initiator_socket<AhbApbBridge>  apb_initiator_socket; // downstream (APB side)

    explicit AhbApbBridge(sc_core::sc_module_name name)
        : sc_module(name),
          ahb_target_socket("ahb_target_socket"),
          apb_initiator_socket("apb_initiator_socket")
    {
        ahb_target_socket.register_b_transport(this, &AhbApbBridge::b_transport);
    }

    uint64_t error_count() const { return error_count_; }

private:
    void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay) {
        // Phase 1: IDLE -> SETUP (fixed address-phase latency)
        delay += bridge_timing::cycles(bridge_timing::SETUP_CYCLES);

        // Phase 2: SETUP -> ACCESS, forwarded to the APB target. The target
        // adds its own wait-state delay and sets the response status.
        delay += bridge_timing::cycles(bridge_timing::ACCESS_MIN_CYCLES);
        apb_initiator_socket->b_transport(trans, delay);

        // Phase 3: ACCESS -> ERR, if the slave signalled PSLVERR, the real
        // bridge holds HREADYOUT low for one extra cycle before completing.
        if (trans.get_response_status() != tlm::TLM_OK_RESPONSE) {
            delay += bridge_timing::cycles(bridge_timing::ERROR_EXTRA_CYCLES);
            ++error_count_;
        }
    }

    uint64_t error_count_ = 0;
};
