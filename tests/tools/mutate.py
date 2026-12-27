#!/usr/bin/env python3
# mutate.py - the mutations of the repository (tests/mutations.toml): each one changes one exact text of one file in a
# copy of the repository and runs its test command there. A mutation is caught when the command fails and names a test
# that failed; a command that fails without naming one (the compiler refused the mutated code) proves nothing.
#
# The copy holds the files git tracks, those of the submodules (ThirdParty/) and the untracked ones it does not ignore,
# in a work folder outside the repository, which is never written. Each test command first runs once on the copy as it
# is and must pass. Then each mutation is applied, its command run under a timeout (its processes stopped beyond), and
# the file put back. make compares the dates of the files to the second: a file is written only in a second later than
# the last command, so that the build always sees it changed. The build folders of the copy serve every mutation.
#
# With --applies, nothing is copied nor run: each mutation must still apply to the repository (its file exists, its
# old text occurs exactly once, its id is unique), so that the gate keeps the list in step with the code.
#
# One line per mutation: CAUGHT (with the tests that failed), MISSED, NO TEST FAILED, NOT APPLIED or TIMEOUT, then the
# share caught. Exit 0 when every mutation is caught (or applies), 1 otherwise, 2 when the run cannot start.
# Usage: python3 -I mutate.py --work <new folder> <repository> <mutations file> [--timeout <seconds>] [--only <ids>]
#        python3 -I mutate.py --applies <repository> <mutations file>
import os, re, shutil, signal, subprocess, sys, time, tomllib

FIELDS = ('id', 'file', 'old', 'new', 'test')
# Where Cargo builds: shared with the repository, it would serve it a program built on the mutated code
BUILD_FOLDERS = ('CARGO_TARGET_DIR', 'CARGO_BUILD_TARGET_DIR')
# A test that failed, by name: CTest (its line and its summary), cargo test, unittest
FAILED = (re.compile(r'Test +#\d+: +(\S+) .*\*\*\*(Failed|Timeout|Exception)'),
          re.compile(r'^\s*\d+ - (\S+) \((Failed|Timeout|SEGFAULT|Subprocess aborted|Exception)'),
          re.compile(r'^test (\S+) \.\.\. FAILED$'),
          re.compile(r'^(?:FAIL|ERROR): (\w+) \('))
# The stand-in unittest makes for a module it cannot import names no test
NO_TEST = re.compile(r'unittest\.loader\._FailedTest')
USAGE = ('usage: python3 -I mutate.py --work <new folder> <repository> <mutations file> [--timeout <seconds>] '
         '[--only <ids>]\n       python3 -I mutate.py --applies <repository> <mutations file>')

def fail(message):
    """The run cannot start: the reason, exit 2."""
    print(f'mutate.py: {message}', file=sys.stderr)
    sys.exit(2)

def load(path):
    """The mutations of the file, each a dict of FIELDS; exits with the reason when one is not well formed."""
    with open(path, 'rb') as f:
        mutations = tomllib.load(f).get('mutation', [])
    seen = set()
    for number, mutation in enumerate(mutations, 1):
        missing = [k for k in FIELDS if not isinstance(mutation.get(k), str)]
        if missing or set(mutation) - set(FIELDS):
            fail(f'{path}: mutation {number}: fields {", ".join(FIELDS)}, each a text')
        if mutation['id'] in seen or mutation['old'] == mutation['new'] or not mutation['old']:
            fail(f'{path}: mutation {mutation["id"]}: id used twice, or old empty or equal to new')
        if os.path.isabs(mutation['file']) or '..' in mutation['file'].split('/'):
            fail(f'{path}: mutation {mutation["id"]}: the file is a path from the root of the repository')
        seen.add(mutation['id'])
    if not mutations:
        fail(f'{path}: no mutation')
    return mutations

def why_not(root, mutation):
    """None if the mutation applies to the files under root, else the reason."""
    path = os.path.join(root, mutation['file'])
    if not os.path.isfile(path):
        return 'no such file'
    with open(path, encoding='utf-8') as f:
        count = f.read().count(mutation['old'])
    return None if count == 1 else f'old text found {count} times'

def git_files(root, *options):
    out = subprocess.run(['git', 'ls-files', '-z', *options], cwd=root, capture_output=True, check=True).stdout
    return [f for f in out.decode('utf-8').split('\0') if f]

def copy_checkout(root, copy):
    """The files of the checkout into copy, dated now: a build of the copy never takes them for older outputs."""
    files = set(git_files(root, '--cached', '--recurse-submodules'))
    files |= set(git_files(root, '--others', '--exclude-standard'))
    for name in sorted(files):
        source, target = os.path.join(root, name), os.path.join(copy, name)
        if not os.path.lexists(source) or os.path.isdir(source):
            continue
        os.makedirs(os.path.dirname(target), exist_ok=True)
        if os.path.islink(source):
            os.symlink(os.readlink(source), target)
        else:
            shutil.copyfile(source, target)
            shutil.copymode(source, target)
    return len(files)

def environment(copy):
    """The environment of the commands: neither git (what a hook exports) nor Cargo is led out of the copy."""
    env = {k: v for k, v in os.environ.items() if not k.startswith('GIT_')}
    env.update({k: os.path.join(copy, 'target') for k in BUILD_FOLDERS if k in env})
    return env

def run(command, cwd, timeout):
    """The exit code (None past the timeout, its processes stopped) and the output of a command run by /bin/sh."""
    process = subprocess.Popen(command, shell=True, cwd=cwd, env=environment(cwd), stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True, errors='replace', start_new_session=True)
    try:
        out, _ = process.communicate(timeout=timeout)
        return process.returncode, out
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        out, _ = process.communicate()
        return None, out

def failed_tests(output):
    names = []
    for line in output.splitlines():
        for pattern in FAILED:
            if (match := pattern.search(line)) and not NO_TEST.search(line) and match.group(1) not in names:
                names.append(match.group(1))
    return names

def next_second():
    """Waits for the next whole second, so that what is written next is dated after all that was built."""
    time.sleep(1.0 - time.time() % 1.0 + 0.01)

def mutate(copy, mutation, timeout):
    """The verdict of one mutation on the copy, and what it shows."""
    path = os.path.join(copy, mutation['file'])
    with open(path, encoding='utf-8', newline='') as f:
        original = f.read()
    next_second()
    with open(path, 'w', encoding='utf-8', newline='') as f:
        f.write(original.replace(mutation['old'], mutation['new'], 1))
    try:
        code, output = run(mutation['test'], copy, timeout)
    finally:
        next_second()
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(original)
    if code is None:
        return 'TIMEOUT', f'past {timeout:g} s'
    if code == 0:
        return 'MISSED', ''
    names = failed_tests(output)
    if names:
        return 'CAUGHT', ', '.join(names)
    lines = [l for l in output.splitlines() if 'error' in l.lower()] or output.splitlines()[-3:]
    return 'NO TEST FAILED', f'exit {code}: ' + ' | '.join(l.strip() for l in lines[:3])

def main():
    args = sys.argv[1:]
    options = {}
    for name in ('--work', '--timeout', '--only'):
        if name in args:
            at = args.index(name)
            if at + 1 >= len(args):
                fail(USAGE)
            options[name] = args.pop(at + 1)
            args.pop(at)
    applies = '--applies' in args
    if applies:
        args.remove('--applies')
    if len(args) != 2 or applies == ('--work' in options):
        print(USAGE, file=sys.stderr)
        return 2
    root, mutations = os.path.abspath(args[0]), load(args[1])
    if '--only' in options:
        wanted = options['--only'].split(',')
        mutations = [m for m in mutations if m['id'] in wanted]
        if len(mutations) != len(wanted):
            fail(f'--only: unknown ids among {options["--only"]}')

    if applies:
        problems = [(m, why_not(root, m)) for m in mutations]
        for mutation, reason in problems:
            if reason:
                print(f'NOT APPLIED  {mutation["id"]}  {mutation["file"]}: {reason}')
        bad = sum(1 for _, reason in problems if reason)
        print(f'mutations: {len(mutations)} read, {len(mutations) - bad} apply' + (f', {bad} do not' if bad else ''))
        return 1 if bad else 0

    work, timeout = os.path.abspath(options['--work']), float(options.get('--timeout', '900'))
    if (work + os.sep).startswith(root + os.sep):
        fail(f'--work: {work} is inside the repository')
    if os.path.exists(work) and os.listdir(work):
        fail(f'--work: {work} is not empty')
    copy = os.path.join(work, 'repository')
    print(f'copy: {copy_checkout(root, copy)} files into {copy}', flush=True)

    commands = list(dict.fromkeys(m['test'] for m in mutations))
    for number, command in enumerate(commands, 1):
        code, output = run(command, copy, timeout)
        if code != 0:
            print(output[-3000:], file=sys.stderr)
            fail(f'test command {number} of {len(commands)} fails on the copy as it is (exit {code}): {command}')
        print(f'intact: test command {number} of {len(commands)} passes', flush=True)

    counts = {}
    for mutation in mutations:
        reason = why_not(copy, mutation)
        verdict, detail = ('NOT APPLIED', reason) if reason else mutate(copy, mutation, timeout)
        counts[verdict] = counts.get(verdict, 0) + 1
        print(f'{verdict:<14} {mutation["id"]:<5} {mutation["file"]}' + (f'  ({detail})' if detail else ''), flush=True)
    caught = counts.get('CAUGHT', 0)
    summary = ', '.join(f'{n} {v.lower()}' for v, n in sorted(counts.items()))
    print(f'mutations: {len(mutations)}, {summary}; caught {100 * caught / len(mutations):.1f} %')
    return 0 if caught == len(mutations) else 1

if __name__ == '__main__':
    sys.exit(main())
