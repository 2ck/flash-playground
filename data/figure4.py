import csv
import re
import sys

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from matplotlib.gridspec import GridSpec
from matplotlib.patches import Patch
from matplotlib.ticker import FixedLocator, MaxNLocator

RS_ENCODE_LATENCY_US = 1532
RS_DECODE_LATENCY_US = 379

BCH_U32_ENCODE_LATENCY_US = 2.6
BCH_U32_DECODE_LATENCY_US = 3.1

BCH_PATH_ENCODE_LATENCY_US = 31.4
BCH_PATH_DECODE_LATENCY_US = 31.6

BCH_DATA_PAGE_ENCODE_LATENCY_US = 92.3
BCH_DATA_PAGE_DECODE_LATENCY_US = 94.1

READ_SIZE = 256
WRITE_SIZE = 256
ERASE_SIZE = 4096

READ_TIME = 0.040
WRITE_TIME = 0.300
ERASE_TIME = 100

DEFAULT_CSV = "sample-data/figure4.csv"
SIZES_SELECTION_MIB = [1, 4, 16, 32]

RS_FILESYSTEMS = ["LFS_RS", "YAFFS_RS"]
BCH_FILESYSTEMS = ["R2F2metaECC", "R2F2fullECC"]
FILESYSTEMS = RS_FILESYSTEMS + BCH_FILESYSTEMS
FILESYSTEM_LABELS = {
    "LFS_RS": "LFS + RS",
    "YAFFS_RS": "YAFFS + RS",
    "R2F2metaECC": "R2F2 (metadata ECC)",
    "R2F2fullECC": "R2F2 (full ECC)",
}

COMPONENTS = ["Write", "Read", "Erase", "ECC"]
LEGEND_COMPONENTS = ["Read", "Write", "Erase", "ECC"]

COLORS = {
    "Read": "#0072B2",
    "Write": "#E69F00",
    "Erase": "#CC79A7",
    "ECC": "#009E73",
}
HATCHES = {
    "LFS_RS": "////",
    "YAFFS_RS": "",
    "R2F2metaECC": "\\\\\\\\",
    "R2F2fullECC": "xxxx",
}

BREAKS = {
    ("read", "fresh"): (5, 10),
    ("read", "aged"): (5, 10),
    ("write", "fresh"): (2.5, 8),
}

RS_PATTERN = re.compile(r"#\s*RS:\s*data_page\s+en=(\d+)\s+de=(\d+)")
BCH_PATTERN = re.compile(
    r"#\s*BCH:\s*"
    r"u32\s+en=(\d+)\s+de=(\d+)"
    r"\s*\|\s*"
    r"path\s+en=(\d+)\s+de=(\d+)"
    r"(?:"
    r"\s*\|\s*"
    r"data_page\s+en=(\d+)\s+de=(\d+)"
    r")?"
)


def parse_ecc_csv(filename):
    rows = []
    last_row = None

    with open(filename, "r", newline="") as file:
        for raw_line in file:
            line = raw_line.strip()

            if not line:
                continue

            # ECC comments contain counts for the preceding data row.
            if line.startswith("# RS:"):
                if last_row is None:
                    raise ValueError(f"RS comment without preceding data row: {line}")

                match = RS_PATTERN.fullmatch(line)
                if not match:
                    raise ValueError(f"Could not parse RS line: {line}")

                last_row["RS_en"] = int(match.group(1))
                last_row["RS_de"] = int(match.group(2))
                continue

            if line.startswith("# BCH:"):
                if last_row is None:
                    raise ValueError(f"BCH comment without preceding data row: {line}")

                match = BCH_PATTERN.fullmatch(line)
                if not match:
                    raise ValueError(f"Could not parse BCH line: {line}")

                last_row["BCH_u32_en"] = int(match.group(1))
                last_row["BCH_u32_de"] = int(match.group(2))
                last_row["BCH_path_en"] = int(match.group(3))
                last_row["BCH_path_de"] = int(match.group(4))
                last_row["BCH_data_page_en"] = (
                    int(match.group(5)) if match.group(5) is not None else 0
                )
                last_row["BCH_data_page_de"] = (
                    int(match.group(6)) if match.group(6) is not None else 0
                )
                continue

            if line.startswith("#"):
                continue

            fields = next(csv.reader([line], skipinitialspace=True))

            if fields[0] == "fs":
                continue

            if len(fields) != 8:
                raise ValueError(f"Unexpected CSV row: {line}")

            row = {
                "fs": fields[0].strip(),
                "run": fields[1].strip(),
                "op": fields[2].strip(),
                "size": int(fields[3]),
                "B_r": int(fields[4]),
                "B_w": int(fields[5]),
                "B_e": int(fields[6]),
                "B_free": int(fields[7]),
                "RS_en": 0,
                "RS_de": 0,
                "BCH_u32_en": 0,
                "BCH_u32_de": 0,
                "BCH_path_en": 0,
                "BCH_path_de": 0,
                "BCH_data_page_en": 0,
                "BCH_data_page_de": 0,
            }
            rows.append(row)
            last_row = row

    df = pd.DataFrame(rows)
    return df[df["fs"].isin(FILESYSTEMS)].copy()


def plot_stacked_bars(axes, run_data, theoretical_min, sizes, x, width):
    local_max = 1.0

    for i, fs in enumerate(FILESYSTEMS):
        fs_data = (
            run_data[run_data["fs"] == fs]
            .set_index("size")
            .reindex(sizes)
            .fillna(0)
        )
        xpos = x + (i - (len(FILESYSTEMS) - 1) / 2) * width
        bottom = np.zeros(len(sizes))

        for component in COMPONENTS:
            values = fs_data[component].values / theoretical_min

            # Both sections of a broken axis must contain identical bars.
            for ax in axes:
                ax.bar(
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

        local_max = max(local_max, bottom.max())

    return local_max


def format_broken_axis(ax_bottom, ax_top, ybreak, local_max):
    low, high = ybreak
    ax_bottom.set_ylim(0, low)
    ax_top.set_ylim(high, local_max * 1.15)

    ax_top.spines["bottom"].set_visible(False)
    ax_bottom.spines["top"].set_visible(False)
    ax_top.tick_params(labelbottom=False, bottom=False)
    ax_bottom.xaxis.tick_bottom()

    break_size = 0.025
    break_kwargs = dict(color="black", clip_on=False, linewidth=0.8)

    ax_top.plot(
        (-break_size, +break_size),
        (-break_size, +break_size),
        transform=ax_top.transAxes,
        **break_kwargs,
    )
    ax_bottom.plot(
        (-break_size, +break_size),
        (1 - break_size, 1 + break_size),
        transform=ax_bottom.transAxes,
        **break_kwargs,
    )


csv_filename = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_CSV
df = parse_ecc_csv(csv_filename)

df["ECC"] = 0.0

rs_mask = df["fs"].isin(RS_FILESYSTEMS)
df.loc[rs_mask, "ECC"] = (
    df.loc[rs_mask, "RS_en"] * RS_ENCODE_LATENCY_US
    + df.loc[rs_mask, "RS_de"] * RS_DECODE_LATENCY_US
) / 1000

bch_mask = df["fs"].isin(BCH_FILESYSTEMS)
df.loc[bch_mask, "ECC"] = (
    df.loc[bch_mask, "BCH_u32_en"] * BCH_U32_ENCODE_LATENCY_US
    + df.loc[bch_mask, "BCH_u32_de"] * BCH_U32_DECODE_LATENCY_US
    + df.loc[bch_mask, "BCH_path_en"] * BCH_PATH_ENCODE_LATENCY_US
    + df.loc[bch_mask, "BCH_path_de"] * BCH_PATH_DECODE_LATENCY_US
    + df.loc[bch_mask, "BCH_data_page_en"] * BCH_DATA_PAGE_ENCODE_LATENCY_US
    + df.loc[bch_mask, "BCH_data_page_de"] * BCH_DATA_PAGE_DECODE_LATENCY_US
) / 1000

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
x = np.arange(len(sizes)) * 1.1
width = 0.23

fig = plt.figure(figsize=(3.4, 2.0))
gs = GridSpec(
    5,
    2,
    figure=fig,
    height_ratios=[0.55, 0.8, 0.05, 0.55, 0.8],
    hspace=0.20,
    wspace=0.22,
)

read_fresh_top = fig.add_subplot(gs[0, 0])
read_aged_top = fig.add_subplot(gs[0, 1])
read_fresh_bottom = fig.add_subplot(gs[1, 0], sharex=read_fresh_top)
read_aged_bottom = fig.add_subplot(gs[1, 1], sharex=read_aged_top)
write_fresh_top = fig.add_subplot(gs[3, 0])
write_aged = fig.add_subplot(gs[3:5, 1])
write_fresh_bottom = fig.add_subplot(gs[4, 0], sharex=write_fresh_top)

broken_top = {
    ("read", "fresh"): read_fresh_top,
    ("read", "aged"): read_aged_top,
    ("write", "fresh"): write_fresh_top,
}
broken_bottom = {
    ("read", "fresh"): read_fresh_bottom,
    ("read", "aged"): read_aged_bottom,
    ("write", "fresh"): write_fresh_bottom,
}
normal_axes = {
    ("write", "aged"): write_aged,
}

for op in ["read", "write"]:
    if op == "read":
        theoretical_min = np.array(sizes) / READ_SIZE * READ_TIME
    else:
        theoretical_min = np.array(sizes) / WRITE_SIZE * WRITE_TIME

    for run in ["fresh", "aged"]:
        run_data = df[
            (df["op"] == op)
            & (df["run"] == run)
            & (df["fs"].isin(FILESYSTEMS))
        ]
        key = (op, run)

        if key in broken_top:
            ax_bottom = broken_bottom[key]
            ax_top = broken_top[key]
            local_max = plot_stacked_bars(
                [ax_bottom, ax_top], run_data, theoretical_min, sizes, x, width
            )
            format_broken_axis(ax_bottom, ax_top, BREAKS[key], local_max)
        else:
            plot_stacked_bars(
                [normal_axes[key]], run_data, theoretical_min, sizes, x, width
            )

for ax in [
    read_fresh_top,
    read_fresh_bottom,
    read_aged_top,
    read_aged_bottom,
    write_fresh_top,
    write_fresh_bottom,
    write_aged,
]:
    ax.set_xticks(x)
    ax.set_xticklabels(
        [f"{size / 1024**2:g}" for size in sizes],
        rotation=45,
        ha="right",
    )
    ax.tick_params(axis="both", pad=1, length=2)
    ax.tick_params(axis="x", labelbottom=True, pad=1)
    ax.grid(axis="y", alpha=0.25, linewidth=0.4)
    ax.yaxis.set_major_locator(MaxNLocator(nbins=3))
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)

for ax in broken_top.values():
    ax.grid(axis="y", alpha=0.25, linewidth=0.4, which="minor")
    ax.yaxis.set_minor_locator(MaxNLocator(nbins=3))

read_fresh_top.yaxis.set_major_locator(FixedLocator([12, 24]))
read_aged_top.yaxis.set_major_locator(FixedLocator([12, 24]))
write_fresh_top.yaxis.set_major_locator(FixedLocator([9, 15]))
write_aged.yaxis.set_major_locator(MaxNLocator(nbins=5))

for ax in [*broken_top.values(), read_fresh_bottom, read_aged_bottom]:
    ax.tick_params(labelbottom=False)

read_fresh_top.set_title("Fresh", pad=2)
read_aged_top.set_title("Aged", pad=2)
read_aged_top.tick_params(labelleft=False)
read_aged_bottom.tick_params(labelleft=False)

fig.supylabel("Latency [× minimum]", fontsize=8)
fig.supxlabel("Operation size [MiB]", fontsize=8)
fig.text(
    0.995, 0.64, "Seq. read", rotation=90, va="center", ha="right", fontsize=8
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
    bbox_to_anchor=(0.5, 1.08),
    ncol=4,
    handleheight=1.0,
    handlelength=1.0,
    frameon=False,
)
fig.add_artist(leg1)

fig.legend(
    handles=filesystem_legend,
    loc="upper center",
    bbox_to_anchor=(0.5, 1.01),
    ncol=2,
    handleheight=1.0,
    handlelength=1.0,
    frameon=False,
)

fig.subplots_adjust(
    left=0.16, right=0.94, bottom=0.16, top=0.76, hspace=0.22, wspace=0.22
)
fig.savefig("figure4.pdf", bbox_inches="tight", pad_inches=0.01)
plt.close(fig)
