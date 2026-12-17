import re
import sys
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from matplotlib.patches import Rectangle
from matplotlib.ticker import FuncFormatter, LogLocator
from matplotlib.transforms import Bbox

ERROR_TYPES = [
    "BENCH_ERR",
    "FS_ERR",
    "FS_ERR_MOUNT",
    "FS_ERR_HASH",
    "FS_ERR_OPEN",
    "FS_ERR_SEEK",
    "FS_ERR_READ",
    "FS_ERR_WRITE",
    "FS_ERR_CLOSE",
]

OUTCOMES = ["OK"] + ERROR_TYPES

LEGEND_LABELS = {
    "OK": "OK",
    "ANY_FAIL": "Any failure",
    "FS_ERR_HASH": "Hash mismatch",
    "FS_ERR_OPEN": "File lost",
    "FS_ERR_MOUNT": "FS corrupt",
    "FS_ERR_READ": "Read fail",
    "FS_ERR_WRITE": "Write fail",
    "FS_ERR_SEEK": "Seek fail",
    "FS_ERR_CLOSE": "Close fail",
    "FS_ERR": "FS corrupt",
    "BENCH_ERR": "Benchmark error",
}

EVENT_COLORS = {
    "OK": "#009E73",
    "ANY_FAIL": "#000000",
    "BENCH_ERR": "#7F7F7F",
    "FS_ERR": "#CC79A7",
    "FS_ERR_MOUNT": "#CC79A7",
    "FS_ERR_HASH": "#D55E00",
    "FS_ERR_OPEN": "#0072B2",
    "FS_ERR_SEEK": "#56B4E9",
    "FS_ERR_READ": "#009E73",
    "FS_ERR_WRITE": "#F0E442",
    "FS_ERR_CLOSE": "#999999",
}

EVENT_MARKERS = {
    "OK": "d",
    "BENCH_ERR": "s",
    "FS_ERR": "^",
    "FS_ERR_MOUNT": "^",
    "FS_ERR_HASH": "o",
    "FS_ERR_OPEN": "X",
    "FS_ERR_SEEK": "v",
    "FS_ERR_READ": "P",
    "FS_ERR_WRITE": ">",
    "FS_ERR_CLOSE": "<",
}

DEFAULT_DATA_DIR = "sample-data/figure8"
BURST_LENGTHS = (1, 2, 3, 4, 5)
ECC_ORDER = ["none", "meta", "full"]
ECC_LABELS = {
    "none": "No ECC",
    "meta": "Metadata ECC",
    "full": "Full ECC",
}

FILENAME_PATTERN = re.compile(
    r"r2f2(no|meta|full)ecc_(\d+)bu\.txt",
    re.IGNORECASE,
)

SECTION_PATTERN = re.compile(
    r"#\s*\[INFO\]:\s*flip_count\s*=\s*(\d+)\s*"
    r"#\s*\[INFO\]:\s*repeat count\s+(\d+)"
    r"(.*?)(?=#\s*\[INFO\]:\s*flip_count\s*=\s*\d+|\Z)",
    re.DOTALL,
)

ERROR_PATTERN = re.compile(
    rf"#\s*({'|'.join(map(re.escape, ERROR_TYPES))}):"
    rf".*?repeat i\s*=\s*(\d+)",
    re.DOTALL,
)


def parse_filename(filename):
    name = Path(filename).name

    match = FILENAME_PATTERN.fullmatch(name)

    if not match:
        raise ValueError(f"Unexpected filename: {name}")

    ecc_mode = match.group(1).lower()
    if ecc_mode == "no":
        ecc_mode = "none"

    return "R2F2", ecc_mode, int(match.group(2))


def parse_fi_output(filename):
    text = Path(filename).read_text()

    results = []

    for flip_count, repeat_count, section in SECTION_PATTERN.findall(text):
        flip_count = int(flip_count)
        repeat_count = int(repeat_count)

        # Track errors by repeat to avoid counting repeated log entries twice.
        outcomes = {}

        for error, repeat_i in ERROR_PATTERN.findall(section):
            repeat_i = int(repeat_i)

            if repeat_i in outcomes and outcomes[repeat_i] != error:
                raise ValueError(
                    f"Multiple errors for repeat {repeat_i}, "
                    f"flip_count={flip_count}, file={filename}: "
                    f"{outcomes[repeat_i]} and {error}"
                )

            outcomes[repeat_i] = error

        counts = {error: 0 for error in ERROR_TYPES}

        for error in outcomes.values():
            counts[error] += 1

        counts["OK"] = repeat_count - len(outcomes)

        results.append((flip_count, repeat_count, counts))

    if not results:
        raise ValueError(f"No flip_count sections found in {filename}")

    return results



def plot_event(ax, plot_df, event, size):
    mask = plot_df[event] > 0
    return ax.scatter(
        plot_df.loc[mask, "flip_count"],
        plot_df.loc[mask, event],
        marker=EVENT_MARKERS[event],
        s=size,
        color=EVENT_COLORS[event],
        label=LEGEND_LABELS[event],
        zorder=2,
    )


def format_axes(ax):
    ax.set_xscale("log")
    ax.set_yscale("log")

    ax.xaxis.set_major_locator(LogLocator(base=10, subs=(1.0,), numticks=100))
    ax.xaxis.set_major_formatter(
        FuncFormatter(
            lambda x, _: (
                rf"$10^{{{int(np.log10(x))}}}$"
                if np.isclose(np.log10(x) % 2, 0)
                else ""
            )
        )
    )

    ax.set_yticks([0.1, 1, 10, 100])
    ax.yaxis.set_major_formatter(FuncFormatter(lambda y, _: f"{y:g}"))

    ax.xaxis.set_minor_locator(LogLocator(base=10, subs=(2, 5)))
    ax.yaxis.set_minor_locator(LogLocator(base=10, subs=(2, 5)))

    ax.grid(True, which="major", axis="both", linewidth=0.45, alpha=0.35)
    ax.grid(
        True,
        which="minor",
        axis="both",
        linestyle=":",
        linewidth=0.25,
        alpha=0.18,
    )
    ax.set_axisbelow(True)

    ax.tick_params(axis="both", which="major", labelsize=7, length=3, width=0.6)
    ax.tick_params(axis="both", which="minor", length=1.5, width=0.4)


def highlight_full_ecc(fig, axes, ecc_modes, burst_lengths, burst_label_artists):
    # Draw the figure first so the highlight can include the actual label bounds.
    fig.canvas.draw()
    renderer = fig.canvas.get_renderer()

    if "full" not in ecc_modes:
        return

    full_col = ecc_modes.index("full")
    highlight_rows = [
        i for i, flip_len in enumerate(burst_lengths) if flip_len in (1, 2, 3)
    ]

    if not highlight_rows:
        return

    display_bboxes = [
        axes[row_i, full_col].get_window_extent(renderer)
        for row_i in highlight_rows
    ]
    title = axes[highlight_rows[0], full_col].title
    display_bboxes.append(title.get_window_extent(renderer))

    display_bboxes.extend(
        burst_label_artists[burst_lengths[row_i]].get_window_extent(renderer)
        for row_i in highlight_rows
    )

    union_display = Bbox.union(display_bboxes)
    union_fig = union_display.transformed(fig.transFigure.inverted())

    pad_x = 0.008
    pad_y = 0.008
    rect = Rectangle(
        (union_fig.x0 - 1.5 * pad_x, union_fig.y0 - pad_y),
        union_fig.width + 2 * pad_x,
        union_fig.height + 2 * pad_y,
        transform=fig.transFigure,
        fill=False,
        edgecolor="#AA3377",
        linewidth=1.2,
        linestyle=(0, (3, 2)),
        zorder=10,
        clip_on=False,
    )
    fig.add_artist(rect)


def plot_combined_causes_bu(df, burst_lengths=BURST_LENGTHS):
    plot_df_all = df[
        (df["filesystem"] == "R2F2") & (df["flip_len"].isin(burst_lengths))
    ]

    ecc_modes = [
        mode for mode in ECC_ORDER if mode in plot_df_all["ecc_mode"].unique()
    ]

    if not ecc_modes:
        raise ValueError("No R2F2 data found")

    burst_lengths = [
        length for length in burst_lengths if length in plot_df_all["flip_len"].unique()
    ]

    if not burst_lengths:
        raise ValueError("None of the requested burst lengths are present")

    nrows = len(burst_lengths)
    ncols = len(ecc_modes)

    fig, axes = plt.subplots(
        nrows,
        ncols,
        figsize=(3.4, 0.55 * nrows + 0.8),
        sharex=True,
        sharey=True,
        squeeze=False,
    )

    legend_handles = {}
    burst_label_artists = {}

    for row_i, flip_len in enumerate(burst_lengths):
        bu_df = plot_df_all[plot_df_all["flip_len"] == flip_len]

        for col_i, ecc_mode in enumerate(ecc_modes):
            ax = axes[row_i, col_i]
            plot_df = bu_df[bu_df["ecc_mode"] == ecc_mode].sort_values("flip_count")

            if plot_df.empty:
                ax.set_visible(False)
                continue

            if (plot_df["OK"] > 0).any():
                legend_handles["OK"] = plot_event(ax, plot_df, "OK", size=16)

            fail_mask = plot_df["ANY_FAIL"] > 0

            if fail_mask.any():
                fail_line, = ax.plot(
                    plot_df.loc[fail_mask, "flip_count"],
                    plot_df.loc[fail_mask, "ANY_FAIL"],
                    linestyle="--",
                    linewidth=1.2,
                    color=EVENT_COLORS["ANY_FAIL"],
                    label=LEGEND_LABELS["ANY_FAIL"],
                    alpha=0.85,
                    zorder=3,
                )
                legend_handles["ANY_FAIL"] = fail_line

            for error in ERROR_TYPES:
                if (plot_df[error] > 0).any():
                    legend_handles[error] = plot_event(ax, plot_df, error, size=22)

            format_axes(ax)

            if row_i == 0:
                ax.set_title(ECC_LABELS[ecc_mode], fontsize=8)

        burst_label_artists[flip_len] = axes[row_i, -1].text(
            1.06,
            0.5,
            f"{flip_len}-bit",
            transform=axes[row_i, -1].transAxes,
            rotation=90,
            fontsize=8,
            ha="left",
            va="center",
        )

    fig.supylabel("Affected runs [%]", fontsize=8, x=0.02)
    fig.supxlabel("Number of upsets", fontsize=8, y=0.04)

    legend_order = [
        event for event in ["ANY_FAIL", "OK"] + ERROR_TYPES
        if event in legend_handles
    ]

    fig.legend(
        [legend_handles[event] for event in legend_order],
        [LEGEND_LABELS[event] for event in legend_order],
        loc="upper center",
        bbox_to_anchor=(0.5, 1.055),
        ncol=2,
        fontsize=7,
        frameon=False,
    )

    fig.subplots_adjust(
        left=0.14, right=0.90, bottom=0.14, top=0.90, hspace=0.23, wspace=0.15
    )

    highlight_full_ecc(fig, axes, ecc_modes, burst_lengths, burst_label_artists)
    plt.savefig("figure8.pdf", bbox_inches="tight")


data_dir = Path(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_DATA_DIR)
files = [
    data_dir / f"r2f2{ecc}ecc_{flip_len}bu.txt"
    for ecc in ["no", "meta", "full"]
    for flip_len in BURST_LENGTHS
]

rows = []

for filename in files:
    filesystem, ecc_mode, flip_len = parse_filename(filename)

    for flip_count, repeat_count, counts in parse_fi_output(filename):
        print(
            f"\n{filesystem}, ecc={ecc_mode}, "
            f"burst_len={flip_len}, "
            f"flip_count={flip_count} "
            f"({repeat_count} runs)"
        )

        for outcome in OUTCOMES:
            count = counts[outcome]

            if count == 0:
                continue

            percentage = count / repeat_count * 100

            print(f"{outcome:15s} {count:8d}  {percentage:10.6f}%")

        row = {
            "filesystem": filesystem,
            "ecc_mode": ecc_mode,
            "flip_len": flip_len,
            "flip_count": flip_count,
            "repeat_count": repeat_count,
        }

        for outcome in OUTCOMES:
            row[outcome] = counts[outcome] / repeat_count * 100

        rows.append(row)


df = pd.DataFrame(rows)
df = df.sort_values(["filesystem", "flip_len", "flip_count"]).reset_index(drop=True)

df["ANY_FAIL"] = 100 - df["OK"]

present_errors = [error for error in ERROR_TYPES if df[error].gt(0).any()]

for error in present_errors:
    df[f"{error}_OF_FAILURES"] = np.where(
        df["ANY_FAIL"] > 0,
        df[error] / df["ANY_FAIL"] * 100,
        np.nan,
    )


plot_combined_causes_bu(df, burst_lengths=BURST_LENGTHS)
