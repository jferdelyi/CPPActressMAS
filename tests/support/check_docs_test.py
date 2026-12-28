#!/usr/bin/env python3
# check_docs_test.py - the check of the reference on small XML files as Doxygen writes them, each with one fault: it
# must name it, and let a good one pass; without the right Doxygen, it is skipped, never passed.
# Usage: python3 -I check_docs_test.py
import importlib.util, os, subprocess, sys, tempfile, unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'check_docs.py')
sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location('check_docs', SCRIPT)
check_docs = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(check_docs)

COMMENT = '<briefdescription><para>What it does.</para></briefdescription>'
USAGE = '<detaileddescription><para><programlisting/></para></detaileddescription>'
MACHINERY = '<detaileddescription><para><xrefsect id="machinery_1machinery000001"/></para></detaileddescription>'

def function(name, body, identifier='', prot='public'):
    return (f'<memberdef kind="function" id="{identifier or name}" prot="{prot}"><name>{name}</name>'
            f'<qualifiedname>cam::Agent::{name}</qualifiedname>{body}<location file="Agent.h" line="7"/></memberdef>')

def wrong(members, comment=COMMENT, prot='public'):
    """What the check says of a class with these members."""
    with tempfile.TemporaryDirectory() as folder:
        with open(os.path.join(folder, 'class.xml'), 'w', encoding='utf-8') as f:
            f.write(f'<doxygen><compounddef kind="class" id="a" prot="{prot}"><compoundname>cam::Agent</compoundname>'
                    f'<sectiondef>{members}</sectiondef>{comment}<location file="Agent.h" line="3"/>'
                    '</compounddef></doxygen>')
        return check_docs.report([], *check_docs.read_reference(folder))

GOOD = function('send', COMMENT + USAGE)

class Reference(unittest.TestCase):
    def test_a_function_with_a_comment_and_a_usage_passes(self):
        self.assertEqual(wrong(GOOD), [])

    def test_a_missing_comment_is_named(self):
        self.assertEqual(wrong(GOOD + function('~Agent', '')), ['FAIL Agent.h:7: cam::Agent::~Agent has no comment'])
        self.assertEqual(wrong(GOOD, comment=''), ['FAIL Agent.h:3: cam::Agent has no comment'])

    def test_a_missing_usage_is_named(self):
        self.assertEqual(wrong(GOOD + function('stop', COMMENT)),
                         ['FAIL Agent.h:7: cam::Agent::stop has no usage (@snippet)'])

    def test_overloads_share_a_usage(self):
        self.assertEqual(wrong(function('send', COMMENT, 'one') + function('send', COMMENT + USAGE, 'two')), [])

    def test_the_machinery_needs_no_usage(self):
        self.assertEqual(wrong(GOOD + function('run_turn', COMMENT + MACHINERY)), [])

    def test_constructors_destructors_and_operators_need_no_usage(self):
        self.assertEqual(wrong(GOOD + ''.join(function(n, COMMENT) for n in ('Agent', '~Agent', 'operator=='))), [])

    def test_what_is_private_is_left_out(self):
        self.assertEqual(wrong(GOOD + function('secret', '', prot='private')), [])

    def test_a_reference_without_a_function_fails(self):
        self.assertEqual(wrong(''), ['FAIL no function read in the reference'])
        self.assertEqual(wrong(GOOD, prot='private'), ['FAIL no function read in the reference'])

    def test_a_warning_fails(self):
        self.assertEqual(check_docs.report(['Agent.h:7: warning: x'], [], {'send': ('Agent.h:7', True)}),
                         ['FAIL Agent.h:7: warning: x'])

    def test_a_function_that_the_page_forgets_is_named(self):
        functions = {'cam::Agent::send': ('Agent.h:7', True), 'cam::Agent::stop': ('Agent.h:9', True)}
        names = {'send', 'stop'}
        self.assertEqual(check_docs.compare_page('`send(id)`, `stop`', functions, names), [])
        self.assertEqual(check_docs.compare_page('`send(id)`, and stop', functions, names),
                         ['FAIL Agent.h:9: cam::Agent::stop is not on API.md'])
        self.assertEqual(check_docs.compare_page('`send(id)`\n```\n`stop`\n```\n', functions, names),
                         ['FAIL Agent.h:9: cam::Agent::stop is not on API.md'])

    def test_a_function_that_only_the_page_knows_is_named(self):
        functions = {'cam::Agent::send': ('Agent.h:7', True)}
        self.assertEqual(check_docs.compare_page('`send(id)`, `leave()`, `add<T>(name)`', functions, {'send', 'add'}),
                         ['FAIL API.md: no function leave in the reference'])

    def test_a_function_that_no_test_calls_is_named(self):
        functions = {'cam::Agent::send': ('Agent.h:7', True), 'cam::Look::end': ('Agent.h:9', True)}
        for text in ('Agent a; a.send(1);', 'Agent a; a.send<int>(1);'):
            self.assertEqual(check_docs.find_untested(functions, [text]), [])
        wrong = ['FAIL Agent.h:7: cam::Agent::send is called by no test']
        for text in ('Agent a; a.resend(1);', 'Client c; c.send(1);', 'Agent a; send;'):
            self.assertEqual(check_docs.find_untested(functions, [text]), wrong)
        self.assertEqual(check_docs.find_untested(functions, ['Client c; c.send(1);', 'Agent a;']), wrong)

    def test_a_function_of_a_space_may_be_tested_on_a_grid(self):
        functions = {'cam::Space::ground': ('Space.h:7', True)}
        self.assertEqual(check_docs.find_untested(functions, ['Grid g; g.ground(1);']), [])
        self.assertEqual(len(check_docs.find_untested(functions, ['Agent g; g.ground(1);'])), 1)

    def test_a_comment_calls_nothing(self):
        with tempfile.TemporaryDirectory() as folder:
            os.makedirs(os.path.join(folder, 'tests'))
            with open(os.path.join(folder, 'tests', 'a.cpp'), 'w', encoding='utf-8') as f:
                f.write('Agent a; // a.send(1)\n')
            self.assertEqual(check_docs.read_tests(folder), ['Agent a; \n'])

    def test_the_names_of_the_reference_leave_out_what_is_private(self):
        with tempfile.TemporaryDirectory() as folder:
            with open(os.path.join(folder, 'class.xml'), 'w', encoding='utf-8') as f:
                f.write(f'<doxygen>{GOOD}{function("run_turn", "")}{function("secret", "", prot="private")}</doxygen>')
            self.assertEqual(check_docs.read_names(folder), {'send', 'run_turn'})

    def test_a_setting_that_the_page_forgets_is_named(self):
        def field(name, prot='public'):
            return (f'<memberdef kind="variable" id="{name}" prot="{prot}"><name>{name}</name><qualifiedname>'
                    f'cam::RunConfig::{name}</qualifiedname><location file="Run.h" line="5"/></memberdef>')
        with tempfile.TemporaryDirectory() as folder:
            for name in ('RunConfig', 'Run'):
                with open(os.path.join(folder, f'{name}.xml'), 'w', encoding='utf-8') as f:
                    f.write(f'<doxygen><compounddef kind="struct" id="{name}"><compoundname>cam::{name}</compoundname>'
                            f'{field("m_turns")}{field("m_secret", "private")}</compounddef></doxygen>')
            settings = check_docs.read_settings(folder)
        self.assertEqual(settings, {'cam::RunConfig::m_turns': ('Run.h:5', True)})
        self.assertEqual(check_docs.compare_page('`m_turns`', settings, set()), [])
        self.assertEqual(check_docs.compare_page('its turns', settings, set()),
                         ['FAIL Run.h:5: cam::RunConfig::m_turns is not on API.md'])

    def test_a_page_that_shows_the_source_folder_is_named(self):
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(check_docs.find_folder(folder, '/home/me/cam'), ['FAIL no page read in the reference'])
            for name, text in (('good.html', 'docs/examples.dox'), ('bad.html', '/home/me/cam/docs/examples.dox')):
                with open(os.path.join(folder, name), 'w', encoding='utf-8') as f:
                    f.write(text)
            self.assertEqual(check_docs.find_folder(folder, '/home/me/cam'),
                             ['FAIL bad.html shows the folder /home/me/cam'])

    def test_a_folder_of_pages_that_exists_is_not_written_over(self):
        with tempfile.TemporaryDirectory() as folder:
            done = subprocess.run([sys.executable, '-I', SCRIPT, '.', 'doxygen', folder], capture_output=True, text=True)
            self.assertEqual(done.returncode, 2)
            self.assertEqual(os.listdir(folder), [])

    def test_without_its_doxygen_it_is_skipped(self):
        for other in (os.path.join(os.path.dirname(SCRIPT), 'no-doxygen'), sys.executable):
            done = subprocess.run([sys.executable, '-I', SCRIPT, '.', other], capture_output=True, text=True)
            self.assertEqual(done.returncode, 77)
            self.assertIn('docs: skipped, Doxygen 1.18.0 asked', done.stdout)

if __name__ == '__main__':
    unittest.main()
