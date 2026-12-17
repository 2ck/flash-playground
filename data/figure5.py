import csv
import re
import sys

import matplotlib.pyplot as plt
import pandas as pd
from matplotlib import transforms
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
READ_TIME = 0.040

DEFAULT_CSV = "sample-data/figure5.csv"
BREAK_START = 250
BREAK_END = 10000

RS_FILESYSTEMS = ["LFS_RS", "YAFFS_RS"]
BCH_FILESYSTEMS = ["R2F2metaECC", "R2F2fullECC"]
FAMILY_GROUPS = [
    ("LFS", ["LFS", "LFS_RS"]),
    ("YAFFS", ["YAFFS", "YAFFS_RS"]),
    ("R2F2", ["R2F2noECC", "R2F2metaECC", "R2F2fullECC"]),
]
FILESYSTEMS = [fs for _, members in FAMILY_GROUPS for fs in members]

COMPONENTS = ["Read", "ECC"]
COLORS = {
    "Read": "#0072B2",
    "ECC": "#009E73",
}
HATCHES = {
    "LFS": "",
    "LFS_RS": "//",
    "YAFFS": "",
    "YAFFS_RS": "//",
    "R2F2noECC": "",
    "R2F2metaECC": "\\\\",
    "R2F2fullECC": "xx",
}

BAR_LABELS = {
    "LFS": "base",
    "LFS_RS": "RS",
    "YAFFS": "base",
    "YAFFS_RS": "RS",
    "R2F2noECC": "no ECC",
    "R2F2metaECC": "meta ECC",
    "R2F2fullECC": "full ECC",
}

GAP_LABEL_POSITIONS = {
    ("fresh", "LFS"): 1,
    ("fresh", "LFS_RS"): 8,
    ("aged", "LFS"): 1,
    ("aged", "LFS_RS"): 1,
    ("fresh", "YAFFS"): 1,
    ("fresh", "YAFFS_RS"): -2,
    ("fresh", "R2F2noECC"): 1,
    ("fresh", "R2F2metaECC"): 0,
    ("fresh", "R2F2fullECC"): 7,
    ("aged", "R2F2noECC"): 1,
    ("aged", "R2F2metaECC"): 0,
    ("aged", "R2F2fullECC"): 7,
    ("aged", "YAFFS"): -2,
    ("aged", "YAFFS_RS"): -8,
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


def parse_mount_csv(filename):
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
                    raise ValueError(f"RS comment without preceding row: {line}")

                match = RS_PATTERN.fullmatch(line)
                if not match:
                    raise ValueError(f"Could not parse RS line: {line}")

                last_row["RS_en"] = int(match.group(1))
                last_row["RS_de"] = int(match.group(2))
                continue

            if line.startswith("# BCH:"):
                if last_row is None:
                    raise ValueError(f"BCH comment without preceding row: {line}")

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
    return df[(df["op"] == "mount") & (df["fs"].isin(FILESYSTEMS))].copy()


def add_broken_subplot(
    fig, gs_cell, break_low, break_high, ymax, ratio=0.65, gap=0.05
):
    bbox = gs_cell.get_position(fig)
    height = bbox.height - gap

    bottom = fig.add_axes([
        bbox.x0,
        bbox.y0,
        bbox.width,
        height * ratio,
    ])
    top = fig.add_axes(
        [
            bbox.x0,
            bbox.y0 + height * ratio + gap,
            bbox.width,
            height * (1 - ratio),
        ],
        sharex=bottom,
    )

    bottom.set_ylim(0, break_low)
    top.set_ylim(break_high, ymax)

    bottom.spines["top"].set_visible(False)
    top.spines["bottom"].set_visible(False)
    top.tick_params(labelbottom=False, bottom=False)

    return bottom, top


def add_break_marks(ax_bottom, ax_top):
    break_size = 0.025
    break_kwargs = dict(color="black", clip_on=False, linewidth=0.8)

    ax_bottom.plot(
        (-break_size, +break_size),
        (1 - break_size, 1 + break_size),
        transform=ax_bottom.transAxes,
        **break_kwargs,
    )
    ax_top.plot(
        (-break_size, +break_size),
        (-break_size, +break_size),
        transform=ax_top.transAxes,
        **break_kwargs,
    )


csv_filename = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_CSV
df = parse_mount_csv(csv_filename)

df["Read"] = df["B_r"] / READ_SIZE * READ_TIME
df["ECC"] = 0.0

rs_mask = df["fs"].isin(RS_FILESYSTEMS)
df.loc[rs_mask, "ECC"] = (
    df.loc[rs_mask, "RS_en"] * RS_ENCODE_LATENCY_US
    + df.loc[rs_mask, "RS_de"] * RS_DECODE_LATENCY_US
) / 1000.0

bch_mask = df["fs"].isin(BCH_FILESYSTEMS)
df.loc[bch_mask, "ECC"] = (
    df.loc[bch_mask, "BCH_u32_en"] * BCH_U32_ENCODE_LATENCY_US
    + df.loc[bch_mask, "BCH_u32_de"] * BCH_U32_DECODE_LATENCY_US
    + df.loc[bch_mask, "BCH_path_en"] * BCH_PATH_ENCODE_LATENCY_US
    + df.loc[bch_mask, "BCH_path_de"] * BCH_PATH_DECODE_LATENCY_US
    + df.loc[bch_mask, "BCH_data_page_en"] * BCH_DATA_PAGE_ENCODE_LATENCY_US
    + df.loc[bch_mask, "BCH_data_page_de"] * BCH_DATA_PAGE_DECODE_LATENCY_US
) / 1000.0

plt.rcParams.update({
    "font.size": 8,
    "axes.labelsize": 8,
    "axes.titlesize": 8,
    "xtick.labelsize": 7,
    "ytick.labelsize": 8,
    "legend.fontsize": 7,
    "hatch.linewidth": 0.8,
})

xpos = {}
group_centers = {}

x = 0.0
bar_step = 0.9
group_gap = 0.8

for group_name, members in FAMILY_GROUPS:
    start_x = x

    for fs in members:
        xpos[fs] = x
        x += bar_step

    end_x = x - bar_step
    group_centers[group_name] = (start_x + end_x) / 2.0
    x += group_gap

xticks = [xpos[fs] for fs in FILESYSTEMS]
xticklabels = [BAR_LABELS[fs] for fs in FILESYSTEMS]

fig = plt.figure(figsize=(3.4, 0.8))
gs = GridSpec(1, 2, figure=fig)

ymax = df[["Read", "ECC"]].sum(axis=1).max()
ymax *= 1.05

fresh_bottom, fresh_top = add_broken_subplot(
    fig, gs[0, 0], break_low=BREAK_START, break_high=BREAK_END, ymax=ymax
)
aged_bottom, aged_top = add_broken_subplot(
    fig, gs[0, 1], break_low=BREAK_START, break_high=BREAK_END, ymax=ymax
)

axes = [(fresh_bottom, fresh_top), (aged_bottom, aged_top)]

for ax_bottom, ax_top in axes:
    add_break_marks(ax_bottom, ax_top)

for (ax_bottom, ax_top), run in zip(axes, ["fresh", "aged"]):
    run_data = df[df["run"] == run]

    for fs in FILESYSTEMS:
        row = run_data[run_data["fs"] == fs].iloc[0]
        bottom = 0

        for component in COMPONENTS:
            value = row[component]

            # Both sections of the broken axis must contain identical bars.
            for ax in (ax_bottom, ax_top):
                ax.bar(
                    xpos[fs],
                    value,
                    width=0.62,
                    bottom=bottom,
                    color=COLORS[component],
                    hatch=HATCHES[fs],
                    edgecolor="black",
                    linewidth=0.35,
                )

            bottom += value

        offset = GAP_LABEL_POSITIONS.get((run, fs), 8)
        annotation_kwargs = dict(
            textcoords="offset points",
            ha="center",
            va="bottom",
            fontsize=7,
            clip_on=False,
            zorder=100,
        )

        # Place labels for bars ending inside the omitted range at its edge.
        if BREAK_START < bottom < BREAK_END:
            ax_top.annotate(
                f"{bottom:.0f}",
                xy=(xpos[fs], BREAK_END),
                xytext=(0, offset),
                **annotation_kwargs,
            )
        elif bottom <= BREAK_START:
            ax_bottom.annotate(
                f"{bottom:.1f}" if bottom < 3 else f"{bottom:.0f}",
                xy=(xpos[fs], bottom),
                xytext=(0, offset),
                **annotation_kwargs,
            )
        else:
            ax_top.annotate(
                f"{bottom:.0f}",
                xy=(xpos[fs], bottom),
                xytext=(15, offset),
                **annotation_kwargs,
            )

for ax in [fresh_bottom, aged_bottom]:
    ax.set_xticks(xticks)
    ax.set_xticklabels(xticklabels, rotation=45, ha="right")
    ax.tick_params(axis="x", pad=0)

    trans = transforms.blended_transform_factory(ax.transData, ax.transAxes)
    for group_name, center in group_centers.items():
        ax.text(
            center,
            -1.09,
            group_name,
            transform=trans,
            ha="center",
            va="top",
            fontsize=8,
        )

for ax in [fresh_bottom, fresh_top, aged_bottom, aged_top]:
    ax.grid(axis="y", alpha=0.25, linewidth=0.4)
    ax.spines["right"].set_visible(False)
    ax.spines["top"].set_visible(False)
    ax.yaxis.set_major_locator(MaxNLocator(nbins=3))

fresh_top.yaxis.set_major_locator(FixedLocator([12000, 16000]))
aged_top.yaxis.set_major_locator(FixedLocator([12000, 16000]))

for ax in [aged_bottom, aged_top]:
    ax.tick_params(labelleft=False)

ymax = max(
    sum(df[(df["run"] == run) & (df["fs"] == fs)][["Read", "ECC"]].iloc[0])
    for run in ["fresh", "aged"]
    for fs in FILESYSTEMS
)
for ax_bottom, ax_top in axes:
    ax_bottom.set_ylim(0, BREAK_START)
    ax_top.set_ylim(BREAK_END, ymax * 1.15)

fig.supylabel("Latency [ms]", x=-0.09, fontsize=8)

component_legend = [
    Patch(facecolor=COLORS[c], edgecolor="none", linewidth=0, label=c)
    for c in COMPONENTS
]

leg1 = fig.legend(
    handles=component_legend,
    loc="upper center",
    bbox_to_anchor=(0.5, 1.25),
    ncol=2,
    frameon=False,
    handlelength=1.0,
    handleheight=1.0,
)
fig.add_artist(leg1)

fresh_top.set_title("Fresh", pad=2)
aged_top.set_title("Aged", pad=2)

fig.canvas.draw()

shift = transforms.ScaledTranslation(8 / 72, 0, fig.dpi_scale_trans)
for ax in [fresh_bottom, aged_bottom]:
    for label in ax.get_xticklabels():
        label.set_transform(label.get_transform() + shift)

fig.savefig("figure5.pdf", bbox_inches="tight", pad_inches=0.01)
plt.close(fig)
