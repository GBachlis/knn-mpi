#!/usr/bin/env python3
# make_figs.py -- τα 6 γραφήματα της αναφοράς.
#   pip install matplotlib     (μία φορά)
#   python3 figures/make_figs.py   (γράφει τα fig_*.pdf δίπλα στο script)
# Κανένας χρόνος δεν είναι γραμμένος εδώ, μόνο ποιο job δείχνει κάθε γράφημα:
#   times.csv      -> total
#   results/*.out  -> compute max, gemm max, μνήμη (δεν υπάρχουν στο times.csv)
# Αν λείπει κάποια μέτρηση, το script σταματάει και λέει ποια.
import csv, re, sys
from pathlib import Path
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

INK, GREY, GRID = "#191919", "#666666", "#e4e4e4"
PART = {"Part 1": "#257de0", "Part 2": "#f47230", "Part 3": "#00b894"}
VIOLET, YELLOW, LIGHT = "#6a4ce2", "#f2a600", "#a8a8a8"
plt.rcParams.update({
    "font.family": "DejaVu Sans", "font.size": 9, "pdf.fonttype": 42,
    "text.color": INK, "axes.labelcolor": INK, "axes.edgecolor": GREY,
    "xtick.color": INK, "ytick.color": GREY, "axes.axisbelow": True,
    "axes.spines.top": False, "axes.spines.right": False,
    "legend.frameon": False, "axes.titlesize": 9.5,
})

def mean(v): return sum(v) / len(v)

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent                      # ο φάκελος του repo

def read_times():
    with open(ROOT / "times.csv", newline="", encoding="utf-8-sig") as f:
        return list(csv.DictReader(f))

def read_results():
    """{(job, step): {"compute":, "gemm":, "mem":}} από τα .out"""
    out = {}
    for path in sorted((ROOT / "results").glob("*.out")):
        cur, key = {}, None
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith("total "):           # αρχή νέου run
                cur, key = {}, None
            if m := re.search(r"compute max ([\d.]+) s", line): cur["compute"] = float(m[1])
            if m := re.match(r"gemm max ([\d.]+) s", line): cur["gemm"] = float(m[1])
            if m := re.fullmatch(r"job (\d+) step (\d+)", line.strip()):
                key = (m[1], m[2]); out[key] = cur
            if key and (m := re.match(r"memory: .*other processes .*max ([\d.]+) MB", line)):
                cur["mem"] = float(m[1])            # max εκτός rank 0
    return out

TIMES, RESULTS = read_times(), read_results()

def run(job, **want):
    """Η μοναδική γραμμή του times.csv για αυτό το job με αυτές τις τιμές στις στήλες."""
    hits = [r for r in TIMES if r["job"] == str(job)
            and all(r[c] == str(v) for c, v in want.items())]
    if len(hits) != 1:
        sys.exit(f"times.csv: {len(hits)} γραμμές (ήθελα 1) για job {job}, {want}")
    return hits[0]

def total(job, **want): return float(run(job, **want)["total"])

def result(job, what, **want):
    """Τιμή από το .out, για το step που δίνει το times.csv."""
    step = run(job, **want)["step"]
    try: return RESULTS[str(job), step][what]
    except KeyError: sys.exit(f"results/*.out: λείπει το {what} για job {job} step {step}")

def save(fig, name):
    fig.savefig(HERE / name, bbox_inches="tight", pad_inches=0.04)
    plt.close(fig)
    print("wrote", name)

# ---- 1. Μέγεθος tile (Part 1, personal, thread off, job 2823965) ----
def fig_tile():
    B = [128, 256, 512, 1024]
    data = {"64 × 2":  ([total(2823965, p=64, B=b) for b in B], VIOLET, "o"),
            "128 × 1": ([total(2823965, p=128, B=b) for b in B], YELLOW, "s")}
    fig, ax = plt.subplots(figsize=(4.6, 2.9))
    for name, (t, c, m) in data.items():
        ax.plot(range(4), t, color=c, marker=m, ms=6, lw=2)
        ax.text(3.1, t[-1], name, va="center")
        for x, y in enumerate(t):
            up = name == "64 × 2" and x < 3
            ax.annotate(f"{y:.1f}", (x, y), xytext=(0, 7 if up else (-14 if x < 3 else 7)),
                        textcoords="offset points", ha="center", fontsize=8, color=GREY)
    ax.set_xticks(range(4), B)
    ax.set_xlim(-0.25, 3.7); ax.set_ylim(0, 98)
    ax.set_xlabel("Μέγεθος πλακιδίου B"); ax.set_ylabel("Χρόνος (s)")
    ax.grid(axis="y", color=GRID, lw=0.7)
    save(fig, "fig_tile.pdf")

# ---- 2. Διατάξεις του Part 1 στους ίδιους 128 πυρήνες (3 runs) ----
def fig_part1():
    names = ["64 × 2, blocking", "64 × 2, χωρίς thread", "64 × 2, με thread", "128 × 1, χωρίς thread"]
    layouts = [dict(p=64, thread=0, variant="blocking"), dict(p=64, thread=0, variant="overlap"),
               dict(p=64, thread=1, variant="overlap"), dict(p=128, thread=0, variant="overlap")]
    jobs = {"personal (1 κόμβος)": [2824973, 2824975, 2824977],
            "mnist (2 κόμβοι)": [2824974, 2824976, 2824978]}
    data = {title: [[total(j, **l) for j in js] for l in layouts] for title, js in jobs.items()}
    fig, axes = plt.subplots(1, 2, figsize=(6.4, 2.1), sharey=True)
    for ax, (title, runs) in zip(axes, data.items()):
        m = [mean(r) for r in runs]
        err = [[a - min(r) for a, r in zip(m, runs)], [max(r) - a for a, r in zip(m, runs)]]
        ax.barh(range(4), m, height=0.6, color=PART["Part 1"], xerr=err,
                error_kw=dict(ecolor=INK, elinewidth=1, capsize=2))
        for y, (a, r) in enumerate(zip(m, runs)):
            ax.text(max(r) + 0.025 * max(m), y, f"{a:.2f}", va="center", fontsize=8)
        ax.set_yticks(range(4), names); ax.tick_params(axis="y", length=0, labelcolor=INK)
        ax.set_xlim(0, 1.18 * max(m)); ax.set_title(title, loc="left")
        ax.set_xlabel("Χρόνος (s)"); ax.grid(axis="x", color=GRID, lw=0.7)
    axes[0].invert_yaxis()
    fig.tight_layout(w_pad=1.5)
    save(fig, "fig_part1.pdf")

# ---- 3. Κλιμάκωση (personal, 2 πυρήνες ανά process, thread on) ----
def fig_scaling():
    p = [8, 16, 32, 64]
    # Part 2: η έκδοση με τρίγωνο. Για p = 64 από το job 2833695
    jobs = {"Part 1": ([2824980, 2824981, 2824982, 2824983], "o"),
            "Part 2": ([2833527, 2833528, 2833529, 2833695], "s"),
            "Part 3": ([2833726, 2833727, 2833728, 2833729], "^")}
    data = {name: ([total(j, data="personal", part=name[-1], p=q) for j, q in zip(js, p)], m)
            for name, (js, m) in jobs.items()}
    fig, ax = plt.subplots(figsize=(4.6, 3.2))
    for k, (name, (t, m)) in enumerate(data.items()):
        ax.plot(p, [t[0] * 8 / q for q in p], color=LIGHT, lw=1, ls="--",
                label="ιδανικό (1/p)" if k == 2 else None, zorder=1)
        ax.plot(p, t, color=PART[name], marker=m, ms=6, lw=2, label=name)
    ax.set_xscale("log", base=2); ax.set_yscale("log", base=2)
    ax.set_xticks(p, p)
    ax.set_yticks([12.5, 25, 50, 100, 200], ["12.5", "25", "50", "100", "200"])
    ax.set_ylim(11, 210); ax.minorticks_off()
    ax.set_xlabel("Αριθμός διεργασιών p"); ax.set_ylabel("Χρόνος (s), λογαριθμική κλίμακα")
    ax.grid(color=GRID, lw=0.7)
    h, l = ax.get_legend_handles_labels()
    order = [l.index(n) for n in ("Part 1", "Part 2", "Part 3", "ιδανικό (1/p)")]
    ax.legend([h[i] for i in order], [l[i] for i in order], loc="upper right", fontsize=8)
    save(fig, "fig_scaling.pdf")

# ---- κοινό για 4 και 6: 3 ομάδες (dataset) × 3 μπάρες (Part) ----
SETS, W = ["mnist", "personal", "sift1m"], 0.26
def xpos(s, k): return s + (k - 1) * (W + 0.025)

# ---- 4. Μνήμη ανά process (max εκτός rank 0, p = 64, job 2833695) ----
def fig_memory():
    mem = {name: [result(2833695, "mem", data=s, part=name[-1]) for s in SETS] for name in PART}
    fig, ax = plt.subplots(figsize=(4.8, 2.8))
    for k, (name, v) in enumerate(mem.items()):
        x = [xpos(s, k) for s in range(3)]
        ax.bar(x, v, W, color=PART[name], label=name)
        for a, b in zip(x, v): ax.text(a, b + 4, f"{b:.0f}", ha="center", fontsize=8)
    ax.set_xticks(range(3), SETS); ax.tick_params(axis="x", length=0)
    ax.set_ylim(0, 275); ax.set_ylabel("Μνήμη ανά διεργασία (MB)")
    ax.grid(axis="y", color=GRID, lw=0.7); ax.legend(loc="upper left", fontsize=8)
    save(fig, "fig_memory.pdf")

# ---- 5. Κρυμμένη επικοινωνία (Part 1, mnist, 64 × 2, jobs 2824974/76/78) ----
#  φαίνεται = T_both - T_compute,   κρυμμένη = T_comm - φαίνεται
def fig_hidden():
    jobs = [2824974, 2824976, 2824978]
    runs = {name: [[total(j, p=64, thread=th, variant=v) for j in jobs]
                   for v in ("overlap", "compute-only", "comm-only")]
            for name, th in (("με progress thread", 1), ("χωρίς progress thread", 0))}
    fig, ax = plt.subplots(figsize=(5.4, 1.6))
    for y, (name, r) in enumerate(runs.items()):
        both, comp, comm = map(mean, r)
        seen = both - comp; hid = comm - seen
        ax.barh(y, hid, 0.55, color=VIOLET, edgecolor="white", label="κρυμμένη" if y == 0 else None)
        ax.barh(y, seen, 0.55, left=hid, color=LIGHT, edgecolor="white",
                label="φαίνεται στον χρόνο" if y == 0 else None)
        ax.text(hid / 2, y, f"{100 * hid / comm:.0f}% ({hid:.2f} s)", ha="center", va="center", color="white")
        ax.text(comm + 0.015, y, f"{seen:.2f} s", va="center", fontsize=8)
        print(f"  {name}: both {both:.3f} compute {comp:.3f} comm {comm:.3f} hidden {100*hid/comm:.1f}%")
    ax.set_yticks(range(2), runs); ax.tick_params(axis="y", length=0, labelcolor=INK)
    ax.invert_yaxis(); ax.set_xlim(0, 1.25)
    ax.set_xlabel("Χρόνος επικοινωνίας (s)")
    ax.legend(loc="lower left", bbox_to_anchor=(0, 1.0), ncol=2, fontsize=8, borderaxespad=0.2)
    save(fig, "fig_hidden.pdf")

# ---- 6. Πού πηγαίνει ο χρόνος (64 × 2, job 2833695) ----
#  Τα max του gemm και του rest έρχονται από διαφορετικά ranks και μαζί μπορεί να
#  ξεπερνάνε το total. Γι' αυτό: rest = compute - gemm, άλλο = total - compute.
#  Ύψος: % του Part 1 (αλλιώς το mnist δεν φαίνεται). Πάνω στις μπάρες: δευτερόλεπτα.
def fig_breakdown():
    def parts(name, part):              # (total, compute max, gemm max)
        w = dict(data=name, part=part)
        return total(2833695, **w), result(2833695, "compute", **w), result(2833695, "gemm", **w)
    raw = {name: [parts(name, k) for k in (1, 2, 3)] for name in SETS}
    fig, ax = plt.subplots(figsize=(5.4, 3.1))
    for s, name in enumerate(SETS):
        ref = raw[name][0][0]
        for k, (tot, comp, gemm) in enumerate(raw[name]):
            x, bottom = xpos(s, k), 0
            for val, c, lab in ((gemm, VIOLET, "dgemm"),
                                (comp - gemm, YELLOW, "υπόλοιπος υπολογισμός"),
                                (tot - comp, INK, "επικοινωνία, merge, αναμονή")):
                h = 100 * val / ref
                ax.bar(x, h, W, bottom=bottom, color=c, label=lab if s == k == 0 else None)
                bottom += h
            ax.text(x, bottom + 1.5, f"{tot:.1f} s", ha="center", fontsize=8)
            ax.text(x, -2, f"P{k + 1}", ha="center", va="top", fontsize=8, color=GREY)
    ax.set_xticks(range(3), SETS); ax.tick_params(axis="x", length=0, pad=13)
    ax.set_ylim(0, 110); ax.set_yticks(range(0, 101, 25)); ax.set_ylabel("Χρόνος (% του Part 1)")
    ax.grid(axis="y", color=GRID, lw=0.7)
    ax.legend(loc="lower left", bbox_to_anchor=(-0.1, 1.0), ncol=3, fontsize=8,
              columnspacing=1.2, handlelength=1.2)
    save(fig, "fig_breakdown.pdf")

if __name__ == "__main__":
    for f in (fig_tile, fig_part1, fig_scaling, fig_memory, fig_hidden, fig_breakdown): f()
