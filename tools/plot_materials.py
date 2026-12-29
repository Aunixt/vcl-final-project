"""Plot the measured z=0 material layer and the four compression trials."""

import argparse
import csv
from pathlib import Path

import matplotlib as mpl

mpl.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle


INK = "#152E46"
SAMPLES = {
    "base": ("形状恢复", "#174F79", "-", "o"),
    "volume": ("加体积保持", "#BB4812", "--", "s"),
    "strain": ("加应变限制", "#007460", "-.", "^"),
    "combined": ("两项都加", "#793F9A", (0, (2, 1.6)), "D"),
}
STYLE = {
    "font.sans-serif": ["Microsoft YaHei", "Noto Sans CJK SC", "PingFang SC", "SimHei"],
    "font.size": 11, "text.color": INK, "axes.labelcolor": INK,
    "axes.spines.top": False, "axes.spines.right": False,
    "axes.edgecolor": "#79909F", "xtick.color": INK, "ytick.color": INK,
    "legend.frameon": False,
}


def read(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream))


def curves(frames, destination):
    fig, axes = plt.subplots(2, 2, figsize=(12, 7.2), layout="constrained")
    fig.get_layout_engine().set(w_pad=0.17, h_pad=0.15, wspace=0.05, hspace=0.05)
    panels = [
        ("volume_ratio", "A   总体积比", 1, 108),
        ("mid_width", "B   中部宽度比", 1, 108),
        ("top_force", "C   顶面向上的弹性恢复力（模型单位）", 1, 48),
        ("height", "D   释放后的顶面平均高度比", 48, 108),
    ]
    for ax, (key, title, first, last) in zip(axes.flat, panels):
        ax.set_title(title, loc="left", weight="bold", pad=12)
        ax.set_xlim(first, last)
        ax.set_axisbelow(True)
        ax.grid(axis="y", color="#DBE4EA", linewidth=0.8)
        ax.tick_params(length=3, pad=5)
        if first == 1:
            ax.axvspan(24, 48, color="#EAF0F6", zorder=-1)
            ax.set_xticks([1, 12, 24, 36, 48] if last == 48 else [1, 24, 48, 60, 72, 84, 96, 108])
        else:
            ax.set_xticks(range(48, 109, 12))
        if key != "top_force":
            ax.axhline(1, color="#8DA1B2", lw=1)
        if last == 108 and first == 1:
            ax.axvline(49, color="#526A78", linestyle=":", linewidth=1.2)
        if key in ("height", "top_force"):
            ax.set_xlabel("物理步号（每步 1/60 秒）")
        for index, (sample, (label, color, dash, marker)) in enumerate(SAMPLES.items()):
            data = frames[sample][first-1:last]
            ax.plot(range(first, last + 1), [float(r[key]) for r in data], color=color,
                    label=label, linewidth=2.0, linestyle=dash, marker=marker,
                    markevery=(index + 1, 9), markersize=4.1, markeredgewidth=0.7)
    handles, labels = axes[0,0].get_legend_handles_labels()
    fig.legend(handles, labels, loc="outside upper center", ncols=4, handlelength=3.5)
    fig.savefig(destination, dpi=150, facecolor="white", metadata={"Source": "compression.csv"})
    plt.close(fig)


def sections(frames, points, destination):
    fig, axes = plt.subplots(2, 4, figsize=(12, 7))
    fig.subplots_adjust(left=0.096, right=0.99, top=0.91, bottom=0.07, wspace=0.10, hspace=0.27)
    for row, (step, stage) in enumerate(((48, "保持末步"), (60, "松开后"))):
        for col, (sample, (name, color, _, _)) in enumerate(SAMPLES.items()):
            ax = axes[row, col]
            ax.set_aspect("equal")
            ax.set(xlim=(-0.66,0.66), ylim=(-0.08,1.24))
            ax.axis("off")
            if row == 0:
                ax.set_title(name, fontsize=14, color=color, weight="bold", pad=6)
            if col == 0:
                ax.text(-0.04, 0.48, f"{stage}\n第 {step} 步", transform=ax.transAxes,
                        ha="right", va="center", linespacing=1.6, weight="bold")
            grid = {(float(r["rest_x"]), float(r["rest_y"])): (float(r["x"]), float(r["y"]))
                    for r in points if r["sample"] == sample and int(r["step"]) == step}
            if len(grid) != 25:
                raise ValueError("Expected a complete 5 by 5 layer")
            xs = sorted({key[0] for key in grid})
            ys = sorted({key[1] for key in grid})
            # The rest grid's positive diagonal is the one used in TetMesh::box.
            for x0, x1 in zip(xs, xs[1:]):
                for y0, y1 in zip(ys, ys[1:]):
                    a, b, c, d = grid[x0,y0], grid[x1,y0], grid[x1,y1], grid[x0,y1]
                    ax.fill(*zip(a,b,c,d), color=color, alpha=0.105, linewidth=0)
                    ax.plot(*zip(a,c), color=color, lw=0.7, alpha=0.62)
            for x in xs:
                ax.plot(*zip(*(grid[x,y] for y in ys)), color=color, lw=1.6 if abs(x)==0.5 else 1)
            for y in ys:
                ax.plot(*zip(*(grid[x,y] for x in xs)), color=color, lw=1.6 if y in (0,1) else 1)
            ax.add_patch(Rectangle((-0.5,0), 1, 1, fill=False, lw=1.2, ls="--", ec="#657484"))
            ax.scatter(*zip(*grid.values()), color=color, s=8, zorder=4)
            frame = frames[sample][step - 1]
            value = (f"总体积比  {float(frame['volume_ratio']):.3f}" if row == 0
                     else f"平均高度比  {float(frame['height']):.3f}")
            ax.text(0.5, -0.015, value, transform=ax.transAxes, ha="center", va="top")
    fig.savefig(destination, dpi=150, facecolor="white",
                metadata={"Source": "compression.csv, sections.csv"})
    plt.close(fig)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="CSV directory produced by pd_experiments")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    trials = read(args.directory / "compression.csv")
    data = {s: [r for r in trials if r["sample"] == s] for s in SAMPLES}
    for rows in data.values():
        if [int(r["step"]) for r in rows] != list(range(1,109)):
            raise ValueError("Expected steps 1 through 108 in each trial")
    args.output.mkdir(parents=True, exist_ok=True)
    with mpl.rc_context(STYLE):
        sections(data, read(args.directory / "sections.csv"), args.output / "sections.png")
        curves(data, args.output / "compression.png")
