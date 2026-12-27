#!/usr/bin/env python3
"""Dependency graph of a Rust crate or of C and C++ sources, read from the code itself.

Usage:
  python3 -I module_graph.py rust <crate>/src [--json]
  python3 -I module_graph.py cpp <root> [<root> ...] [--json]

rust: every top-level module of the folder is a node: a file `<module>.rs`, and a folder
`<module>/` that has its `mod.rs` or sits beside `<module>.rs`, with every `.rs` file under it.
A -> B when A names `crate::B`. A trailing `#[cfg(test)] mod tests` block of each file is dropped
first.

cpp: every header and source file under the roots is read, and a header and its source of the
same path inside their roots (`include/x/Agent.h`, `src/x/Agent.cpp`) are one node. A -> B when
A includes a file of B, by `#include "..."` or `#include <...>`; an include that matches no file
under the roots (the standard library, a third party) is left out. The extension counts:
`#include <random>` is not `usages/random.cpp`.

In both, a comment names nothing: a line that starts with `//`, doc comments included, or a
`/* */` block that starts its line. A comment after code on its line is still read.

It prints the number of nodes and edges, each group of nodes caught in a cycle (strongly
connected components of more than one node), the nodes most depended on, and those that depend
on the most others, ties ordered by name, so that two runs give the same report. It reads files
only and writes nothing.

Limits, to say with the result. rust: a module inside a folder is part of its top-level module,
never a node of its own; `use super::` paths are not followed, and a test module that is not at
the end of its file is counted. cpp: an include is matched by the end of its path, so two files of the same name in
different folders can be confused; macros and conditional includes are read as if always on.
"""

import collections
import json
import os
import re
import sys

CPP_EXTENSIONS = (".h", ".hh", ".hpp", ".hxx", ".c", ".cc", ".cpp", ".cxx")
MODULE = re.compile(r"[a-z_][a-z0-9_]*")
BLOCK_COMMENT = re.compile(r"^[ \t]*/\*.*?\*/", re.MULTILINE | re.DOTALL)
LINE_COMMENT = re.compile(r"^[ \t]*//.*$", re.MULTILINE)


def without_comments(text):
    """The text without the comments that start their line: the /* */ blocks, then the // lines."""
    return LINE_COMMENT.sub("", BLOCK_COMMENT.sub("", text))


def rust_modules(src):
    """The top-level modules of a crate, each with its files, in a stable order."""
    names = sorted(os.listdir(src))
    modules = {
        name[:-3]: [os.path.join(src, name)]
        for name in names
        if name.endswith(".rs") and os.path.isfile(os.path.join(src, name))
    }
    for name in names:
        folder = os.path.join(src, name)
        if (
            MODULE.fullmatch(name)
            and os.path.isdir(folder)
            and (name in modules or os.path.isfile(os.path.join(folder, "mod.rs")))
        ):
            for root, folders, files in os.walk(folder):
                folders.sort()
                modules.setdefault(name, []).extend(
                    os.path.join(root, file) for file in sorted(files) if file.endswith(".rs")
                )
    return modules


def rust_edges(src):
    modules = rust_modules(src)
    edges = {module: set() for module in modules}
    for module in sorted(modules):
        for path in modules[module]:
            with open(path, encoding="utf-8") as file:
                text = file.read()
            tests = re.search(r"\n#\[cfg\(test\)\]\s*\nmod tests\b", text)
            if tests:
                text = text[: tests.start()]
            for target in set(re.findall(r"crate::([a-z_][a-z0-9_]*)", without_comments(text))):
                if target in modules and target != module and target != "main":
                    edges[module].add(target)
    return edges


def cpp_edges(roots):
    files = {}
    for root in roots:
        for folder, _, names in os.walk(root):
            for name in names:
                if name.endswith(CPP_EXTENSIONS):
                    path = os.path.join(folder, name)
                    node = os.path.splitext(os.path.relpath(path, root))[0].replace(os.sep, "/")
                    files.setdefault(node, []).append(path)
    edges = {node: set() for node in files}
    include = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)
    for node, paths in files.items():
        for path in paths:
            with open(path, encoding="utf-8", errors="replace") as file:
                text = file.read()
            for target in include.findall(without_comments(text)):
                matches = [other for other in files if any(name.endswith("/" + target) for name in files[other])]
                if len(matches) > 1:
                    same = [other for other in matches if other.rsplit("/", 1)[0] == node.rsplit("/", 1)[0]]
                    matches = same or matches
                for other in matches[:1]:
                    if other != node:
                        edges[node].add(other)
    return edges


def cycles(edges):
    """Strongly connected components (Tarjan), iterative so a deep graph cannot overflow."""
    index, low, on_stack, stack, groups = {}, {}, set(), [], []
    counter = 0
    for root in sorted(edges):
        if root in index:
            continue
        work = [(root, iter(sorted(edges[root])))]
        index[root] = low[root] = counter
        counter += 1
        stack.append(root)
        on_stack.add(root)
        while work:
            node, children = work[-1]
            child = next(children, None)
            if child is None:
                work.pop()
                if work:
                    parent = work[-1][0]
                    low[parent] = min(low[parent], low[node])
                if low[node] == index[node]:
                    group = []
                    while True:
                        member = stack.pop()
                        on_stack.discard(member)
                        group.append(member)
                        if member == node:
                            break
                    groups.append(sorted(group))
            elif child not in index:
                index[child] = low[child] = counter
                counter += 1
                stack.append(child)
                on_stack.add(child)
                work.append((child, iter(sorted(edges[child]))))
            elif child in on_stack:
                low[node] = min(low[node], index[child])
    return [group for group in groups if len(group) > 1]


def main():
    args = [arg for arg in sys.argv[1:] if arg != "--json"]
    if len(args) < 2 or args[0] not in ("rust", "cpp") or not all(os.path.isdir(a) for a in args[1:]):
        print("usage: python3 -I module_graph.py rust <crate>/src [--json]")
        print("       python3 -I module_graph.py cpp <root> [<root> ...] [--json]")
        return 2
    edges = rust_edges(args[1]) if args[0] == "rust" else cpp_edges(args[1:])
    fan_in = collections.Counter(target for targets in edges.values() for target in targets)
    report = {
        "nodes": len(edges),
        "edges": sum(len(targets) for targets in edges.values()),
        "cycles": cycles(edges),
        "most_depended_on": sorted(fan_in.items(), key=lambda item: (-item[1], item[0]))[:8],
        "depending_on_most": sorted(((len(t), n) for n, t in edges.items()), key=lambda item: (-item[0], item[1]))[:8],
    }
    if "--json" in sys.argv:
        report["graph"] = {node: sorted(targets) for node, targets in sorted(edges.items())}
        print(json.dumps(report, indent=1))
        return 0
    print(f"nodes {report['nodes']}, edges {report['edges']}")
    print(f"groups in a cycle: {len(report['cycles'])}")
    for group in report["cycles"]:
        print(f"  {len(group)} nodes: {' '.join(group)}")
    print("most depended on: " + ", ".join(f"{n} {c}" for n, c in report["most_depended_on"]))
    print("depending on most: " + ", ".join(f"{n} {c}" for c, n in report["depending_on_most"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
