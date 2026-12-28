#!/usr/bin/env python3
# check_snippets_test.py - the check of the blocks of C++ on small pages: which blocks it reads, where it says an error
# is, and that pages without a block do not pass. The compiler is played by a small program.
# Usage: python3 -I check_snippets_test.py
import contextlib, importlib.util, io, os, sys, tempfile, unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'check_snippets.py')
sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location('check_snippets', SCRIPT)
check_snippets = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(check_snippets)

PAGE = '# A page\n\n``` cpp\nstop();\n```\n\n``` bash\nls\n```\n\n```cpp\n#include <map>\nint main() {}\n```\n'

class Snippets(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = folder.name

    def write(self, path, text):
        path = os.path.join(self.root, path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
        return path

    def compiler(self, body):
        path = self.write('tool/compiler', f'#!/bin/sh\n{body}\n')
        os.chmod(path, 0o755)
        return path

    def run_check(self, body):
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            code = check_snippets.main([self.root, self.compiler(body)])
        return code, printed.getvalue()

    def test_the_blocks_of_cpp_are_read_with_their_line(self):
        self.write('docs/A.md', PAGE)
        self.write('build/B.md', PAGE)
        self.write('docs/port/C.md', PAGE)
        self.assertEqual(check_snippets.read_blocks(self.root),
                         [('docs/A.md', 4, 'stop();\n'), ('docs/A.md', 12, '#include <map>\nint main() {}\n')])

    def test_each_block_keeps_its_place_and_gives_its_includes(self):
        text = check_snippets.write_file([('A.md', 4, 'stop();\n'), ('A.md', 12, '#include <map>\nint main() {}\n')])
        self.assertIn('#line 4 "A.md"\nstop();\n', text)
        self.assertIn('#line 12 "A.md"\n\nint run_program() {}\n', text)
        self.assertLess(text.index('#include <map>'), text.index('namespace snippet_0'))

    def test_what_the_compiler_refuses_fails(self):
        self.write('A.md', PAGE)
        code, printed = self.run_check('echo "A.md:4:1: error: no" >&2; exit 1')
        self.assertEqual((code, printed.splitlines()[0]), (1, 'FAIL A.md:4:1: error: no'))
        code, printed = self.run_check('exit 3')
        self.assertEqual(code, 1)
        self.assertIn('the compiler stopped with 3', printed)

    def test_what_it_accepts_passes(self):
        self.write('A.md', PAGE)
        self.assertEqual(self.run_check('exit 0'), (0, 'snippets: 2 blocks read, all compile\n'))

    def test_pages_without_a_block_fail(self):
        self.write('A.md', 'nothing')
        self.assertEqual(self.run_check('exit 0'), (1, 'FAIL no block of C++ read in the pages\n'))

if __name__ == '__main__':
    unittest.main()
