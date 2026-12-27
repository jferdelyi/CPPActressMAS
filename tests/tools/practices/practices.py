#!/usr/bin/env python3
"""The practices of repo-hygiene that a script can check, on the commits and the files of a repository.

Usage: python3 -I practices.py <repository> <practices.toml>
       python3 -I practices.py <repository> <practices.toml> --message <file>

The first form reads the tree and every commit after the one the file names, merges apart. The second
reads the commit being made, its message in <file> and its changes in the index, for a commit-msg hook.

The file, in TOML (Python 3.11 or later reads it):

  since = "28fc0e6"               # the commits after this one are held to the practices
  prefixes = ["FCT", "FIX"]       # what a subject may start with, between brackets
  mutations = "tests/mutations.toml"   # optional: the list of mutations
  unseeded = ['Draws::fresh\\(']   # optional: draws without a seed of this repository, as patterns

On a commit:
  prefix     its subject starts with one of the prefixes (practice 20);
  test       a [FIX], [BUG] or [FCT] that changes code changes a test too (practice 6);
  mutation   a [FIX] or [BUG] that changes code changes the list of mutations too (practice 7);
  weakened   it takes away no test, and skips none (practice 13).
On the tree:
  seed       no test draws at random without a seed (practice 10);
  focus      no test runs alone and leaves the others out (practice 13);
  pins       each action of a workflow is pinned by its commit, and permissions are declared (practice 16).

An exception is said in the message, with its reason, on a line of its own: "No-test: <reason>",
"No-mutation: <reason>", "Tests-removed: <reason>". On a line that draws without a seed, a comment that
says "unseeded: <reason>".

What it does not see: a test that proves nothing, a mutation unrelated to the fix, a rule that lacks its
test. Code and tests are told apart as grid.py tells them, so a Rust test written in the file of its code
is not one. It reads files and git only and writes nothing. One line per check, PASS, FAIL or NOT RUN,
then the verdict. Exit 0 when every check that ran passed, 1 otherwise, 2 when it cannot run.
"""

import os
import re
import subprocess
import sys
import tomllib

# The modules beside it are imported without leaving their bytecode there: nothing is written into
# the folder of the script.
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import grid
import grid_graphs

USAGE = "usage: python3 -I practices.py <repository> <practices.toml> [--message <file>]"
KEYS = {"since": str, "prefixes": list, "mutations": str, "unseeded": list}
REASON = 10
CASE = re.compile(
    r"^\s*(def test_\w*\(|async def test_\w*\(|#\[(\w+::)?test\b|TEST(_CASE|_F|_P)?\w*\(|(test|it)(\.\w+)*\(|func Test\w+\()"
)
SKIPPED = re.compile(
    r"^\s*(#\[ignore\b|@(unittest|pytest\.mark)\.skip\b(?!If|Unless)|(test|it|describe)\.(skip|todo)\(|x(it|describe|test)\()"
    r"|^\s*TEST\w*\(.*(doctest::skip\((true)?\)|\bDISABLED_\w+)"
)
FOCUSED = re.compile(r"^\s*((test|it|describe)\.only|f(it|describe))\(")
UNSEEDED = re.compile(
    r"\brandom\.(random|randint|choice|choices|shuffle|sample|uniform)\(|\brandom\.Random\(\)|\bdefault_rng\(\)"
    r"|\bthread_rng\(\)|\brand::(rng|random)\b|\bfrom_(entropy|os_rng)\(|\brandom_device\b|\bMath\.random\(\)"
)
QUOTED = re.compile(r'"(\\.|[^"\\])*"')
WORKFLOW = re.compile(r"^\.github/workflows/[^/]+\.ya?ml$")
USES = re.compile(r"^\s*(?:-\s*)?uses:\s*[\"']?([^\s\"'#]+)")
PINNED = re.compile(r"^\./|@[0-9a-f]{40}$|@sha256:[0-9a-f]{64}$")


def load(path):
    with open(path, "rb") as file:
        settings = tomllib.load(file)
    unknown = sorted(set(settings) - set(KEYS))
    if unknown:
        raise ValueError(f"unknown {', '.join(unknown)}")
    for key, kind in KEYS.items():
        if key in settings and not isinstance(settings[key], kind):
            raise ValueError(f"{key} is not a {'list' if kind is list else 'text'}")
    if not settings.get("since") or not settings.get("prefixes"):
        raise ValueError("since and prefixes are needed")
    return settings


def is_code(path):
    return bool(grid.SOURCE.search(path)) and not any(r.search(path) for r in (grid.TEST, grid.DATA, grid.OTHERS))


def excused(message, name):
    """Whether the message says this exception, with a reason of some length."""
    found = re.search(rf"^{name}:[ \t]*(.+)$", message, re.MULTILINE | re.IGNORECASE)
    return bool(found) and len(found.group(1).strip()) >= REASON


def weakened(patch):
    """The tests a patch takes away, and those it skips, each net of what it adds."""
    count = {("-", "case"): 0, ("+", "case"): 0, ("-", "skip"): 0, ("+", "skip"): 0}
    tested = False
    for line in patch.split("\n"):
        if line.startswith("diff --git "):
            tested = bool(grid.TEST.search(line.rsplit(" b/", 1)[-1]))
        elif tested and line[:1] in ("+", "-") and not line.startswith(("+++ ", "--- ")):
            count[line[0], "case"] += bool(CASE.search(line[1:]))
            count[line[0], "skip"] += bool(SKIPPED.search(line[1:]))
    return count["-", "case"] - count["+", "case"], count["+", "skip"] - count["-", "skip"]


def judge(message, files, patch, settings):
    """What a commit lacks, one text each."""
    subject = message.split("\n", 1)[0]
    kind = re.match(r"\[([A-Z]+)\] \S", subject)
    prefix = kind.group(1) if kind else None
    lacks = []
    if prefix not in settings["prefixes"]:
        lacks.append(f"prefix: its subject starts with none of {', '.join(settings['prefixes'])}")
    fix, code = prefix in ("FIX", "BUG"), any(map(is_code, files))
    if code and (fix or prefix == "FCT") and not grid.changes_a_test(files) and not excused(message, "No-test"):
        lacks.append("test: it changes code and no test (No-test: <reason>)")
    mutations = settings.get("mutations")
    if code and fix and mutations and mutations not in files and not excused(message, "No-mutation"):
        lacks.append(f"mutation: it fixes code and {mutations} does not change (No-mutation: <reason>)")
    removed, skipped = weakened(patch)
    if (removed > 0 or skipped > 0) and not excused(message, "Tests-removed"):
        lacks.append(f"weakened: {max(removed, 0)} test(s) fewer, {max(skipped, 0)} skipped (Tests-removed: <reason>)")
    return lacks


def committed(repository, commit):
    """The message, the files and the patch of a commit."""
    message = grid.git(repository, "show", "-s", "--format=%B", commit)
    files = grid.git(repository, "show", "--name-only", "--no-renames", "--format=", "-z", commit).split("\0")
    return message, [f for f in files if f], grid.git(repository, "show", "--no-ext-diff", "--format=", "-U0", commit)


def check_commits(repository, settings):
    """The verdict on the commits after since: NOT RUN when the clone does not hold it."""
    since = settings["since"]
    known = ("merge-base", "--is-ancestor", since, "HEAD")
    try:
        grid.git(repository, *known)
    except subprocess.CalledProcessError:
        if grid.git(repository, "rev-parse", "--is-shallow-repository").strip() == "true":
            return [("NOT RUN", f"commits: {since} is not in this shallow clone")]
        return [("FAIL", f"commits: {since} is not before HEAD")]
    names = grid.git(repository, "rev-list", "--no-merges", "--reverse", f"{since}..HEAD").split()
    results = [
        ("FAIL", f"commit {name[:7]} {lack}")
        for name in names
        for lack in judge(*committed(repository, name), settings)
    ]
    return results or [("PASS", f"commits: {len(names)} after {since[:7]}")]


def check_message(repository, settings, path):
    """The verdict on the commit being made: git writes its message in a file before the hook runs."""
    with open(path, encoding="utf-8") as file:
        message = "".join(line for line in file if not line.startswith("#")).strip()
    files = [f for f in git_index(repository, "--name-only", "--no-renames", "-z").split("\0") if f]
    if message.startswith("Merge "):
        return [("PASS", "commit: a merge")]
    lacks = judge(message, files, git_index(repository, "-U0", "--no-ext-diff"), settings)
    return [("FAIL", f"commit {lack}") for lack in lacks] or [("PASS", f"commit: {len(files)} file(s)")]


def git_index(repository, *args):
    """A diff of the index git is committing: with -a or a path, the hook's GIT_INDEX_FILE names another."""
    command = ["git", "-c", "core.quotePath=false", "diff", "--cached", *args]
    return subprocess.run(command, cwd=repository, check=True, capture_output=True, text=True, timeout=120).stdout


def places(repository, files, pattern, reason=None):
    """The lines that match outside a text between quotes, file:line, those that give their reason apart."""
    return [
        f"{path}:{number}"
        for path in files
        for number, line in enumerate(grid_graphs.read(repository, path).split("\n"), 1)
        if pattern.search(QUOTED.sub('""', line))
        and not (reason and re.search(rf"{reason}:\s*\S.{{{REASON - 1},}}", line))
    ]


def verdict(name, read, kind, found):
    if not read:
        return "NOT RUN", f"{name}: no {kind} read"
    if found:
        return "FAIL", f"{name}: {len(found)} in {' '.join(found[:5])}"
    return "PASS", f"{name}: 0 in {read} {kind}(s)"


def loose(repository, workflows):
    """The actions not pinned by a commit, and the workflows that declare no permissions."""
    found = []
    for path in workflows:
        lines = grid_graphs.read(repository, path).split("\n")
        actions = [(number, USES.match(line)) for number, line in enumerate(lines, 1)]
        found += [f"{path}:{number}" for number, use in actions if use and not PINNED.search(use.group(1))]
        if not any(re.match(r"\s*permissions:", line) for line in lines):
            found.append(f"{path} (no permissions)")
    return found


def check_tree(repository, settings):
    files = grid.tracked(repository)
    tests = grid.source_files(repository, files)[1]
    workflows = [path for path in files if WORKFLOW.match(path)]
    unseeded = re.compile("|".join([UNSEEDED.pattern, *settings.get("unseeded", [])]))
    return [
        verdict("seed", len(tests), "test file", places(repository, tests, unseeded, "unseeded")),
        verdict("focus", len(tests), "test file", places(repository, tests, FOCUSED)),
        verdict("pins", len(workflows), "workflow", loose(repository, workflows)),
    ]


def main(argv):
    if len(argv) not in (3, 5) or (len(argv) == 5 and argv[3] != "--message"):
        print(USAGE)
        return 2
    repository, path = argv[1:3]
    try:
        settings = load(path)
        if len(argv) == 5:
            results = check_message(repository, settings, argv[4])
        else:
            results = check_commits(repository, settings) + check_tree(repository, settings)
    except (OSError, ValueError, re.error, subprocess.SubprocessError) as error:
        print(f"cannot run: {error}")
        return 2
    for state, text in results:
        print(f"{state:<8} {text}")
    failed = any(state == "FAIL" for state, _ in results)
    print(f"verdict  {'FAIL' if failed else 'PASS'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
