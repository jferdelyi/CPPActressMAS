#!/usr/bin/env python3
# check_snippets.py - what the pages show in C++ compiles. Every block ```cpp of the pages goes into one file, each in a
# function of an agent that has an environment at hand (so a block needs no more than what its reader knows), and the
# compiler reads that file; it names the page and the line of what it refuses. A block with a main() is a whole program,
# taken as it is.
# Usage: python3 -I check_snippets.py <source folder> <compiler> [include folder...]
import os, re, subprocess, sys, tempfile

LEFT_OUT = ('ThirdParty', 'build', 'node_modules', 'target')
BLOCK = re.compile(r'^``` ?cpp\n(.*?)^```', re.S | re.M)
HEAD = '''#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/Grid.h>
#include <CPPActressMAS/Plane.h>
'''
# What a block may use without declaring it
AROUND = '''namespace snippet_%d {
struct View {};
struct Ground {};
struct Snippet : cam::Agent {
void show_it(cam::Environment& environment, cam::Environment& l_environment, const cam::AgentId& id, const std::string& l_token) {
using namespace cam;
{
#line %d "%s"
%s}
}
};
}
'''
PROGRAM = '''namespace snippet_%d {
#line %d "%s"
%s}
'''

def pages(root):
    for folder, folders, files in os.walk(root):
        folders[:] = sorted(f for f in folders if not f.startswith('.') and f not in LEFT_OUT
                            and os.path.join(folder, f) != os.path.join(root, 'docs', 'port'))
        yield from (os.path.join(folder, f) for f in sorted(files) if f.endswith('.md'))

def read_blocks(root):
    """The blocks of the pages: (page, line, code)."""
    blocks = []
    for page in pages(root):
        with open(page, encoding='utf-8') as f:
            text = f.read()
        blocks += [(os.path.relpath(page, root), text.count('\n', 0, m.start(1)) + 1, m.group(1))
                   for m in BLOCK.finditer(text)]
    return blocks

def write_file(blocks):
    """One file of all the blocks: their #include first, then each one apart."""
    includes, bodies = [], []
    for number, (page, line, code) in enumerate(blocks):
        includes += re.findall(r'^#include .*$', code, re.M)
        code = re.sub(r'^#include .*$', '', code, flags=re.M)
        is_program = re.search(r'^int main\(', code, re.M)
        code = re.sub(r'^int main\(', 'int run_program(', code, flags=re.M)
        bodies.append((PROGRAM if is_program else AROUND) % (number, line, page, code))
    return HEAD + '\n'.join(dict.fromkeys(includes)) + '\n' + ''.join(bodies)

def main(arguments):
    if len(arguments) < 2:
        print('usage: python3 -I check_snippets.py <source folder> <compiler> [include folder...]')
        return 2
    root, compiler, includes = os.path.abspath(arguments[0]), arguments[1], arguments[2:]
    blocks = read_blocks(root)
    if not blocks:  # the witness: pages that were not read hold nothing wrong
        print('FAIL no block of C++ read in the pages')
        return 1
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'snippets.cpp')
        with open(path, 'w', encoding='utf-8') as f:
            f.write(write_file(blocks))
        done = subprocess.run([compiler, '-std=c++20', '-fsyntax-only', *('-I' + i for i in includes), path],
                              capture_output=True, text=True, encoding='utf-8')
    # An error inside a header of the standard library is told with the notes that lead to the page
    lines = [f'FAIL {line}' for line in done.stderr.splitlines()
             if 'error:' in line or ('note:' in line or 'required from' in line) and '.md:' in line]
    if done.returncode != 0 and not lines:
        lines.append(f'FAIL the compiler stopped with {done.returncode}: {done.stderr[-500:]}')
    print('\n'.join(lines + [f'snippets: {len(blocks)} blocks read, {"wrong" if lines else "all compile"}']))
    return 1 if lines else 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
