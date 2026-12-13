import csv
import matplotlib.pyplot as plt
import numpy as np

metrics, heap_vals, v1_vals, v2_vals = [], [], [], []

with open("data/latency_v2_final.csv", "r") as f:
    reader = csv.DictReader(f)
    for row in reader:
        metrics.append(row["metric"])
        heap_vals.append(int(row["heap_ns"]))
        v1_vals.append(int(row["v1_arena_ns"]))
        v2_vals.append(int(row["v2_spsc_ns"]))

x = np.arange(len(metrics))
width = 0.26

fig, ax = plt.subplots(figsize=(10, 5.5), dpi=150)
r1 = ax.bar(x - width, heap_vals, width, label="1. Standard Heap (new/delete)", color="#d9534f")
r2 = ax.bar(x,         v1_vals,   width, label="2. ChronoTrade v1 (Single-Core Arena)", color="#5bc0de")
r3 = ax.bar(x + width, v2_vals,   width, label="3. ChronoTrade v2 (2-Core SPSC + 64KB Stream)", color="#1f618d")

ax.set_yscale("log")
ax.set_ylabel("Per-Tick Latency in Nanoseconds (Log Scale)", fontsize=11, fontweight="bold")
ax.set_title("ChronoTrade Tail-Latency Progression (1,000,000 Ticks, -O3 -march=native)", fontsize=12.5, fontweight="bold")
ax.set_xticks(x)
ax.set_xticklabels(["P50 (Median)", "P99 (Tail)", "P99.9 (Extreme Tail)"], fontsize=11)
ax.set_ylim(10, max(heap_vals) * 3.5)
ax.grid(axis="y", linestyle="--", alpha=0.4)
ax.legend(fontsize=9.5)

for rects in (r1, r2, r3):
    for rect in rects:
        h = rect.get_height()
        ax.annotate(f"{h:,} ns", xy=(rect.get_x() + rect.get_width()/2, h),
                    xytext=(0, 4), textcoords="offset points", ha="center", va="bottom", fontsize=8.5, fontweight="bold")

plt.tight_layout()
plt.savefig("docs/latency_benchmark.png")
print("Saved 3-way benchmark chart to docs/latency_benchmark.png")
