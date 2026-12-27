"""The environment of a git command about a repository named on the command line, not found by git.

A git hook exports where its own repository is: GIT_INDEX_FILE (.git/index, or the absolute path
of the index being committed), GIT_PREFIX, and GIT_DIR or GIT_WORK_TREE when they were given. Git
follows them before the folder it is told to work in: a script run from the hook of a repository
would read that repository's files, or none, instead of those it names, and a test that commits in
a repository of its own would write into the index being committed. check.sh unsets the same names.
"""

import os

LOCATION = (
    "GIT_DIR",
    "GIT_WORK_TREE",
    "GIT_INDEX_FILE",
    "GIT_COMMON_DIR",
    "GIT_OBJECT_DIRECTORY",
    "GIT_ALTERNATE_OBJECT_DIRECTORIES",
    "GIT_NAMESPACE",
    "GIT_PREFIX",
)


def clean(environ=None):
    """A copy of the environment (os.environ by default) without the location of a repository."""
    return {name: value for name, value in (os.environ if environ is None else environ).items() if name not in LOCATION}
