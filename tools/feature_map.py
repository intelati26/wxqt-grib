#!/usr/bin/env python3
"""The feature map: every screen and every model as one row, in the shape of simplemodelviewer's docs/features.csv.

   python3 tools/feature_map.py --dump FILE [--baseline REF] [--out features.csv]

Columns: Page, Feature, What it does, Stands, Where in the app, Source files, Investigate?, Notes
  Stands:  Original      the original wX had it (the same class on its toolbar, or an original MAG model that has all its charts here)
           Extended      the original had it and something was added or lost (a rewritten screen, or an original model with charts gone)
           New           not in the original
  Rows:    one per toolbar screen (tools/station_audit.py) and one per model (tools/mag_tree.py and the model text).
  Investigate? is filled where an audit found something: a class with several doors, screens sharing data, a screen the scan could not follow,
           a model with no chart dump, an original model that lost charts.
The --dump is the program's chart list (WXQT_CHARTS_DUMP='*', see tools/mag_tree.py --run). Run from the repository root. Nothing is changed in the source.
"""
import argparse, csv, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import station_audit as sa
import mag_tree as mt

MODELS = 'src/gfs/GfsBuiltInModels.cpp'


def model_texts():
    text = sa.read(MODELS)
    out = {}
    for m in re.finditer(r'\{"([^"]+)",\s*R"MODEL\((.*?)\)MODEL"\}', text, re.S):
        body = m.group(2)
        def field(name):
            f = re.search(r'^' + name + r'\s*=\s*(.*)$', body, re.M)
            return f.group(1).strip() if f else ''
        out[m.group(1)] = {'label': field('label'), 'group': field('group'), 'kind': field('kind')}
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dump', required=True)
    ap.add_argument('--baseline', default='cdb0bca')
    ap.add_argument('--out', default='features.csv')
    a = ap.parse_args()

    rows = []
    # ---- screens
    base = sa.screens(sa.git_show(a.baseline, sa.TOOLBAR))
    base_classes = {r['class'] for r in base if r['class']}
    base_icons = {r['icon'] for r in base if not r['icon'].startswith('baseline_')}
    group_of = sa.groups(sa.read(sa.GROUPS))
    now = sa.screens(sa.read(sa.TOOLBAR))
    seen, by_class = {}, {}
    for r in now:
        seen[r['icon']] = seen.get(r['icon'], 0) + 1
        r['id'] = r['icon'] if seen[r['icon']] == 1 else f"{r['icon']}#{seen[r['icon']]}"
        by_class.setdefault(r['class'], []).append(r)
    for r in now:
        cls = r['class']
        stands = 'Original' if cls in base_classes else ('Extended' if r['icon'] in base_icons else 'New')
        src = sa.source_of(cls)
        files = ';'.join(p for p in (src, src[:-4] + '.h' if src else '') if p and os.path.exists(p))
        flags = []
        if cls and len(by_class[cls]) > 1:
            flags.append(f'{len(by_class[cls])} toolbar doors to {cls}')
        if not cls:
            flags.append('class not found by the scan')
        rows.append({'Page': group_of.get(r['id'], 'Other'), 'Feature': r['tooltip'].split(',')[0].split(' (')[0][:70], 'What it does': r['tooltip'],
                     'Stands': stands, 'Where in the app': 'Toolbar', 'Source files': files, 'Investigate?': '; '.join(flags),
                     'Notes': 'icon ' + r['id'] if stands != 'New' else ''})
    # ---- models
    orig, now_charts = mt.original(a.baseline), mt.current(a.dump)
    text = model_texts()
    standing = {}   # this program's model -> the original models it stands for
    for om, ours in mt.STANDS_FOR.items():
        for m in ours:
            standing.setdefault(m, []).append(om)
    for model in sorted(now_charts):
        charts = now_charts[model]
        info = text.get(model, {})
        oms = standing.get(model, [])
        ids = set(charts)
        origids = {i for om in oms for i, _ in orig.get(om, {'charts': []})['charts']}
        lost = origids - ids
        if oms:
            stands = 'Extended' if lost else 'Original'
        else:
            stands = 'New'
        flags = []
        if lost:
            flags.append(f'{len(lost)} of the original {"/".join(oms)} charts are not here')
        rows.append({'Page': 'Models' + (' / ' + info['group'] if info.get('group') else ''), 'Feature': model,
                     'What it does': info.get('label', ''), 'Stands': stands, 'Where in the app': 'Model Viewer',
                     'Source files': MODELS, 'Investigate?': '; '.join(flags),
                     'Notes': f'{len(charts)} charts' + (f'; stands for the original {", ".join(oms)} ({len(origids & ids)}/{len(origids)} charts kept)' if oms else '')})
    # originals this program has no model for
    for om, o in orig.items():
        if not mt.STANDS_FOR.get(om) and o['charts']:
            rows.append({'Page': 'Models / original, gone', 'Feature': om, 'What it does': f"{len(o['charts'])} charts, {len(o['sectors'])} sectors in the original",
                         'Stands': 'Original', 'Where in the app': 'not present', 'Source files': '', 'Investigate?': 'the original had it; no model here stands for it', 'Notes': ''})
    fields = ['Page', 'Feature', 'What it does', 'Stands', 'Where in the app', 'Source files', 'Investigate?', 'Notes']
    with open(a.out, 'w', newline='', encoding='utf-8-sig') as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        w.writerows(rows)
    counts = {}
    for r in rows:
        counts[(r['Page'].split(' /')[0] if r['Page'].startswith('Models') else 'Screens', r['Stands'])] = counts.get((r['Page'].split(' /')[0] if r['Page'].startswith('Models') else 'Screens', r['Stands']), 0) + 1
    print(f'{len(rows)} rows to {a.out}')
    for k in sorted(counts):
        print(f'  {k[0]:<8} {k[1]:<9} {counts[k]}')


if __name__ == '__main__':
    main()
