#!/usr/bin/env python3
# check_readmes_test.py - the check of the pages on small folders made for each case, with one fault each: it must name
# it, and let a good page pass.
# Usage: python3 -I check_readmes_test.py
import importlib.util, os, subprocess, sys, tempfile, unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'check_readmes.py')
sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location('check_readmes', SCRIPT)
check_readmes = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(check_readmes)

def wrong(files):
    """What the check says of a folder that holds these files."""
    with tempfile.TemporaryDirectory() as root:
        for path, content in files.items():
            os.makedirs(os.path.dirname(os.path.join(root, path)), exist_ok=True)
            with open(os.path.join(root, path), 'w', encoding='utf-8') as f:
                f.write(content)
        return check_readmes.check(root)[0]

def page(text, **others):
    """What it says of a README with this text, beside src/Agent.h and a build file that declares unit.turns."""
    return wrong({'README.md': text, 'src/Agent.h': '', 'tests/CMakeLists.txt': 'cam_add_doctest(turns)', **others})

class Pages(unittest.TestCase):
    def test_a_good_page_passes(self):
        self.assertEqual(page('# The agents\n\n[Agent](src/Agent.h), [src](src/), [top](#the-agents), [web](https://a.b/c)\n'
                              '`src/Agent.h`, `Agent.h`, `src/`, `unit.turns`, `unit.*`, `build/x/y.txt`\n'), [])

    def test_a_broken_link_is_named(self):
        self.assertEqual(page('# A\n[Agent](src/Agents.h)\n'), ['README.md:2: the link src/Agents.h leads nowhere'])
        self.assertEqual(page('<img src="a.png">\n'), ['README.md:1: the link a.png leads nowhere'])

    def test_a_link_to_a_missing_heading_is_named(self):
        guide = {'docs/GUIDE.md': '# Under Windows\n\n```\n# Not a heading\n```\n'}
        self.assertEqual(page('[a](docs/GUIDE.md#under-windows)\n', **guide), [])
        self.assertEqual(page('[a](docs/GUIDE.md#not-a-heading)\n', **guide),
                         ['README.md:1: the link docs/GUIDE.md#not-a-heading names a heading that does not exist'])

    def test_a_name_that_does_not_exist_is_named(self):
        self.assertEqual(page('`Agents.h`, `lib/`, `unit.moves`\n'),
                         ['README.md:1: no file Agents.h', 'README.md:1: no folder lib/', 'README.md:1: no test unit.moves'])

    def test_a_submodule_is_a_folder(self):
        # Git lists a submodule as one file
        self.assertEqual(page('`json/`\n', **{'json': ''}), [])

    def test_a_block_of_code_may_name_anything(self):
        self.assertEqual(page('```\n`Agents.h` [a](b.md)\n```\n'), [])

    def test_a_line_or_a_readme_too_long_is_named(self):
        self.assertEqual(page('x' * 300 + '\n'), [])
        self.assertEqual(page('x' * 301 + '\n'), ['README.md:1: a line of 301 characters, 300 at most'])
        self.assertEqual(page('x\n' * 150), [])
        self.assertEqual(page('x\n' * 151), ['README.md: 151 lines, a README holds 150 at most'])

    def test_a_main_folder_needs_a_readme(self):
        library = {'lib/CMakeLists.txt': '', 'lib/Link.h': ''}
        self.assertEqual(page('x\n', **library), ['lib: a main folder without a README'])
        self.assertEqual(page('x\n', **{'tool/Cargo.toml': ''}), ['tool: a main folder without a README'])
        self.assertEqual(page('x\n', **library, **{'lib/README.md': 'x\n'}), [])

    def test_a_note_of_the_root_and_the_third_parties_are_left_out(self):
        self.assertEqual(page('x\n', **{'notes.md': '[a](b.md)\n', 'ThirdParty/json/README.md': '[a](b.md)\n'}), [])
        self.assertEqual(page('[API](API.md)\n', **{'API.md': '[a](b.md)\n'}), ['API.md:1: the link b.md leads nowhere'])

    def test_a_repository_without_a_page_fails(self):
        self.assertEqual(wrong({'src/Agent.h': ''}), ['no page found'])

    def test_the_exit_code_tells(self):
        with tempfile.TemporaryDirectory() as root:
            done = subprocess.run([sys.executable, '-I', SCRIPT, root], capture_output=True, text=True)
            self.assertEqual((done.returncode, done.stdout.splitlines()[0]), (1, 'FAIL no page found'))
            with open(os.path.join(root, 'README.md'), 'w', encoding='utf-8') as f:
                f.write('# A\n')
            done = subprocess.run([sys.executable, '-I', SCRIPT, root], capture_output=True, text=True)
            self.assertEqual((done.returncode, done.stdout), (0, 'readmes: right, 1 pages read\n'))

if __name__ == '__main__':
    unittest.main()
