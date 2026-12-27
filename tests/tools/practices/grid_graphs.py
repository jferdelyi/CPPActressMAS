"""The dependency graphs of the grid (S3, E1) and what refutes a pair of files that change together.

The graphs: the top-level modules of each Rust crate and the C and C++ files of each top-level
folder, as module_graph.py reads them; the Python modules, one per name, joined by their imports;
the JavaScript files, joined by the import edges of a Barad-Dur report and, for the scripts a page
loads without import, by the names they read of one another (grid_scripts.py). It reads files only.
"""

import ast
import collections
import itertools
import os
import re
import warnings

import grid_scripts
import module_graph

CPP = re.compile(r"\.(h|hh|hpp|c|cc|cpp|cxx)$")
JAVASCRIPT = re.compile(r"\.[cm]?[jt]sx?$")
# A pair of E1: from 5 shared commits and a coupling of 50 %, the defaults of Code Maat.
SHARED, DEGREE = 5, 50


def read(repository, path):
    with open(os.path.join(repository, path), encoding="utf-8", errors="replace") as file:
        return file.read()


def stem(path):
    return os.path.splitext(os.path.basename(path))[0]


def imported(node):
    """The first name of each module an import statement names."""
    if isinstance(node, ast.Import):
        return [alias.name.split(".")[0] for alias in node.names]
    if isinstance(node, ast.ImportFrom):
        return [node.module.split(".")[0]] if node.module else [alias.name for alias in node.names]
    return []


def parsed(text):
    """The syntax tree of a Python file, or None; a warning of the parser is no finding here."""
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        try:
            return ast.parse(text)
        except SyntaxError:
            return None


def python_graph(repository, python):
    """One node per module name, joined by the imports of its files."""
    edges = {stem(path): set() for path in python}
    for path in python:
        tree = parsed(read(repository, path))
        for node in ast.walk(tree) if tree else ():
            edges[stem(path)].update(name for name in imported(node) if name in edges)
        edges[stem(path)].discard(stem(path))
    return edges, {path: ("python", stem(path)) for path in python}


def crate_name(repository, manifest):
    """The name other crates write in a path: the package's, with _ for -."""
    found = re.search(r'^name\s*=\s*"([^"]+)"', read(repository, manifest), re.MULTILINE)
    return found.group(1).replace("-", "_") if found else os.path.basename(os.path.dirname(manifest))


def rust_graphs(repository, manifests, code):
    """Each crate's graph, the place of its files, and its name."""
    graphs, places, crates = {}, {}, {}
    for manifest in manifests:
        crate = os.path.dirname(manifest)
        if not os.path.isdir(os.path.join(repository, crate, "src")):
            continue
        name = "rust " + (crate or ".")
        graphs[name] = module_graph.rust_edges(os.path.join(repository, crate, "src"))
        crates[name] = crate_name(repository, manifest)
        prefix = os.path.join(crate, "src") + "/"
        rust = [f for f in code if f.startswith(prefix) and f.endswith(".rs")]
        places.update({f: (name, stem(f[len(prefix) :].split("/")[0])) for f in rust})
    return graphs, places, crates


def cpp_graph(repository, code):
    files = [f for f in code if CPP.search(f) and "/" in f]
    roots = sorted({f.split("/")[0] for f in files})
    edges = module_graph.cpp_edges([os.path.join(repository, root) for root in roots]) if roots else {}
    return edges, {f: ("cpp", os.path.splitext(f.split("/", 1)[1])[0]) for f in files}


def page_links(repository, scripts, pages):
    """The links of the scripts loaded by a page, which share one scope without import."""
    texts = {f: read(repository, f) for f in scripts} if pages else {}
    return grid_scripts.edges({page: read(repository, page) for page in pages}, texts)


def javascript_graph(repository, code, pages, barad):
    edges = {f: set() for f in code if JAVASCRIPT.search(f)}
    for script, others in page_links(repository, edges, pages).items():
        edges[script] |= others
    for edge in barad.get("import_edges", []):
        if edge["from"] in edges and edge["to"] in edges:
            edges[edge["from"]].add(edge["to"])
    return edges, {f: ("javascript", f) for f in edges}


def dependency_graphs(repository, manifests, code, barad, pages=()):
    """Every graph by name, the place (graph, node) of each code file, and the crates' names.

    JavaScript only with a Barad-Dur report: without its edges, its files would be counted as
    modules that no cycle can catch.
    """
    graphs, places, crates = rust_graphs(repository, manifests, code)
    parts = {
        "cpp": cpp_graph(repository, code),
        "python": python_graph(repository, [f for f in code if f.endswith(".py")]),
    }
    if barad is not None:
        parts["javascript"] = javascript_graph(repository, code, pages, barad)
    for name, (edges, where) in parts.items():
        if edges:
            graphs[name] = edges
            places.update(where)
    return graphs, places, crates


def cycles(graphs):
    """For each graph: its number of modules, and the groups caught in a cycle."""
    return {name: (len(edges), module_graph.cycles(edges)) for name, edges in graphs.items()}


def closure(edges):
    """What each node reaches."""
    reached = {}
    for start in edges:
        seen, todo = set(), [start]
        while todo:
            for following in edges.get(todo.pop(), ()):
                if following not in seen:
                    seen.add(following)
                    todo.append(following)
        reached[start] = seen
    return reached


class Links:
    """What refutes a pair of E1: a visible link between the two files."""

    def __init__(self, repository, graphs, places, crates):
        self.repository, self.places, self.crates = repository, places, crates
        self.direct = {name: dict(edges) for name, edges in graphs.items()}
        for name in crates:
            # The root of a crate declares every module with `mod`, and calls them without `crate::`.
            edges = self.direct[name]
            for root in {"main", "lib"} & set(edges):
                edges[root] = set(edges[root]) | (set(edges) - {root})
        self.reached = {name: closure(edges) for name, edges in self.direct.items()}

    def joined(self, a, b):
        """The same stem, or a dependency between the two places."""
        pa, pb = self.places.get(a), self.places.get(b)
        if stem(a).lower() == stem(b).lower():
            return True
        if not pa or not pb:
            return False
        return self.within(pa[0], pa[1], pb[1]) if pa[0] == pb[0] else self.across(a, b, pa, pb)

    def within(self, graph, x, y):
        """The same node, a path either way, or a module both depend on directly."""
        reached, direct = self.reached[graph], self.direct[graph]
        if x == y or y in reached.get(x, ()) or x in reached.get(y, ()):
            return True
        return bool(set(direct.get(x, ())) & set(direct.get(y, ())))

    def across(self, a, b, pa, pb):
        """Between two crates: a file that names `other_crate::module`, or the crate for its lib."""
        if pa[0] not in self.crates or pb[0] not in self.crates:
            return False
        for path, (graph, module) in ((a, pb), (b, pa)):
            text, name = read(self.repository, path), self.crates[graph]
            if f"{name}::{module}" in text or (module == "lib" and f"{name}::" in text):
                return True
        return False


def coupled(changed):
    """The pairs of files that change together: (shared commits, coupling in %, a, b).

    `changed` is the code files of each commit; the coupling is Barad-Dur's, the shared commits over
    those of the file that changes least.
    """
    alone = collections.Counter(f for files in changed for f in set(files))
    together = collections.Counter(pair for files in changed for pair in itertools.combinations(sorted(set(files)), 2))
    pairs = ((shared, 100 * shared / min(alone[a], alone[b]), a, b) for (a, b), shared in together.items())
    return [(shared, round(degree), a, b) for shared, degree, a, b in pairs if shared >= SHARED and degree >= DEGREE]


def grouped(pairs):
    """Pairs that share a file form one group: one rule or one contract held in several places."""
    parent = {}

    def root(x):
        while parent.setdefault(x, x) != x:
            x = parent[x]
        return x

    for _, _, a, b in pairs:
        parent[root(a)] = root(b)
    groups = collections.defaultdict(set)
    for _, _, a, b in pairs:
        groups[root(a)].update((a, b))
    return sorted((sorted(group) for group in groups.values()), key=lambda group: (-len(group), group))


def hidden_coupling(changed, links):
    """The pairs of code files that change together with no visible link, and their groups."""
    pairs = [pair for pair in coupled(changed) if not links.joined(pair[2], pair[3])]
    return {"pairs": sorted(pairs, reverse=True), "groups": grouped(pairs)}
