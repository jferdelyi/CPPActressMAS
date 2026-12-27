#!/usr/bin/env python3
# mutate_test.py - the runner of the mutations (mutate.py) on small repositories made for each case: a mutation caught
# names its test, one that no test sees is missed, one that does not build proves nothing, one that does not apply is
# said, one that hangs is stopped. Each file is put back as it was, dated so that make builds it again, and the
# repository is never written. macOS and Linux only, as the runner.
# Usage: python3 -I mutate_test.py
import hashlib, os, subprocess, sys, tempfile, unittest
from unittest import mock

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mutate.py')
PYTHON = sys.executable.replace('"', '')
CALC = 'def add(a, b):\n    return a + b\n\ndef unused():\n    return 0\n'
TEST = ('import unittest, calc\n\nclass Calc(unittest.TestCase):\n    def test_add(self):\n'
        '        self.assertEqual(calc.add(1, 2), 3)\n')
UNITTEST = f'"{PYTHON}" -B -s -m unittest test_calc'
# make builds out from source.txt; the test reads out
MAKEFILE = 'out: source.txt\n\tcp source.txt out\n'
MAKE_TEST = "make -s out && grep -q good out || { echo 'FAIL: test_out (make.out)'; exit 1; }"

def environment():
    return {k: v for k, v in os.environ.items() if not k.startswith('GIT_')}

def mutation(id, file, old, new, test):
    quote = lambda text: "'''" + text + "'''"
    return (f'[[mutation]]\nid = "{id}"\nfile = "{file}"\n'
            f'old = {quote(old)}\nnew = {quote(new)}\ntest = {quote(test)}\n\n')

def digest(root):
    """A digest of every file under root but .git, to show that the runner writes none of them."""
    h = hashlib.sha256()
    for folder, dirs, names in sorted(os.walk(root)):
        dirs[:] = sorted(d for d in dirs if d != '.git')
        for name in sorted(names):
            with open(os.path.join(folder, name), 'rb') as f:
                h.update(name.encode() + f.read())
    return h.hexdigest()

class Runner(unittest.TestCase):
    def run_on(self, files, mutations, *options, work=None):
        """The exit code and the output of the runner on a git repository holding these files and these mutations."""
        with tempfile.TemporaryDirectory() as root, tempfile.TemporaryDirectory() as outside:
            for path, text in files.items():
                with open(os.path.join(root, path), 'w', encoding='utf-8') as f:
                    f.write(text)
            with open(os.path.join(outside, 'mutations.toml'), 'w', encoding='utf-8') as f:
                f.write(''.join(mutations))
            for command in (['git', 'init', '-q'], ['git', 'add', '.']):
                subprocess.run(command, cwd=root, env=environment(), check=True)
            before = digest(root)
            if work is None and '--applies' not in options:
                options += ('--work', os.path.join(outside, 'work'))
            elif work == 'inside':
                options += ('--work', os.path.join(root, 'work'))
            done = subprocess.run([PYTHON, '-I', SCRIPT, *options, root, os.path.join(outside, 'mutations.toml')],
                                  env=environment(), capture_output=True, text=True)
            self.assertEqual(digest(root), before, 'the repository was written')
            self.copy, self.dates = {}, {}
            copy = os.path.join(outside, 'work', 'repository')
            for path in [*files, 'stamp']:
                if os.path.exists(os.path.join(copy, path)):
                    with open(os.path.join(copy, path), encoding='utf-8') as f:
                        self.copy[path] = f.read()
                    self.dates[path] = os.stat(os.path.join(copy, path)).st_mtime
            return done.returncode, done.stdout + done.stderr

    def test_a_mutation_caught_names_its_test_and_the_file_is_put_back(self):
        code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST},
                                [mutation('C1', 'calc.py', 'return a + b', 'return a - b', UNITTEST)])
        self.assertEqual(code, 0, out)
        self.assertIn('CAUGHT', out)
        self.assertIn('test_add', out)
        self.assertIn('caught 100.0 %', out)
        self.assertEqual(self.copy['calc.py'], CALC)

    def test_a_mutation_no_test_sees_is_missed(self):
        code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST},
                                [mutation('C1', 'calc.py', 'return 0', 'return 1', UNITTEST)])
        self.assertEqual(code, 1, out)
        self.assertIn('MISSED', out)
        self.assertIn('caught 0.0 %', out)

    def test_a_mutation_that_does_not_build_proves_nothing(self):
        code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST},
                                [mutation('C1', 'calc.py', 'return a + b', 'return a +', UNITTEST)])
        self.assertEqual(code, 1, out)
        self.assertIn('NO TEST FAILED', out)
        self.assertNotIn('CAUGHT', out)

    def test_a_mutation_that_does_not_apply_is_said(self):
        mutations = [mutation('C1', 'calc.py', 'return a * b', 'return a - b', UNITTEST)]
        code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST}, mutations)
        self.assertEqual(code, 1, out)
        self.assertIn('NOT APPLIED', out)
        code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST}, mutations, '--applies')
        self.assertEqual(code, 1, out)
        self.assertIn('C1  calc.py: old text found 0 times', out)

    def test_every_mutation_applies(self):
        code, out = self.run_on({'calc.py': CALC}, [mutation('C1', 'calc.py', 'return a + b', 'return a - b', 'true'),
                                                    mutation('C2', 'calc.py', 'return 0', 'return 1', 'true')],
                                '--applies')
        self.assertEqual(code, 0, out)
        self.assertIn('2 read, 2 apply', out)

    def test_a_mutation_that_hangs_is_stopped(self):
        code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST},
                                [mutation('C1', 'calc.py', 'return a + b', 'while True: pass', UNITTEST)],
                                '--timeout', '5')
        self.assertEqual(code, 1, out)
        self.assertIn('TIMEOUT', out)
        self.assertEqual(self.copy['calc.py'], CALC)

    def test_the_file_put_back_is_dated_after_the_command(self):
        # make compares dates to the second: the file put back is dated in a later second than the last file the
        # command wrote (stamp), so that a build sees it changed
        test = "grep -q good source.txt; s=$?; touch stamp; [ $s = 0 ] || { echo 'FAIL: test_out (grep.out)'; exit 1; }"
        code, out = self.run_on({'source.txt': 'good\n'}, [mutation('M1', 'source.txt', 'good', 'bad', test)])
        self.assertEqual(code, 0, out)
        self.assertEqual(self.copy['source.txt'], 'good\n')
        self.assertGreater(int(self.dates['source.txt']), int(self.dates['stamp']))

    def test_make_builds_again_after_each_mutation(self):
        # M2 is missed only if make rebuilt out from source.txt as it was put back after M1
        code, out = self.run_on({'Makefile': MAKEFILE, 'source.txt': 'good\nother\n'},
                                [mutation('M1', 'source.txt', 'good', 'bad', MAKE_TEST),
                                 mutation('M2', 'source.txt', 'other', 'changed', MAKE_TEST)])
        self.assertEqual(code, 1, out)
        self.assertRegex(out, r'CAUGHT +M1')
        self.assertRegex(out, r'MISSED +M2')
        self.assertEqual(self.copy['source.txt'], 'good\nother\n')

    def test_a_command_that_fails_on_the_intact_copy_stops_the_run(self):
        code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST.replace('3)', '4)')},
                                [mutation('C1', 'calc.py', 'return a + b', 'return a - b', UNITTEST)])
        self.assertEqual(code, 2, out)
        self.assertIn('fails on the copy as it is', out)

    def test_a_build_folder_of_cargo_shared_with_the_repository_never_serves_the_copy(self):
        # Cargo would run again, for the repository, a test program built on the mutated code. The command fails on the
        # intact copy (exit 2) when a folder is not the one expected
        names = ('CARGO_TARGET_DIR', 'CARGO_BUILD_TARGET_DIR')
        own = ' '.join(f'case "${name}" in */work/repository/target) ;; *) exit 1 ;; esac;' for name in names)
        unset = f'[ -z "${{{names[0]}+set}}${{{names[1]}+set}}" ] || exit 1;'
        for environ, check in ((dict.fromkeys(names, '/shared'), own), ({}, unset)):
            with mock.patch.dict(os.environ):
                for name in names:
                    os.environ.pop(name, None)
                os.environ.update(environ)
                code, out = self.run_on({'calc.py': CALC, 'test_calc.py': TEST},
                                        [mutation('C1', 'calc.py', 'return a + b', 'return a - b', check + UNITTEST)])
            self.assertEqual(code, 0, out)

    def test_the_work_folder_is_outside_the_repository(self):
        code, out = self.run_on({'calc.py': CALC}, [mutation('C1', 'calc.py', 'a + b', 'a - b', 'true')],
                                work='inside')
        self.assertEqual(code, 2, out)
        self.assertIn('inside the repository', out)

    def test_an_id_used_twice_is_refused(self):
        code, out = self.run_on({'calc.py': CALC}, [mutation('C1', 'calc.py', 'a + b', 'a - b', 'true'),
                                                    mutation('C1', 'calc.py', 'return 0', 'return 1', 'true')],
                                '--applies')
        self.assertEqual(code, 2, out)
        self.assertIn('id used twice', out)

if __name__ == '__main__':
    unittest.main()
