"""practices.py: what it asks of a commit and of a tree, and what it lets pass.

Each repository is made by the test, in a folder it removes. Git runs without the user's configuration.
"""

import contextlib
import io
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPT = pathlib.Path(__file__).resolve().parent / "practices.py"
sys.dont_write_bytecode = True
sys.path.insert(0, str(SCRIPT.parent))

import gitenv
import practices

IDENTITY = {f"GIT_{who}_{what}": "t@t" for who in ("AUTHOR", "COMMITTER") for what in ("NAME", "EMAIL")}
ENV = gitenv.clean() | {"GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"} | IDENTITY
SETTINGS = {"prefixes": ["FCT", "FIX", "BUG", "QA"], "mutations": "tests/mutations.toml"}
CASE = "def test_a():\n    pass\n"


def lacks(message, files, patch=""):
    return [text.split(":")[0] for text in practices.judge(message, files, patch, SETTINGS)]


def patch(path, *lines):
    return "\n".join([f"diff --git a/{path} b/{path}", f"--- a/{path}", f"+++ b/{path}", "@@ -1 +1 @@", *lines])


class CommitTest(unittest.TestCase):
    def test_a_fix_brings_its_test_and_its_mutation(self):
        self.assertEqual(lacks("[FIX] A", ["src/a.rs"]), ["test", "mutation"])
        self.assertEqual(lacks("[BUG] A", ["src/a.rs", "tests/a.rs"]), ["mutation"])
        self.assertEqual(lacks("[FIX] A", ["src/a.rs", "tests/a.rs", "tests/mutations.toml"]), [])

    def test_a_feature_brings_its_test(self):
        self.assertEqual(lacks("[FCT] A", ["src/a.rs"]), ["test"])
        self.assertEqual(lacks("[FCT] A", ["src/a.rs", "tests/a.rs"]), [])

    def test_a_commit_that_changes_no_code_owes_nothing(self):
        for files in (["README.md"], ["tests/a.rs"], ["vendor/x/a.js"], ["i18n/fr.js"]):
            self.assertEqual(lacks("[FIX] A", files), [], files)
        self.assertEqual(lacks("[QA] A", ["src/a.rs"]), [])

    def test_an_exception_gives_its_reason(self):
        said = "[FIX] A\n\nNo-test: a warning of the compiler alone\nNo-mutation: a warning of the compiler alone"
        self.assertEqual(lacks(said, ["src/a.rs"]), [])
        self.assertEqual(lacks("[FIX] A\n\nNo-test:\nNo-mutation: none", ["src/a.rs"]), ["test", "mutation"])

    def test_the_prefix(self):
        self.assertEqual(lacks("[QA] A", []), [])
        for subject in ("A", "[QA]", "[qa] A", "[WIP] A", "fix: a"):
            self.assertEqual(lacks(subject, []), ["prefix"], subject)

    def test_a_test_taken_away_or_skipped_is_said(self):
        gone = patch("tests/test_a.py", "-def test_a(self):", "-def test_b(self):", "+def test_c(self):")
        self.assertEqual(lacks("[QA] A", ["tests/test_a.py"], gone), ["weakened"])
        self.assertEqual(lacks("[QA] A\n\nTests-removed: the page they read is gone", [], gone), [])
        for mark in (
            "#[ignore]",
            '    @unittest.skip("later")',
            'it.skip("a", () => {',
            'TEST_CASE("a" * doctest::skip())',
            "TEST(A, DISABLED_b) {",
        ):
            self.assertEqual(lacks("[QA] A", [], patch("tests/a.rs", "+" + mark)), ["weakened"], mark)

    def test_a_test_renamed_or_a_skip_for_a_missing_tool_is_no_loss(self):
        renamed = patch("tests/a.rs", "-#[test]", "+#[test]")
        tool = patch("tests/test_a.py", '+    @unittest.skipUnless(shutil.which("ffmpeg"), "no ffmpeg")')
        code = patch("src/a.rs", "-#[test]")
        quoted = patch(
            "tests/test_a.py", """+    marks = ['TEST_CASE("a" * doctest::skip())', "TEST(A, DISABLED_b)"]"""
        )
        for text in (renamed, tool, code, quoted):
            self.assertEqual(lacks("[QA] A", [], text), [], text)


class RepositoryTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.folder)
        self.git("init", "-q")
        self.since = self.commit("[QA] Start", {"src/a.py": "a = 1\n", "tests/test_a.py": CASE})

    def git(self, *args, check=True):
        command = ["git", "-C", self.folder, *args]
        return subprocess.run(command, env=ENV, capture_output=True, text=True, timeout=60, check=check)

    def write(self, files):
        for path, text in files.items():
            target = pathlib.Path(self.folder, path)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text, encoding="utf-8")

    def commit(self, message, files):
        self.write(files)
        self.git("add", "-A")
        self.git("commit", "-q", "-m", message)
        return self.git("rev-parse", "HEAD").stdout.strip()

    def run_on(self, repository=None, more="", *options):
        """The exit code and the lines of a run, the settings held outside the repository."""
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder, "practices.toml")
            path.write_text(f'since = "{self.since}"\nprefixes = ["FCT", "FIX", "QA"]\n{more}', encoding="utf-8")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = practices.main(["practices.py", repository or self.folder, str(path), *options])
        return code, out.getvalue().splitlines()

    def test_only_the_commits_after_since_are_read(self):
        self.assertEqual(self.run_on()[0], 0)
        self.commit("[FIX] A", {"src/a.py": "a = 2\n"})
        code, lines = self.run_on()
        self.assertEqual((code, lines[-1]), (1, "verdict  FAIL"))
        self.assertIn("test: it changes code and no test", lines[0])
        self.since = self.git("rev-parse", "HEAD").stdout.strip()
        self.assertEqual(self.run_on()[0], 0)

    def test_a_shallow_clone_is_not_run_and_an_unknown_commit_fails(self):
        self.commit("[QA] B", {"src/b.py": "b = 1\n"})
        with tempfile.TemporaryDirectory() as folder:
            self.git("clone", "-q", "--depth", "1", f"file://{self.folder}", f"{folder}/clone")
            code, lines = self.run_on(f"{folder}/clone")
        self.assertEqual((code, lines[0].split()[:2]), (0, ["NOT", "RUN"]))
        self.since = "0" * 40
        self.assertEqual(self.run_on()[0], 1)

    def test_draws_without_a_seed(self):
        self.write({"tests/test_b.py": "import random\nx = random.random()\ny = random.Random(5)\n"})
        self.git("add", "-A")
        code, lines = self.run_on()
        self.assertEqual((code, lines[1]), (1, "FAIL     seed: 1 in tests/test_b.py:2"))
        for line in ("x = random.random()  # unseeded: a name no other run has\n", 'x = "Math.random()"\n'):
            self.write({"tests/test_b.py": line})
            self.assertEqual(self.run_on()[0], 0, line)
        self.write({"tests/test_b.py": "x = Draws.fresh()\n"})
        self.assertEqual(self.run_on()[0], 0)
        self.assertEqual(self.run_on(None, "unseeded = ['Draws\\.fresh\\(']\n")[0], 1)

    def test_a_test_that_runs_alone(self):
        self.write({"tests/a.test.js": 'test.only("a", () => {});\n'})
        self.git("add", "-A")
        self.assertIn("FAIL     focus: 1 in tests/a.test.js:1", self.run_on()[1])

    def test_the_pins_and_permissions_of_the_workflows(self):
        self.assertIn("NOT RUN  pins: no workflow read", self.run_on()[1])
        pinned = f"permissions:\n  contents: read\njobs:\n  - uses: a/b@{'0' * 40} # v1\n  - uses: ./local\n"
        for text, code in ((pinned, 0), (pinned.replace("0" * 40, "v1"), 1), (pinned.replace("permissions", "on"), 1)):
            self.write({".github/workflows/ci.yml": text})
            self.git("add", "-A")
            self.assertEqual(self.run_on()[0], code, text)

    def test_the_hook_refuses_the_commit_being_made(self):
        settings = pathlib.Path(self.folder, "practices.toml")
        settings.write_text(f'since = "{self.since}"\nprefixes = ["FIX", "QA"]\n', encoding="utf-8")
        hook = pathlib.Path(self.folder, ".git", "hooks", "commit-msg")
        hook.parent.mkdir(exist_ok=True)
        hook.write_text(f'#!/bin/sh\nexec "{sys.executable}" -I "{SCRIPT}" . practices.toml --message "$1"\n')
        hook.chmod(0o755)
        self.write({"src/a.py": "a = 3\n"})
        refused = self.git("commit", "-a", "-m", "[FIX] A", check=False)
        self.assertEqual(refused.returncode, 1, refused.stdout + refused.stderr)
        self.assertIn("it changes code and no test", refused.stdout + refused.stderr)
        self.write({"tests/test_a.py": CASE + "# more\n"})
        self.assertEqual(self.git("commit", "-a", "-m", "[FIX] A", check=False).returncode, 0)

    def test_settings_refused(self):
        for more in ("other = 1\n", 'mutations = ["a"]\n', "unseeded = ['(']\n"):
            self.assertEqual(self.run_on(None, more)[0], 2, more)
        self.since = ""
        self.assertEqual(self.run_on()[0], 2)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(practices.main(["practices.py"]), 2)


if __name__ == "__main__":
    unittest.main()
