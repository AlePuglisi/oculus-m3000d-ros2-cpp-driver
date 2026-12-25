#!/usr/bin/env python3
"""@file plot_ping_size_sweep.py
@brief Plot and summarise the CSV written by the `ping_size_sweep` node.

Reads one or more sweep CSVs (several runs or repetitions are merged by configuration) and makes:
- `<stem>_by_range.png`: ping size, range lines, range resolution, ping rate and throughput
  against the range, one column per network speed, one colour per frequency mode and number of
  beams (blues 1.2 MHz, orange/red 3 MHz, lighter for 256 beams), one marker per bit depth;
- `<stem>_rate_vs_size.png`: ping rate against ping size, with the rate that each network speed
  cap allows (cap / size) and the requested maximum ping rate;
- `<stem>_summary.md`: the table of every configuration (with the sample statistics: zero and
  saturated shares, distinct levels, median as a share of full scale), the fitted size model,
  8-bit against 16-bit for the configurations measured with both, and the configurations that
  reach the target rate.

Usage: `plot_ping_size_sweep.py <sweep.csv> [more.csv ...] [--out DIR] [--target-hz 10]
[--efficiency 0.94] [--show]`. Needs matplotlib (no ROS).

@author Alessandro Puglisi (2026)
@copyright MIT License. This file is part of the Barreleye payload project (pi5-barreleye-payload)
and is released under the MIT License. See the LICENSE file for details.
"""

import argparse
import csv
import math
import os
import statistics
import sys
from collections import defaultdict

## Text and chart inks (light surface): primary text, secondary text, grid, reference lines.
INK = {"text": "#191919", "muted": "#666666", "grid": "#e6e6e6", "ref": "#8c8c8c"}
## Colour per (frequency mode, nbeams parameter): 1.2 MHz in blues, 3 MHz in orange and red,
## the lighter shade for 256 beams (nbeams 0) and the darker one for 512 beams (nbeams 1).
SERIES_COLOR = {(1, 0): "#7db4f0", (1, 1): "#1a4f9c", (2, 0): "#f4892f", (2, 1): "#c62a2a"}
## Name of each frequency mode.
MODE_NAME = {1: "1.2 MHz", 2: "3.0 MHz"}
## Marker per bit depth.
BITS_MARKER = {16: "o", 8: "^"}
## Nominal maximum of the Oculus ping_rate values [Hz].
PING_RATE_HZ = {0: 10.0, 1: 15.0, 2: 40.0, 3: 5.0, 4: 2.0}


def fnum(row, key):
    """@brief Read a numeric CSV cell.

    @param row CSV row (dict).
    @param key Column name.
    @return The value as float, or NaN when empty or missing.
    """
    v = row.get(key, "")
    try:
        return float(v) if v not in ("", None) else math.nan
    except ValueError:
        return math.nan


def load_rows(paths):
    """@brief Read the sweep CSVs.

    @param paths CSV file paths.
    @return List of rows (dicts), every file merged.
    @throws SystemExit if a file lacks the sweep columns.
    """
    rows = []
    for path in paths:
        with open(path, newline="") as f:
            reader = csv.DictReader(f)
            needed = {"frequency_mode", "nbeams_param", "range_req_m", "status", "msg_kB_mean"}
            if not needed.issubset(reader.fieldnames or []):
                sys.exit(f"{path}: not a ping_size_sweep CSV (missing {needed})")
            for r in reader:
                r["_file"] = os.path.basename(path)
                rows.append(r)
    return rows


def bits_of(row):
    """@brief Requested bits per sample of a row.

    CSVs written before the `bit_depth_param` column only have 16-bit pings (the sonar node forced
    them): fall back to the measured sample size, then to 16.

    @param row CSV row (dict).
    @return 8 or 16.
    """
    for key, scale in (("bit_depth_param", 1), ("sample_bytes", 8)):
        v = fnum(row, key)
        if math.isfinite(v):
            return int(v * scale)
    return 16


def finite(values):
    """@brief Keep the finite numbers.

    @param values Iterable of floats.
    @return List without NaN or infinite values.
    """
    return [v for v in values if math.isfinite(v)]


def avg(values):
    """@brief Mean of the finite values.

    @param values Iterable of floats.
    @return The mean, or NaN when there is none.
    """
    v = finite(values)
    return statistics.fmean(v) if v else math.nan


def aggregate(rows):
    """@brief Merge the rows of the same configuration (repetitions, several files).

    The key is (network speed, frequency mode, nbeams parameter, bit depth, requested range).
    Means are taken over the repetitions; the size and rate spreads keep the extremes of every
    window.

    @param rows CSV rows with status `ok`.
    @return Dict key -> dict of aggregated values.
    """
    groups = defaultdict(list)
    for r in rows:
        key = (int(fnum(r, "network_speed")), int(fnum(r, "frequency_mode")),
               int(fnum(r, "nbeams_param")), bits_of(r), round(fnum(r, "range_req_m"), 3))
        groups[key].append(r)
    out = {}
    for key, rs in groups.items():
        p05 = finite(fnum(r, "period_ms_p05") for r in rs)
        p95 = finite(fnum(r, "period_ms_p95") for r in rs)
        beams = [int(fnum(r, "n_beams")) for r in rs if math.isfinite(fnum(r, "n_beams"))]
        sample = [int(fnum(r, "sample_bytes")) for r in rs
                  if math.isfinite(fnum(r, "sample_bytes"))]
        out[key] = {
            "n": len(rs),
            "pings": sum(int(fnum(r, "pings")) for r in rs if math.isfinite(fnum(r, "pings"))),
            "size_kb": avg(fnum(r, "msg_kB_mean") for r in rs),
            "size_min": min(finite(fnum(r, "msg_kB_min") for r in rs), default=math.nan),
            "size_max": max(finite(fnum(r, "msg_kB_max") for r in rs), default=math.nan),
            "ros_kb": avg(fnum(r, "ros_kB_mean") for r in rs),
            "lines": avg(fnum(r, "n_ranges_mean") for r in rs),
            "res_mm": avg(fnum(r, "range_resolution_mm") for r in rs),
            "span_m": avg(fnum(r, "image_span_m") for r in rs),
            "step": avg(fnum(r, "step_bytes") for r in rs),
            "overhead": avg(fnum(r, "overhead_bytes") for r in rs),
            "rate": avg(fnum(r, "rate_hz") for r in rs),
            "rate_received": avg(fnum(r, "rate_received_hz") for r in rs),
            "rate_lo": 1e3 / max(p95) if p95 else math.nan,  # slowest 5 % of the periods
            "rate_hi": 1e3 / min(p05) if p05 else math.nan,  # fastest 5 %
            "mbps": avg(fnum(r, "throughput_mbps") for r in rs),
            "latency": avg(fnum(r, "latency_ms_median") for r in rs),
            "gaps": sum(int(fnum(r, "ping_id_gaps")) for r in rs
                        if math.isfinite(fnum(r, "ping_id_gaps"))),
            "limited": statistics.mode([r.get("limited_by", "") for r in rs]),
            "ping_rate": int(fnum(rs[0], "ping_rate_param")),
            "beams": statistics.mode(beams) if beams else None,
            "sample": statistics.mode(sample) if sample else None,
            "zero_pct": avg(fnum(r, "zero_pct") for r in rs),
            "sat_pct": avg(fnum(r, "sat_pct") for r in rs),
            "levels": max(finite(fnum(r, "levels_used") for r in rs), default=math.nan),
            "p50_fs": avg(fnum(r, "p50_fs_pct") for r in rs),
            "p99_fs": avg(fnum(r, "p99_fs_pct") for r in rs),
        }
    return out


def cell(x, digits):
    """@brief Number as a table cell.

    @param x Value.
    @param digits Digits after the decimal point.
    @return The formatted number, or "-" for NaN.
    """
    return f"{x:.{digits}f}" if math.isfinite(x) else "-"


def speed_label(speed):
    """@brief Name of a network speed value.

    @param speed network_speed [Mbit/s].
    @return Text for titles and legends.
    """
    return "no cap (link speed)" if speed in (0, 255) else f"cap {speed} Mbit/s"


def series_label(mode, nbeams, bits):
    """@brief Legend text of one series.

    The beam count is the requested one (nbeams parameter), not the one measured at one point:
    a point whose window caught pings of another configuration (for example right after a
    frequency switch) would otherwise rename the whole series.

    @param mode Frequency mode.
    @param nbeams nbeams parameter.
    @param bits Requested bits per sample.
    @return Text such as "1.2 MHz, 512 beams, 16-bit".
    """
    count = 512 if nbeams == 1 else 256
    return f"{MODE_NAME.get(mode, mode)}, {count} beams, {bits}-bit"


def style_axes(ax, ylabel):
    """@brief Recessive axes: light y grid, no top/right spines, muted ticks.

    @param ax Matplotlib axes.
    @param ylabel Y axis label.
    @return None.
    """
    ax.set_ylabel(ylabel, color=INK["muted"])
    ax.grid(axis="y", color=INK["grid"], linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color("#b3b3b3")
    ax.tick_params(colors=INK["muted"], labelsize=8)


def legend_outside(ax):
    """@brief Legend of one panel, outside the plot on its right, so it never covers data.

    @param ax Matplotlib axes.
    @return None.
    """
    ax.legend(fontsize=7.5, frameon=False, loc="upper left", bbox_to_anchor=(1.02, 1.0),
              borderaxespad=0.0, handlelength=2.6)


def range_axis(ax, ranges):
    """@brief X axis of a by-range panel: a labelled tick at each requested range, on every panel.

    @param ax Matplotlib axes.
    @param ranges Requested ranges of the sweep [m], sorted.
    @return None.
    """
    from matplotlib.ticker import FormatStrFormatter

    if 0 < len(ranges) <= 16:
        ax.set_xticks(ranges)
    ax.xaxis.set_major_formatter(FormatStrFormatter("%g"))
    ax.tick_params(axis="x", labelbottom=True)  # sharex hides them on the upper panels
    ax.set_xlabel("Requested range [m]", color=INK["muted"])


def plot_by_range(plt, agg, efficiency, target_hz, path):
    """@brief Small multiples: metrics (rows) against range, one column per network speed.

    Every panel has its own range axis and its own legend (series, plus the reference line of the
    panel), so a panel can be cut out of the figure on its own.

    @param plt matplotlib.pyplot.
    @param agg Output of aggregate().
    @param efficiency TCP payload share of the capped wire rate (for the cap reference lines).
    @param target_hz Requested maximum ping rate, drawn as a reference.
    @param path Output PNG path.
    @return None.
    """
    speeds = sorted({k[0] for k in agg})
    metrics = [
        ("size_kb", "Ping size [kB]"),
        ("lines", "Range lines"),
        ("res_mm", "Range resolution [mm]"),
        ("rate", "Ping rate [Hz]"),
        ("mbps", "Sonar output [Mbit/s]"),
    ]
    fig, axes = plt.subplots(len(metrics), len(speeds),
                             figsize=(7.6 * len(speeds), 3.1 * len(metrics)),
                             sharex="col", squeeze=False, layout="constrained")
    # Room between the panels for each one's range axis, and between the columns for the legends.
    fig.get_layout_engine().set(h_pad=0.12, w_pad=0.12, hspace=0.04, wspace=0.06)
    ranges = sorted({k[4] for k in agg})
    for c, speed in enumerate(speeds):
        series = sorted({(k[1], k[2], k[3]) for k in agg if k[0] == speed})
        # Small x offset per series: equal values (often the case) would hide each other.
        gap = min((b - a for a, b in zip(ranges, ranges[1:])), default=1.0)
        dodge = {s: (i - (len(series) - 1) / 2) * 0.06 * gap for i, s in enumerate(series)}
        for r, (metric, ylabel) in enumerate(metrics):
            ax = axes[r][c]
            style_axes(ax, ylabel if c == 0 else "")
            for mode, nbeams, bits in series:
                keys = sorted(k for k in agg if k[:4] == (speed, mode, nbeams, bits))
                xs = [k[4] + dodge[(mode, nbeams, bits)] for k in keys]
                ys = [agg[k][metric] for k in keys]
                marker = BITS_MARKER.get(bits, "o")
                color = SERIES_COLOR.get((mode, nbeams), INK["text"])
                label = series_label(mode, nbeams, bits)
                if metric == "size_kb":
                    lo = [max(0.0, y - agg[k]["size_min"]) for k, y in zip(keys, ys)]
                    hi = [max(0.0, agg[k]["size_max"] - y) for k, y in zip(keys, ys)]
                    ax.errorbar(xs, ys, yerr=[lo, hi], fmt="none", ecolor=color, elinewidth=0.8,
                                capsize=2, alpha=0.7)
                if metric == "rate":
                    lo = [max(0.0, y - agg[k]["rate_lo"]) for k, y in zip(keys, ys)]
                    hi = [max(0.0, agg[k]["rate_hi"] - y) for k, y in zip(keys, ys)]
                    ax.errorbar(xs, ys, yerr=[lo, hi], fmt="none", ecolor=color, elinewidth=0.8,
                                capsize=2, alpha=0.7)
                ax.plot(xs, ys, linestyle="-", marker=marker, color=color, linewidth=1.5,
                        markersize=5, markeredgecolor="white", markeredgewidth=0.8, label=label)
            # Reference lines are named in the legend: a label on the line could sit on a point.
            if metric == "rate":
                ax.axhline(target_hz, color=INK["ref"], linestyle=":", linewidth=1.2,
                           label=f"ping_rate max {target_hz:g} Hz")
                top = max(finite(agg[k]["rate_hi"] for k in agg if k[0] == speed), default=0)
                ax.set_ylim(0, max(target_hz * 1.2, top * 1.05))
            if metric == "mbps" and 0 < speed < 255:
                ax.axhline(speed, color=INK["ref"], linestyle=":", linewidth=1.2,
                           label=f"cap {speed} Mbit/s (~{speed * efficiency:.1f} of payload)")
                ax.set_ylim(0, speed * 1.2)
            capped_mbps = metric == "mbps" and 0 < speed < 255
            if metric in ("size_kb", "lines", "mbps") and not capped_mbps:
                ax.set_ylim(bottom=0)
            if r == 0:
                ax.set_title(speed_label(speed), color=INK["text"], fontsize=10, loc="left")
            range_axis(ax, ranges)
            legend_outside(ax)
    fig.suptitle("Oculus ping size and rate against the requested range\n"
                 "Size bars: min-max of the pings. Rate bars: 5-95 % of the periods. Each series "
                 "is shifted slightly along x\nso that equal values stay visible.",
                 color=INK["text"], fontsize=9.5, x=0.01, ha="left", linespacing=1.4)
    fig.savefig(path, dpi=130)


def plot_rate_vs_size(plt, agg, efficiency, target_hz, path):
    """@brief Ping rate against ping size, with the rate each cap allows (cap / size).

    One panel per network speed, so the cap curve of a panel is the one its points obey. Colour:
    frequency mode and number of beams (as in plot_by_range); marker: bit depth.

    @param plt matplotlib.pyplot.
    @param agg Output of aggregate().
    @param efficiency TCP payload share of the capped wire rate.
    @param target_hz Requested maximum ping rate.
    @param path Output PNG path.
    @return None.
    """
    speeds = sorted({k[0] for k in agg})
    fig, axes = plt.subplots(1, len(speeds), figsize=(7.6 * len(speeds), 4.6), squeeze=False,
                             layout="constrained")
    fig.get_layout_engine().set(w_pad=0.12, wspace=0.06)
    size_max = max(finite(v["size_kb"] for v in agg.values()), default=600.0) * 1.1
    for c, speed in enumerate(speeds):
        ax = axes[0][c]
        style_axes(ax, "Ping rate [Hz]" if c == 0 else "")
        for mode, nbeams, bits in sorted({k[1:4] for k in agg if k[0] == speed}):
            keys = [k for k in agg if k[:4] == (speed, mode, nbeams, bits)]
            color = SERIES_COLOR.get((mode, nbeams), INK["text"])
            ax.scatter([agg[k]["size_kb"] for k in keys], [agg[k]["rate"] for k in keys],
                       marker=BITS_MARKER.get(bits, "o"), s=36, facecolors=color,
                       edgecolors="white", linewidths=0.8,
                       label=series_label(mode, nbeams, bits), zorder=3)
        # Reference lines are named in the legend: the points lie on the cap curve.
        if 0 < speed < 255:
            xs = [size_max * i / 200 for i in range(8, 201)]
            ys = [speed * 1e6 * efficiency / 8.0 / (x * 1e3) for x in xs]
            ax.plot(xs, ys, color=INK["ref"], linestyle="--", linewidth=1.2, zorder=2,
                    label=f"cap / size ({speed} Mbit/s, {efficiency:.2f} payload)")
        ax.axhline(target_hz, color=INK["ref"], linestyle=":", linewidth=1.2, zorder=2,
                   label=f"ping_rate max {target_hz:g} Hz")
        ax.set_xlim(0, size_max)
        ax.set_ylim(0, max(target_hz * 1.25, max(finite(agg[k]["rate"] for k in agg
                                                        if k[0] == speed), default=0) * 1.15))
        ax.set_xlabel("Ping size [kB] (Oculus message)", color=INK["muted"])
        ax.set_title(speed_label(speed), color=INK["text"], fontsize=10, loc="left")
        legend_outside(ax)
    fig.savefig(path, dpi=130)


def fit_size_model(agg):
    """@brief Least-squares fit of size = overhead + lines * step (bytes), per beams and sample.

    @param agg Output of aggregate().
    @return Dict (beams, sample bytes) -> (overhead bytes, bytes per line, max error bytes, n).
    """
    groups = defaultdict(list)
    for v in agg.values():
        if v["beams"] and v["sample"] and math.isfinite(v["lines"]) and math.isfinite(v["size_kb"]):
            groups[(v["beams"], v["sample"])].append((v["lines"], v["size_kb"] * 1e3))
    fits = {}
    for key, pts in groups.items():
        if len(pts) < 2 or len({p[0] for p in pts}) < 2:
            continue
        mx = statistics.fmean(p[0] for p in pts)
        my = statistics.fmean(p[1] for p in pts)
        sxx = sum((p[0] - mx) ** 2 for p in pts)
        slope = sum((p[0] - mx) * (p[1] - my) for p in pts) / sxx
        intercept = my - slope * mx
        err = max(abs(p[1] - (intercept + slope * p[0])) for p in pts)
        fits[key] = (intercept, slope, err, len(pts))
    return fits


def write_summary(agg, rows, efficiency, target_hz, path):
    """@brief Markdown summary: per-configuration table, size model, best configurations.

    @param agg Output of aggregate().
    @param rows All CSV rows (to report the failed configurations).
    @param efficiency TCP payload share of the capped wire rate.
    @param target_hz Rate to reach.
    @param path Output markdown path.
    @return The summary text.
    """
    lines = ["# Oculus ping size sweep", ""]
    lines.append("Bits: requested / sent. Samples (full pings): zero and saturated shares, "
                 "distinct levels, median as a share of full scale.")
    lines.append("")
    lines.append("| cap | mode | beams | bits | range m | lines | res mm | size kB | rate Hz "
                 "| (received) | Mbit/s | id gaps | limited by | zero % | sat % | levels "
                 "| median %FS |")
    lines.append("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
    for k in sorted(agg):
        v = agg[k]
        sent = v["sample"] * 8 if v["sample"] else "?"
        lines.append(
            f"| {speed_label(k[0])} | {MODE_NAME.get(k[1], k[1])} | {v['beams'] or '?'} "
            f"| {k[3]} / {sent} | {k[4]:g} | {v['lines']:.0f} | {v['res_mm']:.2f} "
            f"| {v['size_kb']:.1f} | {v['rate']:.2f} | {v['rate_received']:.2f} "
            f"| {v['mbps']:.1f} | {v['gaps']} | {v['limited']} | {cell(v['zero_pct'], 1)} "
            f"| {cell(v['sat_pct'], 2)} | {cell(v['levels'], 0)} | {cell(v['p50_fs'], 2)} |")
    failed = [r for r in rows if r.get("status") != "ok"]
    if failed:
        lines += ["", "Configurations not measured:", ""]
        for r in failed:
            lines.append(f"- {MODE_NAME.get(int(fnum(r, 'frequency_mode')), '?')}, nbeams "
                         f"{r['nbeams_param']}, {bits_of(r)}-bit, {r['range_req_m']} m, "
                         f"network_speed {r['network_speed']}: {r['status']} "
                         f"{r.get('note', '')}")

    lines += ["", "## Size model", "",
              "size = overhead + range lines x bytes per line, fitted per (beams, sample size):",
              ""]
    for (beams, sample), (b0, b1, err, n) in sorted(fit_size_model(agg).items()):
        lines.append(f"- {beams} beams, {sample * 8}-bit: overhead {b0:.0f} B, {b1:.1f} B/line "
                     f"(expected {beams * sample + 4} = {beams} x {sample} + 4 gain bytes), "
                     f"max error {err:.0f} B over {n} configurations")
    for mode in sorted({k[1] for k in agg}):
        vs = [v for k, v in agg.items() if k[1] == mode and math.isfinite(v["lines"])]
        if vs:
            n_lo, n_hi = min(v["lines"] for v in vs), max(v["lines"] for v in vs)
            r_lo, r_hi = min(v["res_mm"] for v in vs), max(v["res_mm"] for v in vs)
            lines.append(f"- {MODE_NAME.get(mode, mode)}: range lines {n_lo:.0f} to {n_hi:.0f}, "
                         f"resolution {r_lo:.2f} to {r_hi:.2f} mm")

    pairs = [(k, k[:3] + (8,) + k[4:]) for k in sorted(agg) if k[3] == 16]
    pairs = [(k16, k8) for k16, k8 in pairs if k8 in agg]
    if pairs:
        lines += ["", "## 8-bit against 16-bit (same cap, mode, beams and range)", "",
                  "| cap | mode | beams | range m | size kB 16 / 8 | rate Hz 16 / 8 "
                  "| zero % 16 / 8 | sat % 16 / 8 | levels 16 / 8 | median %FS 16 / 8 |",
                  "|---|---|---|---|---|---|---|---|---|---|"]
        for k16, k8 in pairs:
            a, b = agg[k16], agg[k8]
            lines.append(
                f"| {speed_label(k16[0])} | {MODE_NAME.get(k16[1], k16[1])} | {a['beams'] or '?'} "
                f"| {k16[4]:g} | {a['size_kb']:.1f} / {b['size_kb']:.1f} "
                f"| {a['rate']:.2f} / {b['rate']:.2f} "
                f"| {cell(a['zero_pct'], 1)} / {cell(b['zero_pct'], 1)} "
                f"| {cell(a['sat_pct'], 2)} / {cell(b['sat_pct'], 2)} "
                f"| {cell(a['levels'], 0)} / {cell(b['levels'], 0)} "
                f"| {cell(a['p50_fs'], 2)} / {cell(b['p50_fs'], 2)} |")
        lines += ["", "A higher zero share at 8-bit means weak echoes fall below the first level; "
                  "a higher saturated share means strong echoes clip; a median near 0 %FS means "
                  "the 8 bits are mostly unused."]

    lines += ["", f"## Configurations reaching {target_hz:g} Hz (finest resolution first)", ""]
    good = sorted((k for k in agg if agg[k]["rate"] >= 0.95 * target_hz),
                  key=lambda k: (agg[k]["res_mm"], -agg[k]["lines"]))
    if not good:
        need = [f"{agg[k]['size_kb']:.0f} kB -> "
                f"{agg[k]['size_kb'] * target_hz * 8 / 1e3 / efficiency:.0f} Mbit/s"
                for k in sorted(agg)[:3]]
        lines.append(f"None. Output needed for {target_hz:g} Hz = size x rate x 8 / "
                     f"{efficiency:.2f}, e.g. " + ", ".join(need))
    for k in good:
        v = agg[k]
        lines.append(f"- {speed_label(k[0])}, {MODE_NAME.get(k[1], k[1])}, {v['beams']} beams, "
                     f"{k[3]}-bit, {k[4]:g} m: {v['lines']:.0f} lines x {v['res_mm']:.2f} mm, "
                     f"{v['size_kb']:.0f} kB, {v['rate']:.2f} Hz, {v['mbps']:.1f} Mbit/s")
    text = "\n".join(lines) + "\n"
    with open(path, "w") as f:
        f.write(text)
    return text


def main():
    """@brief Parse the arguments, aggregate the CSVs, write the figures and the summary.

    @return Process exit code.
    """
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[1].replace("@brief ", ""))
    parser.add_argument("csv", nargs="+", help="CSV files written by ping_size_sweep")
    parser.add_argument("--out", help="output directory (default: next to the first CSV)")
    parser.add_argument("--target-hz", type=float, default=None,
                        help="rate to reach (default: the ping_rate of the sweep, 10 Hz)")
    parser.add_argument("--efficiency", type=float, default=0.94,
                        help="TCP payload share of a capped wire rate (1448 of 1538 bytes: 0.94)")
    parser.add_argument("--show", action="store_true", help="open the figures")
    args = parser.parse_args()

    rows = load_rows(args.csv)
    ok = [r for r in rows if r.get("status") == "ok" and math.isfinite(fnum(r, "msg_kB_mean"))]
    if not ok:
        print("No measured configuration (status ok) in the CSV.", file=sys.stderr)
        return 1
    agg = aggregate(ok)
    target = args.target_hz
    if target is None:
        target = PING_RATE_HZ.get(int(fnum(ok[0], "ping_rate_param")), 10.0)

    out_dir = args.out or os.path.dirname(os.path.abspath(args.csv[0]))
    os.makedirs(out_dir, exist_ok=True)
    stem = os.path.splitext(os.path.basename(args.csv[0]))[0]
    summary = write_summary(agg, rows, args.efficiency, target,
                            os.path.join(out_dir, f"{stem}_summary.md"))
    print(summary)

    import matplotlib
    if not args.show:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    plt.rcParams.update({"font.size": 9, "text.color": INK["text"],
                         "axes.labelcolor": INK["muted"]})
    by_range = os.path.join(out_dir, f"{stem}_by_range.png")
    rate_size = os.path.join(out_dir, f"{stem}_rate_vs_size.png")
    plot_by_range(plt, agg, args.efficiency, target, by_range)
    plot_rate_vs_size(plt, agg, args.efficiency, target, rate_size)
    print(f"Figures: {by_range}\n         {rate_size}")
    if args.show:
        plt.show()
    return 0


## @cond
if __name__ == "__main__":
    sys.exit(main())
## @endcond
