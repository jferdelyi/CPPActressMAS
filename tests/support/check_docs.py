#!/usr/bin/env python3
# check_docs.py - the reference of CAM (docs/Doxyfile.in), generated in a temporary folder and read back. It fails on a
# warning of Doxygen (a @snippet that no file holds, a @param that is not one, a tag it does not know), on a public or
# protected entry without a comment, and on a function that a program calls without a usage (@snippet). The functions
# marked @machinery, or members of a class marked so, run behind those: a comment is enough. A constructor, a destructor
# and an operator need no usage; the overloads of a function share theirs. It also compares the reference with API.md, the
# public API on one page: that page names every function a program calls and every setting (the public fields of a class
# whose name ends in Config, Options or Rights), and no function that the headers do not have.
# No page may show the source folder, a path of the machine that made it. With a folder of pages, a reference that passes
# is kept there, in HTML, to be published.
# Each of these functions is also called by a test: in tests/ or transports/tests/, by a file that names its class.
# Another version of Doxygen warns of other things: without this one, the check is skipped (exit code 77).
# Usage: python3 -I check_docs.py <source folder> [doxygen] [folder of pages]
import os, re, shutil, subprocess, sys, tempfile
import xml.etree.ElementTree as ET

VERSION = '1.18.0'
SKIPPED = 77
# The compounds that hold entries of the interface; the others are pages, folders and groups
COMPOUNDS = ('class', 'struct', 'union', 'namespace', 'file', 'concept')
# Called by the language, not by a name: a loop over a range, the hash of a key
IMPLICIT = ('begin', 'end', 'hash')
# The classes through which a test meets a class it does not name
SEEN_AS = {'Space': ('Space', 'Grid', 'Plane'), 'Picture': ('picture',)}
DESCRIPTIONS = ('briefdescription', 'detaileddescription', 'inbodydescription')

def text(element):
    return ''.join(element.itertext()).strip() if element is not None else ''

def has_comment(entry):
    return any(text(entry.find(d)) for d in DESCRIPTIONS)

def is_machinery(entry):
    return any(x.get('id', '').startswith('machinery') for d in DESCRIPTIONS if entry.find(d) is not None
               for x in entry.find(d).iter('xrefsect'))

def needs_no_usage(name, compound):
    """A constructor, a destructor, an operator."""
    return name.startswith(('operator', '~')) or name == compound.split('<')[0].strip().split('::')[-1]

def read_reference(folder):
    """The entries without a comment, as (name, place), and the functions called by name: (place, has a usage)."""
    bare, functions, seen = [], {}, set()
    for file in sorted(f for f in os.listdir(folder) if f.endswith('.xml')):
        for compound in ET.parse(os.path.join(folder, file)).getroot().iter('compounddef'):
            if compound.get('kind') not in COMPOUNDS or compound.get('prot') == 'private':
                continue
            owner = text(compound.find('compoundname'))
            if compound.get('kind') in ('class', 'struct', 'union', 'concept') and not has_comment(compound):
                bare.append((owner, place(compound)))
            for member in compound.iter('memberdef'):
                if member.get('prot') == 'private' or member.get('id') in seen:
                    continue
                seen.add(member.get('id'))
                name = text(member.find('name'))
                full = text(member.find('qualifiedname')) or name
                if not has_comment(member):
                    bare.append((full, place(member)))
                if member.get('kind') != 'function' or needs_no_usage(name, owner):
                    continue
                if is_machinery(compound) or is_machinery(member):
                    continue
                where, used = functions.get(full, (place(member), False))
                functions[full] = (where, used or next(member.iter('programlisting'), None) is not None)
    return bare, functions

def read_names(folder):
    """The name of every function and macro of the reference, whoever calls it."""
    names = set()
    for file in sorted(f for f in os.listdir(folder) if f.endswith('.xml')):
        for member in ET.parse(os.path.join(folder, file)).getroot().iter('memberdef'):
            if member.get('kind') in ('function', 'define') and member.get('prot') != 'private':
                names.add(text(member.find('name')))
    return names

def read_settings(folder):
    """The fields a program sets: their full name, and where."""
    settings = {}
    for file in sorted(f for f in os.listdir(folder) if f.endswith('.xml')):
        for compound in ET.parse(os.path.join(folder, file)).getroot().iter('compounddef'):
            if not text(compound.find('compoundname')).endswith(('Config', 'Options', 'Rights')):
                continue
            for member in compound.iter('memberdef'):
                if member.get('kind') == 'variable' and member.get('prot') == 'public':
                    settings[text(member.find('qualifiedname'))] = (place(member), True)
    return settings

def read_transports(root):
    """The names that the headers of transports/ declare with a parenthesis: they are not in the reference."""
    names = set()
    for folder, _, files in os.walk(os.path.join(root, 'transports')):
        for file in files:
            if file.endswith('.h'):
                with open(os.path.join(folder, file), encoding='utf-8') as f:
                    names.update(re.findall(r'^\s[^*/]*?\b(\w+)\(', f.read(), flags=re.M))
    return names

def compare_page(page, entries, names):
    """What API.md forgets of these functions and settings, and the functions it names that do not exist: each one is
    named in code, as `send`, `send(id)` or `m_turns`."""
    page = re.sub(r'```.*?```', '', page, flags=re.S)
    code = [c for c in re.findall(r'`([^`]+)`', page)]
    words = set(word for c in code for word in re.findall(r'\w+', c))
    called = set(name for c in code for name in re.findall(r'(\w+)(?:<\w+>)?\(', c))
    lines = [f'FAIL {where}: {name} is not on API.md' for name, (where, _) in sorted(entries.items())
             if name.split('::')[-1] not in words]
    return lines + [f'FAIL API.md: no function {name} in the reference' for name in sorted(called - names)]

def place(entry):
    location = entry.find('location')
    return f'{location.get("file")}:{location.get("line")}' if location is not None else '?'

def read_tests(root):
    """The text of the tests, without their comments."""
    texts = []
    for start in ('tests', os.path.join('transports', 'tests')):
        for folder, _, files in os.walk(os.path.join(root, start)):
            for file in files:
                if file.endswith(('.cpp', '.hpp')):
                    with open(os.path.join(folder, file), encoding='utf-8') as f:
                        texts.append(re.sub(r'//.*', '', f.read()))
    return texts

def find_untested(functions, texts):
    """The functions that no test calls. Two functions of the same name are told apart by their class, which the file
    names too: Grid::free_beside is not tested by a file that knows no grid."""
    lines = []
    for name, (where, _) in sorted(functions.items()):
        *owners, short = re.sub(r'<.*?>', '', name).replace(' ', '').split('::')
        if short in IMPLICIT:
            continue
        owner = owners[-1] if owners and owners[-1][:1].isupper() else ''
        call = re.compile(rf'\b{short}\s*(<[^;(){{}}]*>)?\s*\(')
        known = re.compile('|'.join(rf'\b{o}' for o in SEEN_AS.get(owner, (owner,))))
        if not any(call.search(t) and known.search(t) for t in texts):
            lines.append(f'FAIL {where}: {name} is called by no test')
    return lines

def generate(root, doxygen, output):
    """The warnings of Doxygen, the folder of its XML and the one of its pages."""
    with open(os.path.join(root, 'docs', 'Doxyfile.in'), encoding='utf-8') as f:
        settings = f.read().replace('@CAM_DOCS_ROOT@', root).replace('@CAM_DOCS_OUTPUT@', output)
    path = os.path.join(output, 'Doxyfile')
    with open(path, 'w', encoding='utf-8') as f:
        f.write(settings + '\nGENERATE_XML = YES\n')
    done = subprocess.run([doxygen, path], cwd=output, capture_output=True, text=True, encoding='utf-8')
    warnings = [line for line in done.stderr.splitlines() if 'warning:' in line or 'error:' in line]
    if done.returncode != 0 and not warnings:
        warnings.append(f'doxygen stopped with {done.returncode}')
    return warnings, os.path.join(output, 'xml'), os.path.join(output, 'html')

def find_folder(pages, root):
    """The pages that show the source folder, one line each."""
    lines, read = [], 0
    for folder, _, files in os.walk(pages):
        for file in sorted(f for f in files if f.endswith(('.html', '.js'))):
            read += 1
            with open(os.path.join(folder, file), encoding='utf-8') as f:
                if root in f.read():
                    lines.append(f'FAIL {file} shows the folder {root}')
    # The witness: pages that were not read hide nothing
    return sorted(lines) if read else ['FAIL no page read in the reference']

def report(warnings, bare, functions):
    """What is wrong, one line each."""
    lines = [f'FAIL {w}' for w in warnings]
    lines += [f'FAIL {where}: {name} has no comment' for name, where in bare]
    lines += [f'FAIL {where}: {name} has no usage (@snippet)' for name, (where, used) in sorted(functions.items())
              if not used]
    # The witness: a reference that was not read is not a good one
    if not functions:
        lines.append('FAIL no function read in the reference')
    return lines

def main(arguments):
    if not 1 <= len(arguments) <= 3:
        print('usage: python3 -I check_docs.py <source folder> [doxygen] [folder of pages]')
        return 2
    root, doxygen = os.path.abspath(arguments[0]), (arguments[1:] or ['doxygen'])[0]
    kept = arguments[2] if len(arguments) == 3 else None
    if kept and os.path.exists(kept):
        print(f'docs: {kept} exists already')
        return 2
    try:
        found = subprocess.run([doxygen, '--version'], capture_output=True, text=True).stdout.split()[:1]
    except OSError:
        found = []
    if found != [VERSION]:
        print(f'docs: skipped, Doxygen {VERSION} asked, {found[0] if found else "none"} found')
        return SKIPPED
    with tempfile.TemporaryDirectory() as output:
        warnings, xml, pages = generate(root, doxygen, output)
        bare, functions = read_reference(xml)
        names = read_names(xml) | read_transports(root)
        with open(os.path.join(root, 'API.md'), encoding='utf-8') as f:
            page = f.read()
        settings = read_settings(xml)
        lines = report(warnings, bare, functions) + find_folder(pages, root)
        lines += compare_page(page, functions | settings, names) + find_untested(functions, read_tests(root))
        if not settings:  # the witness, as for the functions
            lines.append('FAIL no setting read in the reference')
        if kept and not lines:
            shutil.copytree(pages, kept)
    print('\n'.join(lines + [f'docs: {len(functions)} functions and {len(settings)} settings read, {"wrong" if lines else "all with a usage, a test and on API.md"}']))
    return 1 if lines else 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
