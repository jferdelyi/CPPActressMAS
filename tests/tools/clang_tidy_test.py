#!/usr/bin/env python3
# clang_tidy_test.py - the check of clang-tidy (clang-tidy.sh) with a false clang-tidy, on a small repository made for
# each case: nothing found passes; a finding, a header not found and a clang-tidy that stops fail, and each finding is
# listed once. macOS and Linux only, as the script; no clang-tidy needed.
# Usage: python3 -I clang_tidy_test.py
import json, os, shutil, subprocess, tempfile, unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'clang-tidy.sh')

class Check(unittest.TestCase):
    def run_with(self, outputs):
        """The exit code and the output of the script when clang-tidy gives, for each file, this text and this code."""
        with tempfile.TemporaryDirectory() as folder:
            root = os.path.realpath(folder)
            for path in ('src', 'tests/tools', 'build/debug'):
                os.makedirs(os.path.join(root, path))
            shutil.copy(SCRIPT, os.path.join(root, 'tests/tools'))
            for name, (text, code) in outputs.items():
                with open(os.path.join(root, 'src', name), 'w', encoding='utf-8') as f:
                    f.write('')
                with open(os.path.join(root, name + '.out'), 'w', encoding='utf-8') as f:
                    f.write(text.replace('ROOT', root))
                with open(os.path.join(root, name + '.code'), 'w', encoding='utf-8') as f:
                    f.write(str(code))
            with open(os.path.join(root, 'build/debug/compile_commands.json'), 'w', encoding='utf-8') as f:
                json.dump([{'file': os.path.join(root, 'src', name)} for name in outputs], f)
            tidy = os.path.join(root, 'false-clang-tidy')
            with open(tidy, 'w', encoding='utf-8') as f:
                f.write('#!/usr/bin/env bash\n[ "$1" = --version ] && { echo "false clang-tidy"; exit 0; }\n'
                        f'name="$(basename "${{!#}}")"\ncat "{root}/$name.out"\nexit "$(cat "{root}/$name.code")"\n')
            os.chmod(tidy, 0o755)
            run = subprocess.run(['bash', os.path.join(root, 'tests/tools/clang-tidy.sh')], text=True, timeout=60,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 env={**os.environ, 'CLANG_TIDY': tidy, 'CAM_BUILD_PREFIX': ''})
            return run.returncode, run.stdout

    def test_nothing_found_passes(self):
        code, output = self.run_with({'a.cpp': ('', 0), 'b.cpp': ('', 0)})
        self.assertEqual(code, 0, output)
        self.assertIn('2 files read', output)
        self.assertIn('no finding', output)

    def test_a_finding_fails_and_is_listed_once(self):
        # A header read by two files: the same finding twice
        text = 'ROOT/src/a.h:3:5: error: copied for nothing [performance-for-range-copy,-warnings-as-errors]\n'
        code, output = self.run_with({'a.cpp': (text, 1), 'b.cpp': (text, 1), 'c.cpp': ('', 0)})
        self.assertEqual(code, 1, output)
        self.assertEqual(output.count('src/a.h:3:5'), 1, output)
        self.assertIn('1 findings', output)
        self.assertRegex(output, r'(?m)^ *1 performance-for-range-copy$')

    def test_a_finding_shown_as_a_warning_fails(self):
        code, output = self.run_with({'a.cpp': ('ROOT/src/a.cpp:1:1: warning: a bug [bugprone-branch-clone]\n', 0)})
        self.assertEqual(code, 1, output)

    def test_a_finding_of_the_analyzer_is_listed(self):
        text = 'ROOT/src/a.cpp:7:2: warning: null pointer [clang-analyzer-core.CallAndMessage]\n'
        code, output = self.run_with({'a.cpp': (text, 0)})
        self.assertEqual(code, 1, output)
        self.assertRegex(output, r'(?m)^ *1 clang-analyzer-core\.CallAndMessage$')

    def test_a_header_not_found_fails(self):
        text = "ROOT/src/a.cpp:1:10: error: 'gone.h' file not found [clang-diagnostic-error]\n"
        code, output = self.run_with({'a.cpp': (text, 1)})
        self.assertEqual(code, 1, output)
        self.assertIn("'gone.h' file not found", output)

    def test_a_clang_tidy_that_stops_fails(self):
        code, output = self.run_with({'a.cpp': ('', 0), 'b.cpp': ('Stack dump:\n', 139)})
        self.assertEqual(code, 1, output)
        self.assertIn('Stack dump:', output)
        self.assertNotIn('no finding', output)

if __name__ == '__main__':
    unittest.main()
