#!/usr/bin/env python3
"""The grid of references/grid.md on a repository: its measured metrics and their notes.

Usage: python3 -I grid.py <repository> [--barad <barad.json>] [--note <id>=<1 to 5> ...] [--json]

Measured here, from the files git tracks and the last 100 commits without merges: S1 size, S2
complexity (with lizard, when it is installed), S3 cycles, S4 duplication, E1 hidden coupling
(with a Barad-Dur JSON report, --barad, for the imports of JavaScript), E2 fixes and V2 tests that
follow the code. V1, G1 to G4 and K1 are read by hand, as references/grid.md says, and given with
--note (V1=5, once per metric): the global note is computed once every one is given. A metric
that cannot be measured is NC with its reason, never a note.

The code of others (vendor, third_party, node_modules, external, generated) and translation tables
are left out; code and tests are told apart as check.sh tells them. The graphs of S3 and E1 are
those of grid_graphs.py. It reads files and git only and writes nothing. A Markdown section, or
JSON with --json. Exit 0, or 2 when it cannot run.
"""

import argparse
import collections
import csv
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys

# The modules beside it are imported without leaving their bytecode there: nothing is written into
# the folder of the script.
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import gitenv
import grid_graphs as graphs
import grid_scales as scales

USAGE = "usage: python3 -I grid.py <repository> [--barad <barad.json>] [--note <id>=<1 to 5> ...] [--json]"
OTHERS = re.compile(r"(^|/)(vendor|third_?party|node_modules|external|generated)/", re.IGNORECASE)
SOURCE = re.compile(r"\.(rs|c|cc|cpp|cxx|h|hh|hpp|js|mjs|cjs|ts|jsx|tsx|py|go|java|cs|kt|php|swift|sh|bash|ps1)$")
TEST = re.compile(
    r"(^|/)(tests?|__tests__|spec)/|(^|/)test_[^/]*\.py$|_tests?\.(rs|py|go)$|\.(test|spec)\.[cm]?[jt]sx?$"
)
PAGE = re.compile(r"\.html?$", re.IGNORECASE)
DATA = re.compile(r"(^|/)(i18n|locales?|translations?)(/|\.)", re.IGNORECASE)
FIX = re.compile(r"^(\[(fix|bug)\]|fix(\(|:|!))", re.IGNORECASE)
HASH_COMMENT = (".py", ".sh", ".bash", ".ps1")
IMPORT = re.compile(r"^(use |import |from \S+ import |#include|using |extern crate |mod \w+;$|require\()")
CLOSING = re.compile(r"^[\s{}()\[\];,]*$")
BUDGET_CODE, BUDGET_TEST = 1500, 2000
WINDOW, BLOCK = 100, 6


def git(repository, *args):
    command = ["git", "-c", "core.quotePath=false", "-C", repository, *args]
    return subprocess.run(command, check=True, capture_output=True, text=True, timeout=120, env=gitenv.clean()).stdout


def tracked(repository):
    """The files git tracks, outside the code of others."""
    return [path for path in git(repository, "ls-files", "-z").split("\0") if path and not OTHERS.search(path)]


def source_files(repository, files):
    """The code files and the test files, translation tables apart."""
    sources = [p for p in files if SOURCE.search(p) and os.path.isfile(os.path.join(repository, p))]
    return [p for p in sources if not TEST.search(p) and not DATA.search(p)], [p for p in sources if TEST.search(p)]


def size(lines, code, tests):
    over = [(lines[p], p) for p in code if lines[p] > BUDGET_CODE]
    over += [(lines[p], p) for p in tests if lines[p] > BUDGET_TEST]
    return {"over": sum(n for n, _ in over), "lines": sum(lines.values()), "files": sorted(over, reverse=True)}


def risk(ccn):
    """The risk class of a cyclomatic complexity: SEI's, as SIG uses them."""
    if ccn > 50:
        return "very_high"
    if ccn > 20:
        return "high"
    return "moderate" if ccn > 10 else None


def complexity(repository, code):
    """Function lines by risk, with lizard, and the five most complex functions; None without it."""
    if not shutil.which("lizard"):
        return None
    out = subprocess.run(
        ["lizard", "--csv", *code], cwd=repository, capture_output=True, text=True, check=False, timeout=600
    )
    lines = {"total": 0, "moderate": 0, "high": 0, "very_high": 0}
    worst = []
    for row in csv.reader(io.StringIO(out.stdout)):
        if len(row) >= 8 and row[0].isdigit():
            lines["total"] += int(row[0])
            if risk(int(row[1])):
                lines[risk(int(row[1]))] += int(row[0])
                worst.append((int(row[1]), row[7], row[6]))
    return lines | {"worst": sorted(worst, reverse=True)[:5]}


def significant(path, text):
    """The lines that carry logic: no blank, no comment, no import, no closing punctuation alone."""
    comment = ("#",) if path.endswith(HASH_COMMENT) else ("//", "/*", "*", "*/")
    lines = (" ".join(raw.split()) for raw in text.splitlines())
    return [
        line for line in lines if line and not (CLOSING.match(line) or IMPORT.match(line) or line.startswith(comment))
    ]


def apart(found):
    """Two places of one block that are not the same lines: two files, or BLOCK lines away."""
    return any(a[0] != b[0] or abs(a[1] - b[1]) >= BLOCK for i, a in enumerate(found) for b in found[i + 1 :])


def duplication(texts):
    """The significant lines in a block of BLOCK significant lines found again in another place."""
    places = collections.defaultdict(list)
    counted = {}
    for path, text in texts.items():
        lines = significant(path, text)
        counted[path] = len(lines)
        for start in range(len(lines) - BLOCK + 1):
            places[hashlib.sha1("\n".join(lines[start : start + BLOCK]).encode()).digest()].append((path, start))
    covered = collections.defaultdict(set)
    for found in filter(apart, places.values()):
        for path, start in found:
            covered[path].update(range(start, start + BLOCK))
    by_file = sorted(((len(lines), path) for path, lines in covered.items()), reverse=True)
    return {"duplicated": sum(n for n, _ in by_file), "lines": sum(counted.values()), "files": by_file[:5]}


def commits(repository):
    """The last WINDOW commits without merges: (subject, files) each."""
    log = git(repository, "log", "--no-merges", f"-n{WINDOW}", "--name-only", "--format=%x1e%s")
    chunks = [chunk.strip("\n").split("\n") for chunk in log.split("\x1e")[1:]]
    return [(chunk[0], [f for f in chunk[1:] if f]) for chunk in chunks]


def changes_a_test(files):
    """A test file, or a file under a folder of tests (its data included), even one deleted since."""
    return any(TEST.search(f) for f in files)


def code_changes(window, code):
    """The code files each commit changes, and the files of the commits that change code."""
    changed = [[f for f in files if f in code] for _, files in window]
    return changed, [files for (_, files), own in zip(window, changed, strict=True) if own]


def history(window, code):
    """Fixes, the commits that change code and those of them that change a test, the hot files."""
    changed, touched = code_changes(window, code)
    counts = collections.Counter(f for files in changed for f in files)
    hot = sorted(counts.items(), key=lambda item: (-item[1], item[0]))
    # The five most changed and every file tied with the fifth: the order the history is read in
    # picks none of them.
    floor = hot[4][1] if len(hot) > 5 else 0
    return {
        "commits": len(window),
        "fixes": len([subject for subject, _ in window if FIX.search(subject)]),
        "code_commits": len(touched),
        "with_tests": len([files for files in touched if changes_a_test(files)]),
        "hot": [item for item in hot if item[1] >= floor],
    }


def measure(repository, barad):
    files = tracked(repository)
    code, tests = source_files(repository, files)
    texts = {p: graphs.read(repository, p) for p in code + tests}
    lines = {p: text.count("\n") for p, text in texts.items()}
    manifests = [p for p in files if os.path.basename(p) == "Cargo.toml"]
    pages = [p for p in files if PAGE.search(p) and not TEST.search(p)]
    found, places, crates = graphs.dependency_graphs(repository, manifests, code, barad, pages)
    window = commits(repository)
    languages = collections.Counter()
    for path in code:
        languages[os.path.splitext(path)[1]] += lines[path]
    links = graphs.Links(repository, found, places, crates)
    return {
        "commit": git(repository, "rev-parse", "--short", "HEAD").strip(),
        "code_files": len(code),
        "size": size(lines, code, tests),
        "complexity": complexity(repository, code),
        "cycles": graphs.cycles(found),
        "duplication": duplication({p: texts[p] for p in code}),
        "coupling": None if barad is None else graphs.hidden_coupling(code_changes(window, set(code))[0], links),
        "history": history(window, set(code)),
        "code_lines_by_language": languages.most_common(),
    }


def in_cycles(m):
    """All the modules of the graphs, and those caught in a cycle."""
    return sum(n for n, _ in m["cycles"].values()), sum(len(g) for _, groups in m["cycles"].values() for g in groups)


def hidden(m):
    return len({f for group in m["coupling"]["groups"] for f in group})


def structure(m):
    """The notes of S1 to S4."""
    s, c, d = m["size"], m["complexity"], m["duplication"]
    modules, caught = in_cycles(m)
    shares = [scales.share(c[k], c["total"]) for k in ("moderate", "high", "very_high")] if c and c["total"] else None
    return {
        "S1": scales.at_most(scales.share(s["over"], s["lines"]), scales.SIZE),
        "S2": scales.complexity(*shares) if shares else None,
        "S3": scales.population(caught, modules, scales.CYCLES) if modules else None,
        "S4": scales.at_most(scales.share(d["duplicated"], d["lines"]), scales.DUPLICATION) if d["lines"] else None,
    }


def notes(m, hand):
    """The note of each metric, None when it is not measured nor given."""
    h = m["history"]
    n = dict.fromkeys(scales.NAMES) | hand | structure(m)
    n["E1"] = None if m["coupling"] is None else scales.population(hidden(m), m["code_files"], scales.HIDDEN)
    n["E2"] = scales.fixes(scales.share(h["fixes"], h["commits"]))
    following = scales.share(h["with_tests"], h["code_commits"])
    n["V2"] = scales.at_least(following, scales.FOLLOWING_TESTS) if h["code_commits"] else None
    return n


def percent(part, whole):
    return f"{scales.share(part, whole):.1f} %"


def described(m):
    """What each measured metric counted, for its row of the table."""
    s, c, d, h = m["size"], m["complexity"], m["duplication"], m["history"]
    modules, caught = in_cycles(m)
    text = {
        "S1": f"{percent(s['over'], s['lines'])}: {s['over']:,} of {s['lines']:,} lines in files over budget",
        "S2": "NC: lizard is not installed",
        "S3": f"{caught} of {modules} modules ({', '.join(m['cycles']) or 'no graph'})",
        "S4": f"{percent(d['duplicated'], d['lines'])}: {d['duplicated']:,} of {d['lines']:,} significant lines",
        "E1": "NC: no Barad-Dur report (--barad)",
        "E2": f"{percent(h['fixes'], h['commits'])}: {h['fixes']} of {h['commits']} commits",
        "V2": f"{percent(h['with_tests'], h['code_commits'])}: {h['with_tests']} of {h['code_commits']} code commits",
    }
    if c:
        shares = ", ".join(
            f"{k.replace('_', ' ')} {percent(c[k], c['total'])}" for k in ("moderate", "high", "very_high")
        )
        text["S2"] = f"{shares} of {c['total']:,} function lines"
    if m["coupling"] is not None:
        groups = len(m["coupling"]["groups"])
        text["E1"] = f"{hidden(m)} of {m['code_files']} code files in a hidden pair, {groups} group(s)"
    return text


def cell(value, note=True):
    """A note, or a mean as it is shown, with its word; NC when there is none."""
    if value is None:
        return "NC"
    return f"{value} {scales.WORDS[value]}" if note else f"{scales.shown(value)} {scales.word(value)}"


def where_to_act(m):
    """The places that lower the notes of structure and evolution."""
    worst = m["complexity"]["worst"] if m["complexity"] else []
    pairs = m["coupling"]["pairs"][:10] if m["coupling"] else []
    return (
        ("Files over budget", [f"{p} ({n:,})" for n, p in m["size"]["files"][:5]]),
        ("Complex functions", [f"{f} in {p} ({c})" for c, f, p in worst]),
        ("Cycles", [f"{name}: {' '.join(g)}" for name, (_, groups) in m["cycles"].items() for g in groups]),
        ("Duplicated lines", [f"{p} ({n})" for n, p in m["duplication"]["files"]]),
        ("Hidden pairs", [f"{a} and {b} ({c} commits, {p} %)" for c, p, a, b in pairs]),
    )


def where_to_look(m):
    """Lists, never notes: where to act first, and what the notes read by hand need."""
    return where_to_act(m) + (
        ("Hot files, for the mutations of V1", [f"{p} ({n})" for p, n in m["history"]["hot"]]),
        ("Code lines by language, for G1 and G2", [f"{ext} {n:,}" for ext, n in m["code_lines_by_language"]]),
    )


def markdown(m, n):
    text = described(m)
    window = f"At commit {m['commit']}, over the last {m['history']['commits']} commits without merges"
    out = ["## Grid", "", f"{window}; the scales are those of references/grid.md.", ""]
    out += ["| Id | Metric | Note | Measured |", "|---|---|---|---|"]
    for i, name in scales.NAMES.items():
        out.append(f"| {i} | {name} | {cell(n[i])} | {text.get(i, 'read by hand')} |")
    subjects = scales.subjects(n)
    out += ["", "Subjects: " + " · ".join(f"{s} {cell(v, note=False)}" for s, v in subjects.items()) + "."]
    missing = [i for i in scales.BY_HAND if n[i] is None]
    overall = f"NC until {', '.join(missing)} are given with --note" if missing else cell(scales.overall(n), note=False)
    out += [f"Global note: {overall}.", ""]
    out += [f"- {title}: {'; '.join(items) or 'none'}." for title, items in where_to_look(m)]
    return "\n".join(out)


def note(value):
    """A note read by hand, as V1=5."""
    found = re.fullmatch(r"([A-Z]\d)=([1-5])", value)
    if not found or found.group(1) not in scales.BY_HAND:
        raise argparse.ArgumentTypeError(f"{value}: one of {', '.join(scales.BY_HAND)}, then = and 1 to 5")
    return found.group(1), int(found.group(2))


def arguments(argv):
    """The arguments, or None when they are wrong: argparse says why."""
    parser = argparse.ArgumentParser(prog="grid.py", usage=USAGE[len("usage: ") :], add_help=False)
    parser.add_argument("repository")
    parser.add_argument("--barad")
    parser.add_argument("--note", type=note, action="append", default=[])
    parser.add_argument("--json", action="store_true")
    try:
        found = parser.parse_args(argv[1:])
    except SystemExit:
        return None
    return found if os.path.isdir(found.repository) else None


def main(argv):
    a = arguments(argv)
    if a is None:
        print(USAGE)
        return 2
    try:
        barad = None
        if a.barad:
            with open(a.barad, encoding="utf-8") as file:
                barad = json.load(file)
        m = measure(a.repository, barad)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        print(f"cannot run: {error}")
        return 2
    n = notes(m, dict(a.note))
    if a.json:
        print(json.dumps({"measures": m, "notes": n, "global": scales.overall(n)}, ensure_ascii=False, indent=1))
    else:
        print(markdown(m, n))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
