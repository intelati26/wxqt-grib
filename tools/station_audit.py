#!/usr/bin/env python3
"""The stations: every screen on the toolbar, what class opens it, what it was in the original, and which screens overlap (the station audit).

   python3 tools/station_audit.py [--baseline REF] [--csv FILE] [--report FILE]

`status` is original (that class was opened from the toolbar at REF), icon (not that class, but an icon (not a generic Material one) the original's toolbar had: the screen was likely rewritten or shares a button) or new.
A screen is a `routeItems.emplace_back(icon, tooltip, lambda)` in src/ui/Toolbar.cpp. The class that opens it is read from the lambda (`new X{...}`,
`X::openLatest(...)`, or a `launchX()` that Toolbar.cpp defines and that does one of those). Per screen the report gives:
  - status: "original" when that class was opened from the toolbar at REF (default cdb0bca, the original author's last commit), else "new"
  - its group in the toolbar (ToolbarGroups.cpp)
  - the data it reads: the web addresses written in the class's own source file (host and the first two parts of the path)
and then the overlaps, the three lists of overview-outlook-merge.md ("in both / only in A / only in B") started for you:
  - SAME CLASS: several screens opened by one class (the master map has many doors)
  - SHARED DATA: screens whose source files read the same address (a likely duplicate of work)
Nothing is changed in the source. What this cannot see: data a screen gets through a helper class (the address is written elsewhere), and screens
opened by something other than the toolbar.
"""
import argparse, csv, os, re, subprocess, sys
from collections import defaultdict

TOOLBAR = 'src/ui/Toolbar.cpp'
GROUPS = 'src/ui/ToolbarGroups.cpp'


def git_show(ref, path):
    r = subprocess.run(['git', 'show', f'{ref}:{path}'], capture_output=True, text=True)
    return r.stdout if r.returncode == 0 else ''


def read(path):
    return open(path, encoding='utf-8', errors='replace').read()


def split_args(s):
    """the top-level arguments of a call's text, respecting quotes, brackets and braces"""
    args, depth, cur, q, esc = [], 0, '', None, False
    for ch in s:
        if q:
            cur += ch
            if esc:
                esc = False
            elif ch == '\\':
                esc = True
            elif ch == q:
                q = None
            continue
        if ch in '"\'':
            q = ch
            cur += ch
        elif ch in '([{':
            depth += 1
            cur += ch
        elif ch in ')]}':
            depth -= 1
            cur += ch
        elif ch == ',' and depth == 0:
            args.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        args.append(cur.strip())
    return args


def calls(text):
    """the argument text of every routeItems.emplace_back( ... ) with balanced parentheses (a line that is a comment is not read)"""
    text = '\n'.join(l for l in text.split('\n') if not l.lstrip().startswith('//'))
    out = []
    for m in re.finditer(r'routeItems\.emplace_back\(', text):
        i, depth, q, esc = m.end(), 1, None, False
        while i < len(text) and depth:
            ch = text[i]
            if q:
                if esc:
                    esc = False
                elif ch == '\\':
                    esc = True
                elif ch == q:
                    q = None
            elif ch in '"\'':
                q = ch
            elif ch == '(':
                depth += 1
            elif ch == ')':
                depth -= 1
            i += 1
        out.append(text[m.end():i - 1])
    loop = re.search(r'for \(const int day : \{([^}]*)\}\)', text)
    if loop:   # the day loop: one entry per day, the icon and name made from it
        days = [d.strip() for d in loop.group(1).split(',')]
        expanded = []
        for c in out:
            if 'To::string(day)' in c:
                for d in days:
                    label = '4-8' if d == '48' else d
                    expanded.append(re.sub(r'\(day == 48 \? "4-8" : To::string\(day\)\)', '"%s"' % label, c).replace('To::string(day)', '"%s"' % d))
            else:
                expanded.append(c)
        out = expanded
    return out


def literal(expr):
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', expr)
    return ''.join(parts) if parts else expr


def launchers(text):
    """launchName -> body, for `void Toolbar::launchName(...) {` / `ModelScreen * Toolbar::launchName(...) {`"""
    out = {}
    for m in re.finditer(r'\bToolbar::(launch\w+)\s*\([^)]*\)\s*\{', text):
        i, depth = m.end(), 1
        while i < len(text) and depth:
            depth += {'{': 1, '}': -1}.get(text[i], 0)
            i += 1
        out[m.group(1)] = text[m.end():i - 1]
    return out


def target(body, launch, seen=()):
    m = re.search(r'\bnew\s+(\w+)\s*[{(]', body)
    if m:
        return m.group(1)
    m = re.search(r'\b([A-Z]\w+)::(?:open\w*|show\w*)\s*\(', body)
    if m:
        return m.group(1)
    for l in re.findall(r'\b(launch\w+)\s*\(', body):
        if l in launch and l not in seen:
            t = target(launch[l], launch, seen + (l,))
            if t:
                return t
    return ''


def screens(text):
    launch = launchers(text)
    rows = []
    for c in calls(text):
        a = split_args(c)
        if len(a) < 3:
            continue
        body = ', '.join(a[2:])
        rows.append({'icon': literal(a[0]), 'tooltip': literal(a[1]), 'class': target(body, launch)})
    return rows


def groups(text):
    """icon id -> group name, from ToolbarGroups::builtIn"""
    out = {}
    consts = dict(re.findall(r'const string (\w+)\{"([^"]*)"\}', text))
    block = re.search(r'builtIn\(\)\s*\{.*?static const[^{]*\{(.*?)\};\s*return all', text, re.S)
    if not block:
        return out
    for gm in re.finditer(r'\{\s*([A-Za-z]\w*|"[^"]+")\s*,\s*\{(.*?)\}\}', block.group(1), re.S):
        name = consts.get(gm.group(1), gm.group(1).strip('"'))
        for i in re.findall(r'"([^"]+)"', gm.group(2)):
            out[i] = name
    return out


def source_of(cls):
    for root, _, names in os.walk('src'):
        if cls + '.cpp' in names:
            return os.path.join(root, cls + '.cpp')
    return ''


def addresses(path):
    keys = set()
    if not path:
        return keys
    for u in re.findall(r'"(https?://[^"\s]+)', read(path)):
        u = re.sub(r'\{[^}]*\}', '', u).split('?')[0]
        m = re.match(r'https?://([^/]+)((?:/[^/]*){0,2})', u)
        if m:
            keys.add(m.group(1) + m.group(2).rstrip('/'))
    return keys


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--baseline', default='cdb0bca')
    ap.add_argument('--csv')
    ap.add_argument('--report')
    a = ap.parse_args()
    now = screens(read(TOOLBAR))
    base = screens(git_show(a.baseline, TOOLBAR))
    base_classes = {r['class'] for r in base if r['class']}
    base_icons = {r['icon'] for r in base if not r['icon'].startswith('baseline_')}   # an icon (not a generic Material one) the original's toolbar had: the screen may have been rewritten under another class (soundings, the model viewer)
    # the same ids the program makes: a repeated icon gets #2, #3 ...
    seen = defaultdict(int)
    group_of = groups(read(GROUPS))
    for r in now:
        seen[r['icon']] += 1
        r['id'] = r['icon'] if seen[r['icon']] == 1 else f"{r['icon']}#{seen[r['icon']]}"
        r['group'] = group_of.get(r['id'], 'Other')
        r['status'] = 'original' if r['class'] in base_classes else ('icon' if r['icon'] in base_icons else 'new')
        r['urls'] = addresses(source_of(r['class']))
    out = [f'STATION AUDIT: {len(now)} screens on the toolbar now, original ({a.baseline}) {len(base_classes)} classes opened from it', '']
    n_new = sum(1 for r in now if r['status'] == 'new')
    n_orig = sum(1 for r in now if r['status'] == 'original')
    n_icon = sum(1 for r in now if r['status'] == 'icon')
    out.append(f"{n_orig} screens open a class the original's toolbar opened; {n_icon} more share an icon it had (a rewritten or shared button); {n_new} are new.")
    out.append('')
    by_group = defaultdict(list)
    for r in now:
        by_group[r['group'] or '(no group)'].append(r)
    for g, rs in by_group.items():
        out.append(g.upper())
        for r in rs:
            out.append(f"  {r['status']:<8} {r['class'] or '?':<26} {r['tooltip'][:80]}")
        out.append('')
    by_class = defaultdict(list)
    for r in now:
        if r['class']:
            by_class[r['class']].append(r)
    out.append('SAME CLASS, SEVERAL DOORS')
    for cls, rs in sorted(by_class.items(), key=lambda kv: -len(kv[1])):
        if len(rs) > 1:
            out.append(f'  {cls} ({len(rs)})')
            out += [f"      {r['tooltip'][:90]}" for r in rs]
    out += ['', 'SHARED DATA: different classes whose own source reads the same address']
    pairs = defaultdict(set)
    classes = list(by_class)
    for i, c1 in enumerate(classes):
        for c2 in classes[i + 1:]:
            shared = by_class[c1][0]['urls'] & by_class[c2][0]['urls']
            if shared:
                pairs[(c1, c2)] = shared
    for (c1, c2), shared in sorted(pairs.items(), key=lambda kv: -len(kv[1])):
        out.append(f"  {c1} + {c2}: " + ', '.join(sorted(shared)[:3]) + (f' (+{len(shared) - 3})' if len(shared) > 3 else ''))
    no_class = [r for r in now if not r['class']]
    out += ['', f'NOT READ ({len(no_class)}): a lambda the scan could not follow to a class']
    out += [f"  {r['tooltip'][:90]}" for r in no_class]
    text = '\n'.join(out) + '\n'
    (open(a.report, 'w').write(text) if a.report else sys.stdout.write(text))
    if a.csv:
        with open(a.csv, 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['id', 'group', 'status', 'class', 'tooltip', 'addresses'])
            for r in now:
                w.writerow([r['id'], r['group'], r['status'], r['class'], r['tooltip'], ';'.join(sorted(r['urls']))])


if __name__ == '__main__':
    main()
