// bridge_timing.h
//
// Timing constants for the AHB-to-APB bridge TLM model, derived directly
// from the documented behavior of the real RTL reference design
// (github.com/mayankish/AHB-to-APB, ahb_to_apb_bridge.sv):
//
//   - IDLE -> SETUP:   address phase accepted same cycle HSEL & HTRANS[1] & HREADY
//                      (bridge asserts PSEL, deasserts PENABLE)        -> 1 cycle
//   - SETUP -> ACCESS: PENABLE asserted; APB transfer is live          -> 1 cycle
//                      minimum, extended while slave PREADY==0
//   - ACCESS -> ERR:   on PSLVERR, bridge holds HREADYOUT low for one
//                      extra cycle before returning HRESP and
//                      completing the AHB transfer                    -> +1 cycle
//
// Net effect (matches the real bridge's documented "minimum 3 AHB cycles
// per transfer" and "2-cycle error response"):
//   normal transfer  = SETUP(1) + ACCESS(1 + wait_states)             cycles
//   error transfer   = SETUP(1) + ACCESS(1) + ERR(1)                  cycles
//
#pragma once
#include <systemc.h>

namespace bridge_timing {

// Bus clock period -- 100 MHz, matching tb_ahb_to_apb.sv (CLK_PERIOD = 10ns)
inline const sc_core::sc_time CLK_PERIOD(10, sc_core::SC_NS);

// Fixed pipeline phases, in clock cycles
constexpr int SETUP_CYCLES       = 1;  // AHB address phase -> APB SETUP
constexpr int ACCESS_MIN_CYCLES  = 1;  // APB ACCESS phase, PREADY==1 same cycle
constexpr int ERROR_EXTRA_CYCLES = 1;  // extra cycle held on PSLVERR

inline sc_core::sc_time cycles(int n) { return n * CLK_PERIOD; }

} // namespace bridge_timing
