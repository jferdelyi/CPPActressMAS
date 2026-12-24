#!/usr/bin/env python3
# check_metrics_test.py - the ratchet on small folders of a few files, each with its metrics file: a file at its ceiling
# passes, one line over or under fails, a cycle passes only when it is admitted whole, and the lines repeated are those
# of the metrics. The folders are not git
# checkouts (GIT_DIR names none), so the ratchet reads every file under them.
# Usage: python3 -I check_metrics_test.py
import os, subprocess, sys, tempfile, unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'check_metrics.py')

def run(files, metrics):
    """The exit code and the output of the ratchet on a folder holding these files (path: text) and these metrics."""
    with tempfile.TemporaryDirectory() as root:
        for path, text in files.items():
            os.makedirs(os.path.dirname(os.path.join(root, path)), exist_ok=True)
            with open(os.path.join(root, path), 'w', encoding='utf-8') as f:
                f.write(text)
        with open(os.path.join(root, 'metrics.txt'), 'w', encoding='utf-8') as f:
            f.write(metrics)
        env = dict(os.environ, GIT_DIR=os.path.join(root, 'no-git'))
        done = subprocess.run([sys.executable, '-I', SCRIPT, root, os.path.join(root, 'metrics.txt')], env=env,
                              capture_output=True, text=True)
        return done.returncode, done.stdout + done.stderr

LIMITS = 'limit source 3\nlimit test 4\n'

class Ratchet(unittest.TestCase):
    def test_a_file_at_its_limit_passes_and_one_line_more_fails(self):
        self.assertEqual(run({'src/a.cpp': 'a\nb\nc\n', 'tests/t.cpp': '1\n2\n3\n4\n'}, LIMITS)[0], 0)
        code, out = run({'src/a.cpp': 'a\nb\nc\nd\n'}, LIMITS)
        self.assertEqual(code, 1)
        self.assertIn('FAIL src/a.cpp: 4 lines, its ceiling is 3 (source)', out)
        code, out = run({'tests/t.cpp': '1\n2\n3\n4\n5\n'}, LIMITS)
        self.assertEqual(code, 1)
        self.assertIn('FAIL tests/t.cpp: 5 lines, its ceiling is 4 (test)', out)

    def test_a_ceiling_holds_its_file_in_both_directions(self):
        ceiling = LIMITS + 'file src/big.cpp 5\n'
        self.assertEqual(run({'src/big.cpp': '1\n2\n3\n4\n5\n'}, ceiling)[0], 0)
        code, out = run({'src/big.cpp': '1\n2\n3\n4\n5\n6\n'}, ceiling)
        self.assertEqual(code, 1)
        self.assertIn('FAIL src/big.cpp: 6 lines, its ceiling is 5 (source)', out)
        code, out = run({'src/big.cpp': '1\n2\n3\n4\n'}, ceiling)
        self.assertEqual(code, 1)
        self.assertIn('FAIL src/big.cpp: 4 lines, its ceiling of 5 must come down to 4', out)
        code, out = run({'src/other.cpp': '1\n'}, ceiling)
        self.assertEqual(code, 1)
        self.assertIn('FAIL src/big.cpp: in the metrics, not in the repository: its line must go', out)

    def test_a_cycle_passes_only_when_admitted_whole(self):
        cycle = {'src/a.h': '#include "b.h"\n', 'src/b.h': '#include "a.h"\n'}
        graph = LIMITS + 'graph cpp src\n'
        code, out = run(cycle, graph)
        self.assertEqual(code, 1)
        self.assertIn('FAIL cpp src: a cycle of 2 modules not admitted: a b', out)
        self.assertEqual(run(cycle, graph + 'cycle src pair a b\n')[0], 0)
        code, out = run({'src/a.h': '#include "b.h"\n', 'src/b.h': '\n'}, graph + 'cycle src pair a b\n')
        self.assertEqual(code, 1)
        self.assertIn('the admitted cycle a b is no longer whole', out)

    def test_the_repeated_lines_are_held_in_both_directions(self):
        limits = 'limit source 99\nlimit test 99\n'
        block = ''.join(f'call({n});\n' for n in range(6))
        twice = {'src/a.cpp': block + 'end();\n', 'src/b.cpp': '// b\n\n' + block.replace('call', '\t call') + '}\n'}
        self.assertEqual(run(twice, limits + 'repeated 12\n')[0], 0)
        code, out = run(twice, limits + 'repeated 11\n')
        self.assertEqual(code, 1)
        self.assertIn('FAIL 12 lines of the sources are repeated, their ceiling is 11', out)
        code, out = run(twice, limits + 'repeated 13\n')
        self.assertEqual(code, 1)
        self.assertIn('FAIL 12 lines of the sources are repeated, their ceiling of 13 must come down', out)

    def test_what_is_not_a_repetition(self):
        limits = 'limit source 99\nlimit test 99\nrepeated 0\n'
        block = ''.join(f'call({n});\n' for n in range(6))
        # Five lines, a test, comments and imports, a run of equal lines that only overlaps itself
        for files in ({'src/a.cpp': block[:-9], 'src/b.cpp': block[:-9]},
                      {'src/a.cpp': block, 'tests/b.cpp': block},
                      {'src/a.cpp': '// same\n#include "a.h"\n}\n' * 6, 'src/b.cpp': '// same\n#include "a.h"\n}\n' * 6},
                      {'src/a.cpp': 'call();\n' * 11}):
            code, out = run(files, limits)
            self.assertEqual(code, 0, out)
        self.assertEqual(run({'src/a.cpp': 'call();\n' * 12}, limits)[0], 1)

if __name__ == '__main__':
    unittest.main()
