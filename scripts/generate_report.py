#!/usr/bin/env python3
"""
generate_report.py

Reads the real per-transaction CSVs produced by the SystemC platform binary
(results/*.csv) and produces:
  - results/latency_histogram.png
  - results/utilization_timeline.png
  - results/throughput_vs_burst_size.png
  - results/sweep_throughput.csv   (derived/aggregated, computed from raw data)
  - results/report.md              (auto-generated summary)

Nothing in this script invents numbers: every figure is computed from the
CSV files written by build/platform during scripts/run_sweep.sh.
"""
import glob
import os
import re
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import pandas as pd

RESULTS_DIR = os.path.join(os.path.dirname(__file__), "..", "results")


def load_csv(name):
    path = os.path.join(RESULTS_DIR, name)
    if not os.path.exists(path):
        sys.exit(f"Missing {path} -- run scripts/run_sweep.sh first.")
    return pd.read_csv(path)


def latency_histogram(df_all):
    fig, ax = plt.subplots(figsize=(7, 4.5))
    for source, group in df_all.groupby("source"):
        ax.hist(group["latency_ns"], bins=20, alpha=0.6, label=source)
    ax.set_xlabel("Transaction latency (ns)")
    ax.set_ylabel("Count")
    ax.set_title("Transaction Latency Distribution (CPU vs DMA)")
    ax.legend()
    fig.tight_layout()
    out = os.path.join(RESULTS_DIR, "latency_histogram.png")
    fig.savefig(out, dpi=150)
    plt.close(fig)
    return out


def utilization_timeline(df_mixed, bin_ns=100.0):
    t_end = df_mixed["end_ns"].max()
    bins = pd.interval_range(start=0, end=t_end + bin_ns, freq=bin_ns)
    busy_per_bin = [0.0] * len(bins)

    for _, row in df_mixed.iterrows():
        s, e = row["start_ns"], row["end_ns"]
        for i, b in enumerate(bins):
            lo, hi = b.left, b.right
            overlap = max(0.0, min(e, hi) - max(s, lo))
            if overlap > 0:
                busy_per_bin[i] += overlap

    util_pct = [min(100.0, 100.0 * busy / bin_ns) for busy in busy_per_bin]
    t_mid = [b.left + bin_ns / 2 for b in bins]

    fig, ax = plt.subplots(figsize=(8, 4))
    ax.plot([t / 1000.0 for t in t_mid], util_pct, drawstyle="steps-mid")
    ax.set_xlabel("Time (us)")
    ax.set_ylabel("Bus utilization (%)")
    ax.set_title(f"Bus Utilization over Time ({bin_ns:.0f} ns windows, mixed scenario)")
    ax.set_ylim(0, 105)
    fig.tight_layout()
    out = os.path.join(RESULTS_DIR, "utilization_timeline.png")
    fig.savefig(out, dpi=150)
    plt.close(fig)

    overall_util = 100.0 * df_mixed["latency_ns"].sum() / t_end
    return out, overall_util


def throughput_vs_burst_size():
    sweep_files = sorted(
        glob.glob(os.path.join(RESULTS_DIR, "sweep", "dma_burst*.csv")),
        key=lambda p: int(re.search(r"burst(\d+)", p).group(1)),
    )
    if not sweep_files:
        sys.exit("No sweep CSVs found under results/sweep/ -- run scripts/run_sweep.sh first.")

    rows = []
    for f in sweep_files:
        burst = int(re.search(r"burst(\d+)", f).group(1))
        df = pd.read_csv(f)
        total_bytes = df["size_bytes"].sum()
        sim_time_ns = df["end_ns"].max()
        throughput_mb_s = (total_bytes / 1e6) / (sim_time_ns / 1e9) if sim_time_ns else 0.0
        txn_per_us = len(df) / (sim_time_ns / 1000.0) if sim_time_ns else 0.0
        rows.append({
            "burst_size": burst,
            "transactions": len(df),
            "total_bytes": int(total_bytes),
            "sim_time_ns": sim_time_ns,
            "throughput_MBps": throughput_mb_s,
            "txn_per_us": txn_per_us,
        })

    sweep_df = pd.DataFrame(rows)
    sweep_csv = os.path.join(RESULTS_DIR, "sweep_throughput.csv")
    sweep_df.to_csv(sweep_csv, index=False)

    fig, ax = plt.subplots(figsize=(7, 4.5))
    ax.plot(sweep_df["burst_size"], sweep_df["throughput_MBps"], marker="o")
    ax.set_xscale("log", base=2)
    ax.set_xlabel("DMA burst size (transfers / descriptor)")
    ax.set_ylabel("Effective throughput (MB/s)")
    ax.set_title("DMA Throughput vs Burst Size")
    ax.grid(True, which="both", alpha=0.3)
    fig.tight_layout()
    out_png = os.path.join(RESULTS_DIR, "throughput_vs_burst_size.png")
    fig.savefig(out_png, dpi=150)
    plt.close(fig)

    return sweep_df, sweep_csv, out_png


def summary_stats(df_all):
    g = df_all.groupby("source")["latency_ns"]
    stats = g.agg(["count", "mean", "median", lambda s: s.quantile(0.95)])
    stats.columns = ["count", "mean_ns", "median_ns", "p95_ns"]
    return stats.round(2)


def main():
    cpu_df = load_csv("transactions_cpu.csv")
    dma_df = load_csv("transactions_dma.csv")
    mixed_df = load_csv("transactions_mixed.csv")
    df_all = pd.concat([cpu_df, dma_df, mixed_df], ignore_index=True)

    hist_png = latency_histogram(df_all)
    util_png, overall_util = utilization_timeline(mixed_df)
    sweep_df, sweep_csv, sweep_png = throughput_vs_burst_size()
    stats = summary_stats(df_all)

    error_count = int((df_all["result"] == "ERROR").sum())

    md = []
    md.append("# Simulation Results Summary\n")
    md.append("Auto-generated by `scripts/generate_report.py` from real CSVs in "
               "`results/`, produced by `scripts/run_sweep.sh` running the actual "
               "SystemC TLM-2.0 platform binary. No numbers below are hand-entered.\n")

    md.append("## Per-source latency statistics (CPU vs DMA, all single-config runs combined)\n")
    md.append(stats.to_markdown())
    md.append("")
    md.append(f"- Total transactions analyzed: **{len(df_all)}**")
    md.append(f"- Transactions with PSLVERR (ERROR) response: **{error_count}**")
    md.append(f"- Overall bus utilization (mixed scenario, busy-time / total sim time): "
               f"**{overall_util:.1f}%**\n")

    md.append("## DMA throughput vs burst size\n")
    md.append(sweep_df.to_markdown(index=False))
    md.append("")
    md.append(f"![Throughput vs burst size]({os.path.basename(sweep_png)})\n")

    md.append("## Latency distribution\n")
    md.append(f"![Latency histogram]({os.path.basename(hist_png)})\n")

    md.append("## Bus utilization over time (mixed scenario)\n")
    md.append(f"![Utilization timeline]({os.path.basename(util_png)})\n")

    report_path = os.path.join(RESULTS_DIR, "report.md")
    with open(report_path, "w") as f:
        f.write("\n".join(md))

    print(f"Wrote {report_path}")
    print(f"Wrote {hist_png}")
    print(f"Wrote {util_png}")
    print(f"Wrote {sweep_png}")
    print(f"Wrote {sweep_csv}")


if __name__ == "__main__":
    main()
