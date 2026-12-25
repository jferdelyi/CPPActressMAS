#!/usr/bin/env python3
# check_readmes.py - the pages of the repository, as a visitor reads them: the README of each folder, the guides of docs/
# and the pages of the root that the first README links to. It fails on a link that leads nowhere, its heading included,
# on a file, a folder or a test that a page names and that does not exist, on a line or a README too long to be read, and
# on a main folder without a README: one with its own build file that holds a header, or a crate.
# Usage: python3 -I check_readmes.py <source folder>
import os, re, subprocess, sys

LINE = 300
README = 150
EXTENSIONS = 'h|hpp|cpp|rs|cmake|py|sh|ps1|toml|json|txt|md|yml|proto|dox|in'
TYPES = 'unit|integration|network|characterization|iso|examples|rust|perf|structure'
LINK = re.compile(r'\]\(([^)\s]+)\)|(?:src|href)="([^"]+)"')
CODE = re.compile(r'`([^`]+)`')
FILE = re.compile(rf'^[\w./-]+\.(?:{EXTENSIONS})$')
FOLDER = re.compile(r'^[\w.-]+(?:/[\w.-]+)*/$')
TEST = re.compile(rf'^(?:{TYPES})\.([\w.]+)$')
# What a build or a run writes, never in the repository
MADE = ('build/', 'tools/target/', 'WORKDIR/', 'logs/', '/tmp/')
# The pages that name the files of other projects: their links are read, not those names
ELSEWHERE = ('tools/cam-console/assets/fonts/README.md', 'Examples/tests/tools/csharp-ref/ref/Abm/README.md')

def repository_files(root):
    """The files git tracks or would track, relative to the root, with / as separator; every file outside a checkout."""
    try:
        out = subprocess.run(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'], cwd=root,
                             capture_output=True, check=True).stdout
        return sorted(set(f for f in out.decode('utf-8').split('\0') if f and os.path.exists(os.path.join(root, f))))
    except (OSError, subprocess.CalledProcessError):
        files = []
        for folder, dirs, names in os.walk(root):
            dirs[:] = [d for d in dirs if d not in ('.git', 'build', 'target') and not d.startswith('cmake-build-')]
            files += [os.path.relpath(os.path.join(folder, n), root).replace(os.sep, '/') for n in names]
        return sorted(files)

def is_page(path, front):
    """Whether a file is a page to read; front is the text of the README of the root."""
    folder, name = os.path.split(path)
    if path.startswith('ThirdParty/') and folder != 'ThirdParty':
        return False
    return name == 'README.md' or (name.endswith('.md') and (folder == 'docs' or (not folder and f']({name}' in front)))

def read(root, path):
    with open(os.path.join(root, path), encoding='utf-8') as f:
        return f.read()

def prose(text):
    """The lines of a page with their number, the blocks of code left out."""
    fenced = False
    for number, line in enumerate(text.split('\n'), 1):
        if line.lstrip().startswith('```'):
            fenced = not fenced
        elif not fenced:
            yield number, line

def headings(text):
    """The anchors GitHub gives to the headings of a page."""
    found = set()
    for _, line in prose(text):
        if line.startswith('#'):
            title = re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', line.lstrip('#').strip())
            anchor = re.sub(r'[^\w\- ]', '', title.lower()).replace(' ', '-')
            count = 1
            unique = anchor
            while unique in found:
                unique = f'{anchor}-{count}'
                count += 1
            found.add(unique)
    return found

def main_folders(files):
    """The folders with their own build file that hold a header, and the crates."""
    holds = {}
    for path in files:
        folder, name = os.path.split(path)
        holds.setdefault(folder, set()).add(name)
    for folder, names in sorted(holds.items()):
        if folder.startswith('ThirdParty') or not folder:
            continue
        header = any(n.endswith(('.h', '.hpp')) for n in names)
        if 'Cargo.toml' in names or ('CMakeLists.txt' in names and header):
            yield folder, 'README.md' in names

class Repository:
    def __init__(self, root):
        self.root = root
        self.files = repository_files(root)
        self.known = set(self.files)
        self.folders = {''}
        for path in self.files:
            while path := os.path.dirname(path):
                self.folders.add(path)
        self.ends = {'/' + f for f in self.files}
        # The names of the tests are in the build files, whole or in parts; some are those of a file
        words = set()
        for path in self.files:
            if path.startswith('ThirdParty/'):
                continue
            words.add(os.path.basename(path).split('.')[0])
            if path.endswith(('CMakeLists.txt', '.cmake')):
                words.update(re.findall(r'\w+', read(root, path)))
        self.words = words

    def link(self, page, target):
        """Why a link leads nowhere, or None."""
        if re.match(r'^[a-z]+:', target):
            return None
        path, _, anchor = target.partition('#')
        where = os.path.normpath(os.path.join(os.path.dirname(page), path)).replace(os.sep, '/') if path else page
        if where not in self.known and where not in self.folders and where != '.':
            return f'the link {target} leads nowhere'
        if anchor and where.endswith('.md') and anchor not in headings(read(self.root, where)):
            return f'the link {target} names a heading that does not exist'
        return None

    def name(self, page, code):
        """Why a name written as code does not exist, or None."""
        if code.startswith(MADE):
            return None
        path = os.path.normpath(os.path.join(os.path.dirname(page), code)).replace(os.sep, '/')
        if FILE.match(code):
            if path not in self.known and not any(end.endswith('/' + code) for end in self.ends):
                return f'no file {code}'
        elif FOLDER.match(code):
            # A submodule is a file for git
            known = path in self.folders or path in self.known or any(('/' + f + '/').endswith('/' + code)
                                                                      for f in self.folders)
            if not known:
                return f'no folder {code}'
        elif (test := TEST.match(code)) and not set(test[1].split('.')) <= self.words:
            return f'no test {code}'
        return None

def check(root):
    """What is wrong, one line each, and the number of pages read."""
    repository = Repository(root)
    front = read(root, 'README.md') if 'README.md' in repository.known else ''
    pages = [f for f in repository.files if is_page(f, front)]
    wrong = [f'{folder}: a main folder without a README' for folder, has in main_folders(repository.files) if not has]
    for page in pages:
        text = read(root, page)
        lines = text.count('\n')
        if os.path.basename(page) == 'README.md' and lines > README:
            wrong.append(f'{page}: {lines} lines, a README holds {README} at most')
        for number, line in enumerate(text.split('\n'), 1):
            if len(line) > LINE:
                wrong.append(f'{page}:{number}: a line of {len(line)} characters, {LINE} at most')
        for number, line in prose(text):
            reasons = [repository.link(page, a or b) for a, b in LINK.findall(line)]
            if page not in ELSEWHERE:
                reasons += [repository.name(page, code) for code in CODE.findall(line)]
            wrong += [f'{page}:{number}: {reason}' for reason in reasons if reason]
    # The witness: a repository whose pages were not found is not a good one
    if not pages:
        wrong.append('no page found')
    return wrong, len(pages)

def main(arguments):
    if len(arguments) != 1:
        print('usage: python3 -I check_readmes.py <source folder>')
        return 2
    wrong, pages = check(os.path.abspath(arguments[0]))
    for line in wrong:
        print(f'FAIL {line}')
    print(f'readmes: {"wrong" if wrong else "right"}, {pages} pages read')
    return 1 if wrong else 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
