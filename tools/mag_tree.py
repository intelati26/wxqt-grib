#!/usr/bin/env python3
"""The original wX's model tree (NCEP's Model Analysis and Guidance, "MAG") set against this program's, from the code and the program, not by hand.

   python3 tools/mag_tree.py [--baseline REF] [--dump FILE | --run BINARY] [--brief] [--out FILE]

   --baseline REF   the git revision that is "the original" (default cdb0bca, the last commit of the original author, 2025-06-30)
   --dump FILE      the program's chart list, the lines "CHART model|group|id|label|..." that WXQT_CHARTS_DUMP='*' writes to stderr
   --run BINARY     make that list now: runs BINARY with QT_QPA_PLATFORM=offscreen (the dump is complete in about a minute; the program is then stopped)
   --brief          the models and their counts only, no chart lines
   --out FILE       write the tree here (default: standard output)

The original's side is read from the revision's source (src/models/UtilityModelNcepInterface.cpp: the model list, each model's sectors, parameters and
labels), so the tree follows whatever REF is. This program's side is the program's own chart list. A chart is "kept" when a model that stands for the
original one has a chart of the same id. The one hand-kept part is the table of which of this program's models stand for which original model (STANDS_FOR):
edit it when a model is added.
"""
import argparse, os, re, subprocess, sys, tempfile
from collections import defaultdict

SOURCE = 'src/models/UtilityModelNcepInterface.cpp'

# the original's model -> the names its arrays have in the source (sectors / params / labels), and this program's models that stand for it
ARRAYS = {   # model: (sectors, params, labels)
    'ESTOFS': ('Estofs', 'Estofs', 'Estofs'), 'FIREWX': ('Firewx', 'Firefx', 'Firefx'), 'GEFS-MEAN-SPRD': ('GefsMnsprd', 'GefsMnsprd', 'GefsMnsprd'),
    'GEFS-SPAG': ('GefsSpag', 'GefsSpag', 'GefsSpag'), 'GFS': ('Gfs', 'Gfs', 'Gfs'), 'HRRR': ('Hrrr', 'Hrrr', 'Hrrr'),
    'HRW-ARW': ('HrwNmm', 'HrwNmm', 'HrwNmm'), 'HRW-ARW2': ('HrwArw2', 'HrwArw2', 'HrwArw2'), 'HRW-FV3': ('HrwArw2', 'modelHrwFv3', 'modelHrwFv3'),
    'NAEFS': ('Naefs', 'Naefs', 'Naefs'), 'NAM': ('Nam', 'Nam', 'Nam'), 'NAM-HIRES': ('NamHires', 'NamHires', 'NamHires'), 'NBM': ('Nbm', 'Nbm', 'Nbm'),
    'POLAR': ('Polar', 'Polar', 'Polar'), 'RAP': ('Rap', 'Rap', 'Rap'), 'SREF': ('Sref', 'Sref', 'Sref'), 'WW3': ('Ww3', 'Ww3', 'Ww3'),
    'WW3-ENP': ('Ww3', 'Ww3', 'Ww3'), 'WW3-WNA': ('Ww3', 'Ww3', 'Ww3'),
}
STANDS_FOR = {   # original model: [this program's models]
    'GFS': ['GFS', 'GFS1'], 'NAM': ['WOOF-NAM', 'WOOF-NAM-HOSTED'], 'NAM-HIRES': ['WOOF-NAM', 'WOOF-NAM-HOSTED'], 'HRRR': ['HRRR', 'HRRR-AK'],
    'RAP': ['RAP-ANL'], 'NBM': ['NBM'], 'GEFS-MEAN-SPRD': ['GEFS'], 'GEFS-SPAG': ['GEFS'], 'NAEFS': ['GEFS', 'GEPS'], 'HREF': ['HREF'],
    'FIREWX': ['RRFS-FIREWX'], 'WW3': ['GFS-WAVE', 'GEFS-WAVE'], 'WW3-ENP': ['GFS-WAVE'], 'WW3-WNA': ['GFS-WAVE'],
    'SREF': [], 'POLAR': [], 'ESTOFS': [], 'HRW-ARW': [], 'HRW-ARW2': [], 'HRW-FV3': [],
}


def git_show(ref, path):
    return subprocess.run(['git', 'show', f'{ref}:{path}'], capture_output=True, text=True, check=True).stdout


def read_arrays(text):
    """name -> list of strings, for every `const vector<string> UtilityModelNcepInterface::name{ ... };`"""
    out = {}
    for m in re.finditer(r'UtilityModelNcepInterface::(\w+)\{(.*?)\};', text, re.S):
        out[m.group(1)] = re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(2))
    return out


def original(ref):
    arrays = read_arrays(git_show(ref, SOURCE))
    models = {}
    for model in arrays.get('models', []):
        s, p, l = ARRAYS.get(model, (None, None, None))
        cap = lambda k: k if k.startswith('model') else k[:1].upper() + k[1:]
        sectors = arrays.get('sectors' + cap(s), []) if s else []
        params = arrays.get('params' + cap(p), arrays.get(p + 'Params', [])) if p else []
        labels = arrays.get('labels' + cap(l), arrays.get(l + 'Labels', [])) if l else []
        if p and p.startswith('model'):
            params, labels = arrays.get(p + 'Params', []), arrays.get(l + 'Labels', [])
        models[model] = {'sectors': sectors, 'charts': list(zip(params, labels + [''] * len(params)))}
    return models


def current(dump):
    """model -> {chart id: (group, label)}"""
    by = defaultdict(dict)
    for line in open(dump, encoding='utf-8', errors='replace'):
        if not line.startswith('CHART '):
            continue
        f = line[6:].rstrip('\n').split('|')
        if len(f) >= 4:
            by[f[0]][f[2]] = (f[1], f[3])
    return by


def run_dump(binary):
    env = dict(os.environ, QT_QPA_PLATFORM='offscreen', WXQT_CHARTS_DUMP='*', XDG_CONFIG_HOME=tempfile.mkdtemp())
    try:
        err = subprocess.run([binary], env=env, capture_output=True, text=True, timeout=240).stderr
    except subprocess.TimeoutExpired as e:   # the program stays open after the dump: what it wrote is what is wanted
        err = e.stderr.decode('utf-8', 'replace') if isinstance(e.stderr, bytes) else (e.stderr or '')
    path = os.path.join(tempfile.mkdtemp(), 'dump.txt')
    open(path, 'w').write('\n'.join(l for l in err.splitlines() if l.startswith('CHART ')) + '\n')
    return path


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--baseline', default='cdb0bca')
    ap.add_argument('--dump')
    ap.add_argument('--run')
    ap.add_argument('--brief', action='store_true')
    ap.add_argument('--out')
    a = ap.parse_args()
    if not a.dump:
        if not a.run:
            ap.error('give --dump FILE or --run BINARY')
        a.dump = run_dump(a.run)
    orig, now = original(a.baseline), current(a.dump)
    lines = [f'THE ORIGINAL wX MODEL TREE (MAG, {a.baseline}) AGAINST THIS PROGRAM', '',
             'kept = a model that stands for it here has a chart of the same id; gone = none has; added = a chart of those models the original never had', '']
    tot = defaultdict(int)
    for model, o in orig.items():
        ours = STANDS_FOR.get(model, [])
        have = {m: now.get(m, {}) for m in ours}
        ids = [i for i, _ in o['charts']]
        kept = [i for i in ids if any(i in have[m] for m in ours)]
        added = sorted({i for m in ours for i in have[m]} - set(ids))
        tot['original'] += len(ids)
        tot['kept'] += len(kept)
        lines.append(f"{model}   {len(o['sectors'])} sectors, {len(ids)} charts   -> " + (', '.join(ours) if ours else 'no model here')
                     + (f"   [{len(kept)} kept, {len(ids) - len(kept)} gone, {len(added)} added]" if ours else ''))
        if not a.brief:
            for i, label in o['charts']:
                where = [m for m in ours if i in have[m]]
                lines.append(f"    {'kept' if where else 'gone'}  {i:<28} {label}" + (f"   ({', '.join(where)})" if where else ''))
            if added:
                lines.append(f"    added ({len(added)}): " + ', '.join(added[:12]) + (' ...' if len(added) > 12 else ''))
        lines.append('')
    covered = {m for ms in STANDS_FOR.values() for m in ms}
    lines.append(f"Original charts {tot['original']}, kept {tot['kept']}. Models here: {len(now)}; standing for an original one: {len(covered & set(now))}; "
                 f"the rest ({len(set(now) - covered)}) have no original: " + ', '.join(sorted(set(now) - covered)))
    text = '\n'.join(lines) + '\n'
    (open(a.out, 'w').write(text) if a.out else sys.stdout.write(text))


if __name__ == '__main__':
    main()
