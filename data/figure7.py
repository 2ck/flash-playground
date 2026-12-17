import re
import sys
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from matplotlib.ticker import FuncFormatter, LogLocator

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
    "FS_ERR_MOUNT": "FS unmountable",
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

DEFAULT_DATA_DIR = "sample-data/figure7"

FILE_METADATA = {
    "lfs.txt": ("LFS", 1),
    "yaffs.txt": ("YAFFS", 1),
    "r2f2noecc.txt": ("R2F2 (no ECC)", 1),
}

FILESYSTEMS = [filesystem for filesystem, _ in FILE_METADATA.values()]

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

    if name not in FILE_METADATA:
        raise ValueError(f"Unexpected filename: {filename}")

    return FILE_METADATA[name]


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


def plot_event(ax, plot_df, event):
    mask = plot_df[event] > 0
    return ax.scatter(
        plot_df.loc[mask, "flip_count"],
        plot_df.loc[mask, event],
        marker=EVENT_MARKERS[event],
        s=16,
        color=EVENT_COLORS[event],
        label=LEGEND_LABELS[event],
        zorder=2,
    )


def plot_combined_causes_sbu(df):
    sbu_df = df[df["flip_len"] == 1]

    filesystems = [
        fs for fs in FILESYSTEMS if fs in sbu_df["filesystem"].unique()
    ]

    fig, axes = plt.subplots(
        1,
        len(filesystems),
        figsize=(3.4, 1.65),
        sharex=True,
        sharey=True,
    )

    if len(filesystems) == 1:
        axes = [axes]

    legend_handles = {}

    for ax, filesystem in zip(axes, filesystems):
        plot_df = (
            sbu_df[sbu_df["filesystem"] == filesystem].sort_values("flip_count")
        )

        legend_handles["OK"] = plot_event(ax, plot_df, "OK")

        fail_mask = plot_df["ANY_FAIL"] > 0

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
                legend_handles[error] = plot_event(ax, plot_df, error)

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

        ax.set_title(filesystem, fontsize=8)

        ax.tick_params(axis="both", which="major", labelsize=8, length=3, width=0.6)
        ax.tick_params(axis="both", which="minor", length=1.5, width=0.4)

    axes[0].set_ylabel("Affected runs [%]", fontsize=8)

    fig.supxlabel("Number of bit flips", fontsize=8, y=0.15)

    legend_order = ["ANY_FAIL", "OK"] + [
        error for error in ERROR_TYPES if error in legend_handles
    ]

    fig.legend(
        [legend_handles[event] for event in legend_order],
        [LEGEND_LABELS[event] for event in legend_order],
        loc="upper center",
        bbox_to_anchor=(0.55, 1.00),
        ncol=3,
        fontsize=7,
        frameon=False,
    )

    plt.tight_layout(rect=[0, 0, 1, 0.84], w_pad=0.2)
    fig.subplots_adjust(wspace=0.15)

    plt.savefig("figure7.pdf", bbox_inches="tight")


data_dir = Path(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_DATA_DIR)
files = [str(data_dir / filename) for filename in FILE_METADATA]

rows = []

for filename in files:
    filesystem, flip_len = parse_filename(filename)

    for flip_count, repeat_count, counts in parse_fi_output(filename):
        print(
            f"\n{filesystem}, burst_len={flip_len}, "
            f"flip_count={flip_count} ({repeat_count} runs)"
        )

        for outcome in OUTCOMES:
            count = counts[outcome]

            if count == 0:
                continue

            percentage = count / repeat_count * 100

            print(f"{outcome:15s} {count:8d}  {percentage:10.6f}%")

        row = {
            "filesystem": filesystem,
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

plot_combined_causes_sbu(df)
