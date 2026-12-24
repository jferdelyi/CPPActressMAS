#!/usr/bin/env python3
# check_metrics.py - the ratchet of the repository: tests/metrics.txt holds the figures of today, in both directions. A
# source file stays under its ceiling, a test file under its own, no cycle appears between the modules of a graph, nor
# grows, and no more lines of the sources are repeated; a figure that is not good yet never fails, as long as it does not get worse. A figure that got better
# fails too until the metrics file is brought down with it: a ceiling above the file, an admitted cycle no longer whole,
# a file of the metrics gone. The files read are those git tracks or would track (a new file not added yet, not an
# ignored one); outside a git checkout, every file under the root but the build folders and the third parties.
# Usage: python3 -I check_metrics.py <source folder> [metrics file]
import collections, os, re, subprocess, sys

CODE = ('.c', '.cpp', '.h', '.hpp', '.rs')
# A block of BLOCK lines that carry logic, found again elsewhere, is a repetition: neither a blank line, a comment, an
# import nor closing punctuation alone counts
BLOCK = 6
IMPORT = re.compile(r'^(use |#\s*include|using |extern crate |mod \w+;$)')
CLOSING = re.compile(r'^[\s{}()\[\];,]*$')
SKIPPED = ('ThirdParty', 'build', 'target', '_deps', '.git')

def tracked_files(root):
    """The code files of the repository, relative to its root, with / as separator."""
    try:
        out = subprocess.run(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'], cwd=root,
                             capture_output=True, check=True).stdout
        files = [f for f in out.decode('utf-8').split('\0') if f and os.path.isfile(os.path.join(root, f))]
    except (OSError, subprocess.CalledProcessError):
        files = []
        for folder, dirs, names in os.walk(root):
            dirs[:] = [d for d in dirs if d not in SKIPPED and not d.startswith('cmake-build-')]
            files += [os.path.relpath(os.path.join(folder, n), root).replace(os.sep, '/') for n in names]
    return sorted(set(f for f in files if f.endswith(CODE) and not f.startswith('ThirdParty/')))

def is_test(path):
    return 'tests' in path.split('/')[:-1]

def count_lines(root, path):
    with open(os.path.join(root, path), 'rb') as f:
        return f.read().count(b'\n')

def cpp_graph(root, files, folders):
    """One node per header and source of the same name (CPPActressMAS/Agent for Agent.h and Agent.cpp), an edge per
    include of another node."""
    nodes = {}
    for path in files:
        for folder in folders:
            if path.startswith(folder + '/') and not path.endswith('.rs'):
                nodes.setdefault(os.path.splitext(path[len(folder) + 1:])[0], []).append(path)
    edges = {node: set() for node in nodes}
    include = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)
    for node, paths in nodes.items():
        for path in paths:
            with open(os.path.join(root, path), encoding='utf-8', errors='replace') as f:
                for name in include.findall(f.read()):
                    for target in (os.path.splitext(name)[0],
                                   os.path.normpath(os.path.join(os.path.dirname(node), os.path.splitext(name)[0]))):
                        if target in nodes and target != node:
                            edges[node].add(target)
    return edges

def rust_graph(root, files, folder):
    """One node per module at the top of a crate (src/model.rs, src/model/*.rs), an edge per path crate::<module>."""
    modules = {}
    for path in files:
        if path.startswith(folder + '/') and path.endswith('.rs'):
            first = path[len(folder) + 1:].split('/')[0]
            modules.setdefault(first[:-3] if first.endswith('.rs') else first, []).append(path)
    edges = {module: set() for module in modules}
    single = re.compile(r'\bcrate::([a-z_][a-z0-9_]*)')
    grouped = re.compile(r'\bcrate::\{([^}]*)\}')
    for module, paths in modules.items():
        for path in paths:
            with open(os.path.join(root, path), encoding='utf-8', errors='replace') as f:
                text = f.read()
            names = set(single.findall(text))
            for group in grouped.findall(text):
                names |= {part.strip().split('::')[0] for part in group.split(',') if part.strip()}
            edges[module] |= {name for name in names if name in modules and name != module}
    return edges

def cycles(edges):
    """The groups of more than one node that reach each other (Tarjan), each sorted."""
    index, low, stack, on_stack, found, counter = {}, {}, [], set(), [], [0]
    def visit(node):
        index[node] = low[node] = counter[0]
        counter[0] += 1
        stack.append(node)
        on_stack.add(node)
        for target in sorted(edges[node]):
            if target not in index:
                visit(target)
                low[node] = min(low[node], low[target])
            elif target in on_stack:
                low[node] = min(low[node], index[target])
        if low[node] == index[node]:
            group = []
            while True:
                top = stack.pop()
                on_stack.discard(top)
                group.append(top)
                if top == node:
                    break
            if len(group) > 1:
                found.append(sorted(group))
    sys.setrecursionlimit(10000)
    for node in sorted(edges):
        if node not in index:
            visit(node)
    return sorted(found)

def significant(root, path):
    """The lines of a file that carry logic, their spaces made one."""
    with open(os.path.join(root, path), encoding='utf-8', errors='replace') as f:
        lines = [' '.join(line.split()) for line in f]
    return [line for line in lines
            if not (CLOSING.match(line) or IMPORT.match(line) or line.startswith(('//', '/*', '*')))]

def repeated(root, files):
    """The count of the lines in a block found again, in another file or further in the same one, by file."""
    places = collections.defaultdict(list)
    for path in files:
        lines = significant(root, path)
        for start in range(len(lines) - BLOCK + 1):
            places[tuple(lines[start:start + BLOCK])].append((path, start))
    covered = collections.defaultdict(set)
    for found in places.values():
        # A block that overlaps itself (six equal lines and one more) is one place, not two
        if any(path != found[0][0] or start - found[0][1] >= BLOCK for path, start in found):
            for path, start in found:
                covered[path].update(range(start, start + BLOCK))
    return {path: len(lines) for path, lines in covered.items()}

def main():
    if len(sys.argv) not in (2, 3):
        sys.exit('usage: python3 -I check_metrics.py <source folder> [metrics file]')
    root = os.path.abspath(sys.argv[1])
    metrics = sys.argv[2] if len(sys.argv) == 3 else os.path.join(root, 'tests', 'metrics.txt')
    limits, ceilings, graphs, admitted, repetition = {}, {}, [], {}, None
    with open(metrics, encoding='utf-8') as f:
        for number, line in enumerate(f, 1):
            words = line.split('#')[0].split()
            if not words:
                continue
            if words[0] == 'limit' and len(words) == 3:
                limits[words[1]] = int(words[2])
            elif words[0] == 'file' and len(words) == 3:
                ceilings[words[1]] = int(words[2])
            elif words[0] == 'repeated' and len(words) == 2:
                repetition = int(words[1])
            elif words[0] == 'graph' and len(words) >= 3 and words[1] in ('cpp', 'rust'):
                graphs.append((words[1], words[2:]))
            elif words[0] == 'cycle' and len(words) >= 4:
                admitted.setdefault(words[1], {}).setdefault(words[2], set()).update(words[3:])
            else:
                sys.exit(f'{metrics}:{number}: not understood: {line.strip()}')
    files = tracked_files(root)
    failures = []

    for path in files:
        kind = 'test' if is_test(path) else 'source'
        lines = count_lines(root, path)
        ceiling = ceilings.get(path, limits[kind])
        if lines > ceiling:
            failures.append(f'{path}: {lines} lines, its ceiling is {ceiling} ({kind})')
        elif path in ceilings and lines < ceiling:
            failures.append(f'{path}: {lines} lines, its ceiling of {ceiling} must come down to {lines}')
    for path in ceilings:
        if path not in files:
            failures.append(f'{path}: in the metrics, not in the repository: its line must go')

    for kind, folders in graphs:
        name = ' '.join(folders)
        if kind == 'cpp':
            groups = cycles(cpp_graph(root, files, folders))
        else:
            groups = cycles(rust_graph(root, files, folders[0]))
        allowed = list(admitted.get(folders[0], {}).values())
        for group in groups:
            if not any(set(group) <= cycle for cycle in allowed):
                failures.append(f'{kind} {name}: a cycle of {len(group)} modules not admitted: {" ".join(group)}')
        for cycle in allowed:
            if not any(set(group) == cycle for group in groups):
                failures.append(f'{kind} {name}: the admitted cycle {" ".join(sorted(cycle))} is no longer whole, it'
                                ' must come down to the cycles of today')
        print(f'{kind} {name}: {len(groups)} cycles' + ''.join(f', {len(g)} modules' for g in groups))

    if repetition is not None:
        by_file = repeated(root, [path for path in files if not is_test(path)])
        lines = sum(by_file.values())
        most = ', '.join(f'{path} ({by_file[path]})' for path in sorted(by_file, key=lambda p: (-by_file[p], p))[:5])
        print(f'repeated lines: {lines}' + (f', most in {most}' if most else ''))
        if lines > repetition:
            failures.append(f'{lines} lines of the sources are repeated, their ceiling is {repetition}')
        elif lines < repetition:
            failures.append(f'{lines} lines of the sources are repeated, their ceiling of {repetition} must come down')

    for failure in failures:
        print(f'FAIL {failure}')
    print(f'metrics: {"wrong" if failures else "right"}, {len(files)} code files read')
    return 1 if failures else 0

if __name__ == '__main__':
    sys.exit(main())
