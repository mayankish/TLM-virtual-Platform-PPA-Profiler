# TLM Virtual Platform & PPA Profiler — AHB-to-APB / DMA

## Overview

A SystemC TLM-2.0 virtual platform that models the timing behavior of a real
AHB-to-APB bridge and a descriptor-driven DMA traffic pattern, instrumented
with a transaction-level profiler that measures per-transaction latency,
bus utilization over time, and DMA throughput as a function of burst size.

This project extends two existing RTL portfolio projects —
[AHB-to-APB](https://github.com/mayankish/AHB-to-APB) and
`AXI4_STREAM_DMA` — by lifting their documented, RTL-verified timing
behavior up to a behavioral, simulation-fast TLM-2.0 abstraction, and adding
the kind of automated PPA (performance) reporting that a system-modeling
role at Infineon would expect: run a scenario, get latency histograms,
a utilization timeline, and a throughput-vs-configuration sweep, all
generated from real simulator output.

## Architecture

```
TrafficGenerator  --b_transport-->  AhbApbBridge  --b_transport-->  ApbTarget
 (single master,                    (SETUP + ACCESS                (8x32-bit
  cpu/dma workloads,                 + error-extension               register file,
  selftest scenario)                 timing, derived from            PREADY wait states,
                                      ahb_to_apb_bridge.sv FSM)       PSLVERR injection)
        |
        v
   Profiler (per-txn CSV log)  -->  scripts/generate_report.py  -->  results/*.png, report.md
```

- **TrafficGenerator** is the single AHB-Lite-style master (the real bridge
  supports only one `PSEL` source, so this model does too). It issues two
  workload styles through the same port: short random CPU register
  accesses, and descriptor-driven DMA bursts of consecutive-address writes
  (a behavioral stand-in for `AXI4_STREAM_DMA`'s "one descriptor triggers
  many transfers" pattern — see *Data Sources / Assumptions*).
- **AhbApbBridge** is a `b_transport` pass-through that adds the real
  bridge's documented timing: a fixed SETUP cycle, a minimum ACCESS cycle,
  and a one-cycle extension when the target signals an error — taken
  directly from `ahb_to_apb_bridge.sv`'s FSM (`IDLE → SETUP → ACCESS [→ ERR]`).
- **ApbTarget** is an 8×32-bit register file with the same two runtime
  knobs as the real testbench's APB slave BFM (`pready_dly`, `force_pslverr`),
  plus the same byte-enable (PSTRB-equivalent) logic for sub-word writes.
- **Profiler** records every transaction (timestamps, address, size, source,
  result, configured wait states) to CSV; nothing else in the platform
  touches the filesystem.

## Tech Stack

- SystemC 2.3.3 (Accellera reference implementation) + TLM-2.0 (`tlm_utils::simple_target_socket` / `simple_initiator_socket`, `b_transport`)
- C++17, GNU Make
- Python 3 (pandas, matplotlib) for offline PPA reporting
- Reference RTL/testbench: [AHB-to-APB](https://github.com/mayankish/AHB-to-APB) (`ahb_to_apb_bridge.sv`, `tb_ahb_to_apb.sv`)

## Repo Structure

```
include/              Header-only TLM modules
  bridge_timing.h        Timing constants derived from the real RTL/README
  byte_enable.h           PSTRB-equivalent byte-enable computation
  transaction.h            Per-transaction record struct
  profiler.h                CSV-writing transaction recorder
  apb_target.h               APB4 register-file target model
  ahb_apb_bridge.h            AHB-to-APB TLM bridge model
  traffic_generator.h          CPU/DMA workload generator + selftest scenario
src/
  sc_main.cpp             Platform top-level, CLI parsing, wiring
scripts/
  run_sweep.sh             Runs all scenarios + the DMA burst-size sweep
  generate_report.py        Produces plots, sweep_throughput.csv, report.md
results/                  All real, committed simulator output (see Results)
docs/                     Supplementary notes
tb/                       (reserved for future co-simulation / RTL cross-check)
Makefile
```

## Setup & Build

Requires a C++17 compiler and SystemC 2.3.3+ with TLM-2.0 headers.

```bash
# Ubuntu/Debian
sudo apt-get install libsystemc-dev iverilog   # iverilog optional, for future RTL cross-checks

# If libsystemc-dev is unavailable from your distro's repos, download the
# .deb packages directly from archive.ubuntu.com and extract without root:
#   dpkg-deb -x libsystemc_2.3.3-5.1_amd64.deb     sysroot
#   dpkg-deb -x libsystemc-dev_2.3.3-5.1_amd64.deb sysroot
# then build with: make SYSTEMC_HOME=sysroot/usr

make                 # builds build/platform
```

This is exactly how the platform was built and validated for this repo's
committed results (no root access, packages pulled from `archive.ubuntu.com`
and extracted with `dpkg-deb -x`).

## How to Run

```bash
make test                       # runs the selftest scenario (9 checks vs the real testbench)
make run                        # one mixed cpu+dma run -> results/transactions.csv
bash scripts/run_sweep.sh       # full set: selftest, cpu, dma, mixed, + 7-point burst sweep
python3 scripts/generate_report.py   # regenerate plots + report.md from results/*.csv
```

Useful flags on `build/platform` directly:
`--scenario {selftest|cpu|dma|mixed} --cpu-count N --dma-descriptors N --dma-burst N --seed N --out path.csv --tag label`

## Results

All figures below are regenerated by `scripts/generate_report.py` from the
committed CSVs in `results/` — see `results/report.md` for the full
machine-generated summary.

| Metric | Value |
|---|---|
| Selftest checks (vs real `tb_ahb_to_apb.sv` T1/T2/T3/T5/T6/T7/T8) | **9/9 PASS** |
| Total transactions analyzed (cpu+dma+mixed runs) | 630 |
| CPU mean / median / p95 latency | 24.14 / 20 / 50 ns |
| DMA mean / median / p95 latency | 21.86 / 20 / 40 ns |
| PSLVERR (error) responses observed | 14 |
| Mixed-scenario bus utilization | 55.7% |
| DMA throughput, burst=1 → burst=64 | 100 → 181 MB/s |

- `results/latency_histogram.png` — CPU vs DMA latency distribution
- `results/utilization_timeline.png` — bus utilization in 100ns windows, mixed scenario (clear burst/idle structure)
- `results/throughput_vs_burst_size.png` — DMA effective throughput vs. descriptor burst size (1..64), showing descriptor-fetch overhead amortizing as burst size grows
- `results/sweep_throughput.csv`, `results/transactions_*.csv`, `results/sweep/*.csv` — raw data behind every plot

## Data Sources / Assumptions

- **Bridge timing** (SETUP/ACCESS/error-extension cycle counts) is taken
  directly from the real, RTL-verified `ahb_to_apb_bridge.sv` FSM and its
  README (formally verified with SymbiYosys, simulated with the directed
  testbench `tb_ahb_to_apb.sv`). This model's `selftest` scenario replays
  that testbench's T1/T2/T3/T5/T6/T7/T8 cases against the TLM model and
  checks the same expected outcomes (9/9 PASS) — see `traffic_generator.h`.
- **DMA workload is a behavioral adaptation, not a literal AXI4-Stream
  replica.** The real `AXI4_STREAM_DMA` moves an AXI4-Stream payload into
  memory via a FIFO-decoupled, descriptor-driven engine. This platform's
  bridge is AHB/APB (memory-mapped), so the DMA workload here is modeled as
  "one descriptor triggers a burst of consecutive-address writes through
  the same single master port" — preserving the descriptor-driven,
  burst-oriented traffic *shape* of the real DMA without claiming
  signal-level equivalence to AXI4-Stream framing. This is stated explicitly
  so the throughput/latency numbers are not mistaken for AXI4-Stream
  DMA measurements.
- **CPU workload, wait-state/error rates, and idle "think time" are
  synthetic**, chosen to produce a realistic mix of best-case and
  backpressure/error conditions for the profiler to characterize (~15%
  of CPU and ~8% of DMA beats hit 1-4 extra PREADY wait cycles; ~2% of CPU
  accesses trigger PSLVERR; CPU accesses have a random 0-6 cycle gap).
  These rates are clearly synthetic and are documented here and in
  `traffic_generator.h` — they are not measured from any real system.
- All numbers in `results/` are the actual output of `build/platform` runs
  via `scripts/run_sweep.sh`, post-processed by `scripts/generate_report.py`.
  No figure or statistic in this README or in `report.md` was hand-entered.

## JD Requirement Mapping

| Infineon JD requirement | Where this project addresses it |
|---|---|
| System-level / virtual-platform modeling | SystemC TLM-2.0 platform (`include/`, `src/sc_main.cpp`) |
| PPA quantification & automated reporting | `Profiler` CSV logging + `scripts/generate_report.py` (latency, utilization, throughput) |
| Bridging RTL detail to system-level abstraction | Bridge/target timing model derived directly from real, formally-verified RTL (`ahb_to_apb_bridge.sv`) |
| Validation discipline | `selftest` scenario cross-checks the TLM model against the real testbench's directed test cases |
| Tooling/automation mindset | Shell sweep harness + Python report generation, fully reproducible from `make` |

## Limitations & Future Work

- **Non-pipelined per-transaction model.** Each transaction's SETUP+ACCESS
  phases are modeled as fully sequential; the real AHB-Lite pipeline
  overlaps address/data phases of back-to-back transfers. Back-to-back
  throughput here is therefore a conservative/simplified estimate relative
  to a literal cycle-accurate RTL count, even though wait-state and error
  timing match the real FSM exactly.
- **No bit-exact RTL cross-check yet.** The `selftest` scenario validates
  *behavior* (expected register values, response codes, relative timing)
  against the real `tb_ahb_to_apb.sv` test cases, but does not yet replay
  the same stimulus through an `iverilog` simulation of the actual
  `ahb_to_apb_bridge.sv` and diff cycle-by-cycle signal traces. That bit-exact
  parity check is a natural next step, since Icarus Verilog is already part
  of this repo's verified toolchain.
- **DMA model is behavioral, not AXI4-Stream-accurate** (see *Data Sources*).
  A literal AXI4-Stream TLM socket layer (`tlm::tlm_base_protocol_types`
  with stream-specific extensions) would be a natural extension.
- **Single master only**, matching the real bridge's documented limitation
  — no bus arbitration model is implemented.
- **No nb_transport/AT-style phased timing.** The model uses `b_transport`
  with explicit `wait()` calls, which captures cycle-level timing fidelity
  but not the full AT protocol (`BEGIN_REQ`/`END_REQ`/...). Worth adding if
  this platform needs to interoperate with other AT-style TLM models.

## License

MIT
