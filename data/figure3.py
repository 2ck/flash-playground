import sys

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from matplotlib.patches import Patch
from matplotlib.ticker import FixedLocator, MaxNLocator

READ_SIZE = 256
WRITE_SIZE = 256
ERASE_SIZE = 4096

READ_TIME = 0.040
WRITE_TIME = 0.300
ERASE_TIME = 100

DEFAULT_CSV = "sample-data/figure3.csv"
SIZES_SELECTION_MIB = [1, 4, 16, 32]
WRITE_AGED_BREAK_LOW = 2
WRITE_AGED_BREAK_HIGH = 10

FILESYSTEMS = ["LFS", "YAFFS", "R2F2noECC"]
FILESYSTEM_LABELS = {
    "LFS": "LFS",
    "YAFFS": "YAFFS",
    "R2F2noECC": "R2F2 (no ECC)",
}

COMPONENTS = ["Write", "Read", "Erase"]
LEGEND_COMPONENTS = ["Read", "Write", "Erase"]

COLORS = {
    "Read": "#0072B2",
    "Write": "#E69F00",
    "Erase": "#CC79A7",
}
HATCHES = {
    "LFS": "////",
    "YAFFS": "",
    "R2F2noECC": "\\\\\\\\",
}

csv_filename = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_CSV
df = pd.read_csv(csv_filename, comment="#", skipinitialspace=True)

df["Read"] = df["B_r"] / READ_SIZE * READ_TIME
df["Write"] = df["B_w"] / WRITE_SIZE * WRITE_TIME
df["Erase"] = df["B_e"] / ERASE_SIZE * ERASE_TIME

plt.rcParams.update({
    "font.size": 8,
    "axes.labelsize": 8,
    "axes.titlesize": 8,
    "xtick.labelsize": 8,
    "ytick.labelsize": 8,
    "legend.fontsize": 8,
    "hatch.linewidth": 0.8,
})

sizes = [
    size for size in sorted(df["size"].unique())
    if size / 1024**2 in SIZES_SELECTION_MIB
]
x = np.arange(len(sizes))
width = 0.23

fig = plt.figure(figsize=(3.4, 1.8))
gs = fig.add_gridspec(2, 2, hspace=0.19, wspace=0.22)

ax_read_fresh = fig.add_subplot(gs[0, 0])
ax_read_aged = fig.add_subplot(gs[0, 1])
ax_write_fresh = fig.add_subplot(gs[1, 0])

write_aged_gs = gs[1, 1].subgridspec(
    2, 1, height_ratios=[1, 1.5], hspace=0.2
)
ax_write_aged_top = fig.add_subplot(write_aged_gs[0])
ax_write_aged_bottom = fig.add_subplot(
    write_aged_gs[1], sharex=ax_write_aged_top
)

normal_axes = {
    ("read", "fresh"): ax_read_fresh,
    ("read", "aged"): ax_read_aged,
    ("write", "fresh"): ax_write_fresh,
}
regular_axes = [
    ax_read_fresh,
    ax_read_aged,
    ax_write_fresh,
    ax_write_aged_bottom,
]

read_maxima = []
write_fresh_max = 1.0
write_aged_max = 1.0

for op in ["read", "write"]:
    if op == "read":
        theoretical_min = np.array(sizes) / READ_SIZE * READ_TIME
    else:
        theoretical_min = np.array(sizes) / WRITE_SIZE * WRITE_TIME

    for run in ["fresh", "aged"]:
        is_broken = op == "write" and run == "aged"

        if is_broken:
            plot_axes = [ax_write_aged_top, ax_write_aged_bottom]
        else:
            plot_axes = [normal_axes[(op, run)]]

        run_data = df[
            (df["op"] == op)
            & (df["run"] == run)
            & (df["fs"].isin(FILESYSTEMS))
        ]
        local_max = 1.0

        for i, fs in enumerate(FILESYSTEMS):
            fs_data = (
                run_data[run_data["fs"] == fs]
                .set_index("size")
                .reindex(sizes)
                .fillna(0)
            )
            xpos = x + (i - (len(FILESYSTEMS) - 1) / 2) * width

            normalized = {
                component: fs_data[component].values / theoretical_min
                for component in COMPONENTS
            }
            total = sum(normalized.values())
            local_max = max(local_max, total.max())

            # Draw identical bars on both sections of the broken axis so
            # that the respective y-axis limits clip them appropriately.
            for target_ax in plot_axes:
                bottom = np.zeros(len(sizes))

                for component in COMPONENTS:
                    values = normalized[component]
                    target_ax.bar(
                        xpos,
                        values,
                        width,
                        bottom=bottom,
                        color=COLORS[component],
                        hatch=HATCHES[fs],
                        edgecolor="black",
                        linewidth=0.35,
                    )
                    bottom += values

        if op == "read":
            read_maxima.append(local_max)
        elif run == "fresh":
            write_fresh_max = local_max
        else:
            write_aged_max = local_max

        reference_ax = ax_write_aged_bottom if is_broken else plot_axes[0]
        reference_ax.axhline(1, color="black", linestyle="--", linewidth=0.8)

read_max = max(read_maxima)
for ax in [ax_read_fresh, ax_read_aged]:
    ax.set_ylim(0, read_max * 1.15)

ax_write_fresh.set_ylim(0, write_fresh_max * 1.15)
ax_write_aged_bottom.set_ylim(0, WRITE_AGED_BREAK_LOW)
ax_write_aged_top.set_ylim(WRITE_AGED_BREAK_HIGH, write_aged_max * 1.15)

ax_write_aged_top.spines["bottom"].set_visible(False)
ax_write_aged_bottom.spines["top"].set_visible(False)
ax_write_aged_top.tick_params(
    axis="x", which="both", bottom=False, labelbottom=False
)

break_size = 0.025
break_kwargs = dict(color="black", clip_on=False, linewidth=0.8)

ax_write_aged_top.plot(
    (-break_size, +break_size),
    (-break_size, +break_size),
    transform=ax_write_aged_top.transAxes,
    **break_kwargs,
)
ax_write_aged_bottom.plot(
    (-break_size, +break_size),
    (1 - break_size, 1 + break_size),
    transform=ax_write_aged_bottom.transAxes,
    **break_kwargs,
)

for ax in regular_axes:
    ax.set_xticks(x)
    ax.set_xticklabels(
        [f"{size / 1024**2:g}" for size in sizes],
        rotation=45,
        ha="right",
    )
    ax.tick_params(axis="both", pad=1, length=2)
    ax.tick_params(axis="x", labelbottom=True)
    ax.grid(axis="y", alpha=0.25, linewidth=0.4)
    ax.yaxis.set_major_locator(MaxNLocator(nbins=5))

ax_write_aged_bottom.yaxis.set_major_locator(MaxNLocator(nbins=3))

ax_write_aged_top.tick_params(axis="y", pad=1, length=2)
ax_write_aged_top.grid(axis="y", alpha=0.25, linewidth=0.4)
ax_write_aged_top.yaxis.set_major_locator(FixedLocator([20, 60]))
ax_write_aged_top.yaxis.set_minor_locator(FixedLocator([40]))
ax_write_aged_top.grid(axis="y", alpha=0.25, linewidth=0.4, which="minor")

# Both read plots share a scale, so the right-hand labels are redundant.
ax_read_aged.tick_params(labelleft=False)
ax_read_fresh.tick_params(labelbottom=False)
ax_read_aged.tick_params(labelbottom=False)

for ax in regular_axes:
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)

ax_write_aged_top.spines["top"].set_visible(False)
ax_write_aged_top.spines["right"].set_visible(False)

ax_read_fresh.set_title("Fresh", pad=2)
ax_read_aged.set_title("Aged", pad=2)

fig.supylabel("Latency [× minimum]", fontsize=8)
fig.supxlabel("Operation size [MiB]", fontsize=8)
fig.text(
    0.995, 0.68, "Seq. read", rotation=90, va="center", ha="right", fontsize=8
)
fig.text(
    0.995, 0.31, "Seq. write", rotation=90, va="center", ha="right", fontsize=8
)

component_legend = [
    Patch(facecolor=COLORS[c], edgecolor="none", linewidth=0, label=c)
    for c in LEGEND_COMPONENTS
]
filesystem_legend = [
    Patch(
        facecolor="white",
        edgecolor="black",
        linewidth=0.8,
        hatch=HATCHES[fs] + HATCHES[fs][:2],
        label=FILESYSTEM_LABELS[fs],
    )
    for fs in FILESYSTEMS
]

leg1 = fig.legend(
    handles=component_legend,
    loc="upper center",
    bbox_to_anchor=(0.5, 1.06),
    ncol=3,
    handleheight=1.0,
    handlelength=1.0,
    frameon=False,
)
fig.add_artist(leg1)

fig.legend(
    handles=filesystem_legend,
    loc="upper center",
    bbox_to_anchor=(0.5, 0.99),
    ncol=3,
    handleheight=1.0,
    handlelength=1.0,
    frameon=False,
)

fig.subplots_adjust(left=0.16, right=0.94, bottom=0.19, top=0.80)
fig.savefig("figure3.pdf", bbox_inches="tight", pad_inches=0.01)
plt.close(fig)
