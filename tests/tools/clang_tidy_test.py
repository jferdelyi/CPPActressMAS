#!/usr/bin/env python3
# clang_tidy_test.py - the check of clang-tidy (clang-tidy.sh) with a false clang-tidy, on a small repository made for
# each case: nothing found passes; a finding, a header not found and a clang-tidy that stops fail, and each finding is
# listed once; no clang-tidy 23 is not a pass. macOS and Linux only, as the script; no clang-tidy needed.
# Usage: python3 -I clang_tidy_test.py
import json, os, shutil, subprocess, tempfile, unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'clang-tidy.sh')

class Check(unittest.TestCase):
    def run_with(self, outputs, version=None, unknown=None):
        """The exit code and the output of the script when clang-tidy gives, for each file, this text and this code; with
        a version, the script finds the false clang-tidy in the PATH, and the ones of Homebrew are hidden from it; an
        unknown option fails unless the script removes it, as with a build of gcc."""
        with tempfile.TemporaryDirectory() as folder:
            root = os.path.realpath(folder)
            for path in ('src', 'Examples/tests/iso', 'Examples/01-hello', 'tests/tools', 'build/debug'):
                os.makedirs(os.path.join(root, path))
            with open(SCRIPT, encoding='utf-8') as f:
                script = f.read().replace('/opt/homebrew/', root + '/').replace('/usr/local/opt/', root + '/')
            with open(os.path.join(root, 'tests/tools/clang-tidy.sh'), 'w', encoding='utf-8') as f:
                f.write(script)
            for name, (text, code) in outputs.items():
                source = name if '/' in name else 'src/' + name
                name = os.path.basename(name)
                with open(os.path.join(root, source), 'w', encoding='utf-8') as f:
                    f.write('')
                with open(os.path.join(root, name + '.out'), 'w', encoding='utf-8') as f:
                    f.write(text.replace('ROOT', root))
                with open(os.path.join(root, name + '.code'), 'w', encoding='utf-8') as f:
                    f.write(str(code))
            with open(os.path.join(root, 'build/debug/compile_commands.json'), 'w', encoding='utf-8') as f:
                json.dump([{'file': os.path.join(root, name if '/' in name else 'src/' + name)} for name in outputs], f)
            os.makedirs(os.path.join(root, 'bin'))
            tidy = os.path.join(root, 'bin/clang-tidy')
            with open(tidy, 'w', encoding='utf-8') as f:
                f.write('#!/usr/bin/env bash\n[ "$1" = --version ] && { echo "version ' + (version or 'none') + '"; exit 0; }\n')
                if unknown:
                    f.write(f'case " $* " in *" --removed-arg={unknown} "*) ;; *)\n'
                            f"echo \"error: unknown warning option '{unknown}' [clang-diagnostic-unknown-warning-option]\"\n"
                            'exit 1 ;; esac\n')
                f.write(
                        f'name="$(basename "${{!#}}")"\ncat "{root}/$name.out"\nexit "$(cat "{root}/$name.code")"\n')
            os.chmod(tidy, 0o755)
            environment = {**os.environ, 'CLANG_TIDY': tidy, 'CAM_BUILD_PREFIX': ''}
            if version:
                # The PATH without any other clang-tidy: a folder that has one (/usr/bin on some machines, with bash and
                # python3) is replaced by links to all its other files
                folders = [os.path.join(root, 'bin')]
                for index, path in enumerate(os.environ['PATH'].split(':')):
                    if os.path.exists(os.path.join(path, 'clang-tidy')):
                        links = os.path.join(root, f'links-{index}')
                        os.makedirs(links)
                        for name in os.listdir(path):
                            if name != 'clang-tidy':
                                os.symlink(os.path.join(path, name), os.path.join(links, name))
                        path = links
                    folders.append(path)
                environment.update(CLANG_TIDY='', PATH=':'.join(folders))
            run = subprocess.run(['bash', os.path.join(root, 'tests/tools/clang-tidy.sh')], text=True, timeout=60,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 env=environment)
            return run.returncode, run.stdout

    def test_nothing_found_passes(self):
        code, output = self.run_with({'a.cpp': ('', 0), 'b.cpp': ('', 0)})
        self.assertEqual(code, 0, output)
        self.assertIn('2 files read', output)
        self.assertIn('no finding', output)

    def test_the_examples_are_read_and_not_their_tests(self):
        text = 'ROOT/{0}:1:1: error: a bug [bugprone-branch-clone]\n'
        example, port = 'Examples/01-hello/main.cpp', 'Examples/tests/iso/port.cpp'
        code, output = self.run_with({'a.cpp': ('', 0), example: (text.format(example), 1), port: (text.format(port), 1)})
        self.assertEqual(code, 1, output)
        self.assertIn('2 files read', output)
        self.assertIn(example + ':1:1', output)
        self.assertNotIn(port, output)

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

    def test_the_warning_that_only_gcc_knows_is_kept_from_it(self):
        code, output = self.run_with({'a.cpp': ('', 0)}, unknown='-Wshadow=local')
        self.assertEqual(code, 0, output)
        self.assertIn('no finding', output)

    def test_a_clang_tidy_that_stops_fails(self):
        code, output = self.run_with({'a.cpp': ('', 0), 'b.cpp': ('Stack dump:\n', 139)})
        self.assertEqual(code, 1, output)
        self.assertIn('Stack dump:', output)
        self.assertNotIn('no finding', output)

    def test_a_clang_tidy_23_of_the_path_is_found(self):
        code, output = self.run_with({'a.cpp': ('', 0)}, version='23.1.4')
        self.assertEqual(code, 0, output)
        self.assertIn('no finding', output)

    def test_without_a_clang_tidy_23_it_is_not_a_pass(self):
        code, output = self.run_with({'a.cpp': ('', 0)}, version='14.0.6')
        self.assertEqual(code, 77, output)
        self.assertIn('clang-tidy 23 not found', output)

if __name__ == '__main__':
    unittest.main()
