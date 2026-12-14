#!/usr/bin/env python3
"""Every kept preference of the program, where it is set and where it is read (the settings audit of simplemodelviewer-differences-sketch.txt).

   python3 tools/settings_audit.py [--src src] [--csv FILE] [--report FILE]

Reads the source for Utility::readPref / readPrefInt (a read), Utility::writePref / writePrefInt (a set) and a "label", "TOKEN", true|false (a PrefBool or
Switch: a switch the user sees, with its label), then lists per key: the files that read it, the files that set it, the label of every switch that carries it,
and the folders involved. The key is a string literal, or a name the same file defines as `const string name{"KEY"}` (a name from another file, or a key
built at run time such as "PREFIX" + id, is listed as a dynamic key by its prefix where one is visible, else counted at the end).

The report says what the simplemodelviewer's settings inventory looked for:
  - the same key set from files in more than one folder ("set in several places")
  - the same key on more than one switch ("shown twice")
  - a key read in one folder and set in another (normal for a setting; listed so the chain can be checked)
  - a key only ever read (a default nobody can change) or only ever set (never read)
Nothing is changed in the source.
"""
import argparse, csv, os, re, sys
from collections import defaultdict

READ = re.compile(r'\b(?:Utility::)?readPref(?:Int)?\s*\(\s*([^,()]+?)\s*,')
WRITE = re.compile(r'\b(?:Utility::)?writePref(?:Int)?\s*\(\s*([^,()]+?)\s*,')
SWITCH = re.compile(r'("(?:[^"\\]|\\.)*")\s*,\s*("[A-Z][A-Z0-9_]+")\s*,\s*(?:true|false)\b')   # "label", "TOKEN", default: a PrefBool or a Switch
LITERAL = re.compile(r'^"((?:[^"\\]|\\.)*)"$')
CONST = re.compile(r'\b(?:const|constexpr)\s+(?:std::)?string\s+(\w+)\s*[{=]\s*"((?:[^"\\]|\\.)*)"')
DYN = re.compile(r'^"((?:[^"\\]|\\.)*)"\s*\+')


def files(src):
    for root, _, names in os.walk(src):
        for n in sorted(names):
            if n.endswith(('.cpp', '.h')):
                yield os.path.join(root, n)


def folder(path, src):
    rel = os.path.relpath(path, src)
    return rel.split(os.sep)[0] if os.sep in rel else '(top)'


def resolve(expr, consts, text):
    """a key from what stands in the call: a literal, a constant of this file, or 'PREFIX*' for "PREFIX" + x"""
    m = LITERAL.match(expr)
    if m:
        return m.group(1), False
    if expr in consts:
        return consts[expr], False
    m = DYN.match(expr)
    if m:
        return m.group(1) + '*', True
    return None, False


def scan(src):
    keys = defaultdict(lambda: {'read': set(), 'set': set(), 'labels': set(), 'dynamic': False})
    unknown = 0
    for path in files(src):
        text = open(path, encoding='utf-8', errors='replace').read()
        consts = dict(CONST.findall(text))
        rel = os.path.relpath(path, src)
        for pat, kind in ((READ, 'read'), (WRITE, 'set')):
            for m in pat.finditer(text):
                key, dyn = resolve(m.group(1), consts, text)
                if key is None:
                    unknown += 1
                    continue
                keys[key][kind].add(rel)
                keys[key]['dynamic'] |= dyn
        for m in SWITCH.finditer(text):
            label = LITERAL.match(m.group(1))
            key, dyn = resolve(m.group(2), consts, text)
            if key is None:
                unknown += 1
                continue
            keys[key]['set'].add(rel)
            keys[key]['labels'].add((label.group(1) if label else m.group(1)) + f' [{rel}]')
    return keys, unknown


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--src', default='src')
    ap.add_argument('--csv')
    ap.add_argument('--report')
    a = ap.parse_args()
    keys, unknown = scan(a.src)

    rows = []
    for key in sorted(keys):
        k = keys[key]
        sf = sorted({folder(os.path.join(a.src, p), a.src) for p in k['set']})
        rf = sorted({folder(os.path.join(a.src, p), a.src) for p in k['read']})
        rows.append({'key': key, 'dynamic': 'yes' if k['dynamic'] else '', 'set_in_folders': ';'.join(sf), 'read_in_folders': ';'.join(rf),
                     'set_files': ';'.join(sorted(k['set'])), 'read_files': ';'.join(sorted(k['read'])), 'switch_labels': ' | '.join(sorted(k['labels']))})
    if a.csv:
        with open(a.csv, 'w', newline='') as f:
            w = csv.DictWriter(f, fieldnames=list(rows[0]))
            w.writeheader()
            w.writerows(rows)

    out = [f'SETTINGS AUDIT: {len(rows)} keys ({sum(1 for r in rows if r["dynamic"])} built at run time), {unknown} calls whose key could not be read from the source', '']
    several = [r for r in rows if len(r['set_in_folders'].split(';')) > 1 and r['set_in_folders']]
    out.append(f'SET FROM MORE THAN ONE FOLDER ({len(several)}): one choice, several homes')
    for r in several:
        out.append(f"  {r['key']:<40} {r['set_in_folders']}")
    twice = [r for r in rows if r['switch_labels'].count(' | ') >= 1]
    out += ['', f'SHOWN ON MORE THAN ONE SWITCH ({len(twice)})']
    for r in twice:
        out.append(f"  {r['key']}")
        for lab in r['switch_labels'].split(' | '):
            out.append(f'      {lab}')
    never_set = [r for r in rows if not r['set_files'] and r['read_files'] and not r['dynamic']]
    never_read = [r for r in rows if r['set_files'] and not r['read_files'] and not r['dynamic']]
    out += ['', f'ONLY READ, NEVER SET ({len(never_set)}): a default nobody can change (or set by a form the scan cannot see)']
    out += [f"  {r['key']:<40} {r['read_in_folders']}" for r in never_set]
    out += ['', f'ONLY SET, NEVER READ ({len(never_read)}): a switch that changes nothing (or read by a name the scan cannot see)']
    out += [f"  {r['key']:<40} {r['set_in_folders']}" for r in never_read]
    text = '\n'.join(out) + '\n'
    (open(a.report, 'w').write(text) if a.report else sys.stdout.write(text))


if __name__ == '__main__':
    main()
