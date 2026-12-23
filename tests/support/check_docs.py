#!/usr/bin/env python3
# check_docs.py - the reference of CAM (docs/Doxyfile.in), generated in a temporary folder and read back. It fails on a
# warning of Doxygen (a @snippet that no file holds, a @param that is not one, a tag it does not know), on a public or
# protected entry without a comment, and on a function that a program calls without a usage (@snippet). The functions
# marked @machinery, or members of a class marked so, run behind those: a comment is enough. A constructor, a destructor
# and an operator need no usage; the overloads of a function share theirs.
# Another version of Doxygen warns of other things: without this one, the check is skipped (exit code 77).
# Usage: python3 -I check_docs.py <source folder> [doxygen]
import os, subprocess, sys, tempfile
import xml.etree.ElementTree as ET

VERSION = '1.18.0'
SKIPPED = 77
# The compounds that hold entries of the interface; the others are pages, folders and groups
COMPOUNDS = ('class', 'struct', 'union', 'namespace', 'file', 'concept')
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

def place(entry):
    location = entry.find('location')
    return f'{location.get("file")}:{location.get("line")}' if location is not None else '?'

def generate(root, doxygen, output):
    """The warnings of Doxygen, and the folder of its XML."""
    with open(os.path.join(root, 'docs', 'Doxyfile.in'), encoding='utf-8') as f:
        settings = f.read().replace('@CAM_DOCS_ROOT@', root).replace('@CAM_DOCS_OUTPUT@', output)
    path = os.path.join(output, 'Doxyfile')
    with open(path, 'w', encoding='utf-8') as f:
        f.write(settings + '\nGENERATE_HTML = NO\nGENERATE_XML = YES\n')
    done = subprocess.run([doxygen, path], cwd=output, capture_output=True, text=True, encoding='utf-8')
    warnings = [line for line in done.stderr.splitlines() if 'warning:' in line or 'error:' in line]
    if done.returncode != 0 and not warnings:
        warnings.append(f'doxygen stopped with {done.returncode}')
    return warnings, os.path.join(output, 'xml')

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
    if not 1 <= len(arguments) <= 2:
        print('usage: python3 -I check_docs.py <source folder> [doxygen]')
        return 2
    root, doxygen = os.path.abspath(arguments[0]), (arguments[1:] or ['doxygen'])[0]
    try:
        found = subprocess.run([doxygen, '--version'], capture_output=True, text=True).stdout.split()[:1]
    except OSError:
        found = []
    if found != [VERSION]:
        print(f'docs: skipped, Doxygen {VERSION} asked, {found[0] if found else "none"} found')
        return SKIPPED
    with tempfile.TemporaryDirectory() as output:
        warnings, xml = generate(root, doxygen, output)
        bare, functions = read_reference(xml)
    lines = report(warnings, bare, functions)
    print('\n'.join(lines + [f'docs: {len(functions)} functions read, {"wrong" if lines else "all with a usage"}']))
    return 1 if lines else 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
