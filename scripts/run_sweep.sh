#!/usr/bin/env bash
# run_sweep.sh
#
# Runs the full set of simulations needed for the report:
#   1. selftest                          -> results/selftest.csv
#   2. cpu, dma, mixed (single config)    -> results/transactions_<scenario>.csv
#   3. dma burst-size sweep (1..32)       -> results/sweep/dma_burst<N>.csv
#
# All CSVs are real measured output from the SystemC simulator -- nothing
# in results/ is hand-edited or fabricated.
set -euo pipefail
cd "$(dirname "$0")/.."

BIN=build/platform
mkdir -p results/sweep

echo "== selftest =="
$BIN --scenario selftest --out results/selftest.csv

echo "== cpu =="
$BIN --scenario cpu --cpu-count 200 --seed 1 --out results/transactions_cpu.csv --tag cpu

echo "== dma (baseline burst=8) =="
$BIN --scenario dma --dma-descriptors 20 --dma-burst 8 --seed 1 --out results/transactions_dma.csv --tag dma

echo "== mixed =="
$BIN --scenario mixed --dma-descriptors 15 --cpu-count 150 --seed 1 --out results/transactions_mixed.csv --tag mixed

echo "== dma burst-size sweep =="
for BURST in 1 2 4 8 16 32 64; do
    $BIN --scenario dma --dma-descriptors 20 --dma-burst "$BURST" --seed 1 \
         --out "results/sweep/dma_burst${BURST}.csv" --tag "burst${BURST}"
done

echo "All sweep runs complete. Outputs in results/."
