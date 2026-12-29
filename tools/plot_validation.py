"""Optional figure for the D5 numerical report. The C++ solver needs no Python."""

import argparse
import csv
from pathlib import Path

import matplotlib as mpl
mpl.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import ScalarFormatter, NullLocator


def plot(source, target):
    with source.open(encoding="utf-8", newline="") as file:
        rows = list(csv.DictReader(file))
    path = [r for r in rows if r["case"] in ("drive", "hold", "release")]
    steps = [int(r["step"]) for r in path]
    if steps != list(range(1, 61)):
        raise ValueError("Expected the complete 60-step trajectory")
    release = next(int(r["step"]) for r in path if r["case"] == "release")

    navy, blue, orange = "#18334A", "#004F7C", "#C15414"
    style = {
        "font.sans-serif": ["Microsoft YaHei", "Noto Sans CJK SC", "PingFang SC", "SimHei"],
        "font.size": 11, "text.color": navy, "axes.labelcolor": navy,
        "axes.spines.top": False, "axes.spines.right": False,
        "axes.edgecolor": "#79909F", "xtick.color": navy, "ytick.color": navy,
        "legend.frameon": False, "lines.linewidth": 2.3,
    }
    with mpl.rc_context(style):
        fig, (left, right) = plt.subplots(1, 2, figsize=(12, 4.45), layout="constrained")
        fig.get_layout_engine().set(w_pad=0.17, h_pad=0.16, wspace=0.06)
        for ax in (left, right):
            ax.set_axisbelow(True)
            ax.grid(axis="y", color="#DAE3E9", linewidth=0.75)
            ax.tick_params(length=3, pad=6)

        left.set_title("A   拉伸、扭转与释放", loc="left", weight="bold", pad=14)
        left.axhline(1, color="#8797A2", linewidth=1)
        left.axvline(release, color="#526A78", linestyle=":", linewidth=1.4)
        left.text(release + 1, 1.16, "松开上夹具", fontsize=10, color="#405361")
        left.plot(steps, [float(r["top_y"]) for r in path], color=blue, label="顶面平均高度比")
        left.plot(steps, [float(r["min_j"]) for r in path], color=orange,
                  linestyle="--", label="最小单元体积比")
        left.set(xlim=(0, 60), ylim=(0.79, 1.19), xticks=range(0, 61, 10),
                 yticks=[0.8, 0.9, 1, 1.1, 1.15], xlabel="物理步号（每步 1/60 秒）",
                 ylabel="相对静止值的比值")
        left.legend(loc="lower left", fontsize=10)

        right.set_title("B   单步迭代误差", loc="left", weight="bold", pad=14)
        for size, label, color, marker, dash in (
            ("4", "384 个单元", blue, "o", "-"), ("8", "3072 个单元", orange, "s", "--")
        ):
            samples = [r for r in rows if r["case"] == "budget" and r["cells_per_axis"] == size]
            counts = [int(r["iterations"]) for r in samples]
            errors = [float(r["free_rms"]) for r in samples]
            if counts != [1, 2, 5, 10, 20] or not all(e > 0 for e in errors):
                raise ValueError("Expected positive RMS values at all five budgets")
            right.plot(counts, errors, marker=marker, markersize=6, linestyle=dash,
                       color=color, label=label)
        right.set(xscale="log", yscale="log", xlabel="局部与全局迭代轮数（对数刻度）",
                  ylabel="自由顶点位置均方根误差（边长为 1）")
        right.set_xticks([1, 2, 5, 10, 20])
        right.xaxis.set_major_formatter(ScalarFormatter())
        right.xaxis.set_minor_locator(NullLocator())
        right.set_yticks([10.0**k for k in range(-12, -1, 2)])
        right.legend(loc="lower left", fontsize=10)
        fig.savefig(target, dpi=150, facecolor="white", metadata={"Source": source.name})
        plt.close(fig)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    plot(args.input, args.output)
