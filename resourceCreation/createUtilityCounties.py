#!/usr/bin/env python3
"""Builds resourceCreation/res/utility_counties.txt: the counties each electric utility serves, from the Energy Information Administration's
form EIA-861 (its Service Territory table: utility number, state, county name), with the counties as their Census FIPS codes (the Census
cartographic boundary file's names, matched within each state). The outage layer uses it to say which counties the utilities that report
to ODIN serve, and which they do not.

One utility a line, tab separated:
  EIA utility number, utility name, FIPS codes of the counties it serves (comma separated)
Lines starting with '#' are notes (the year, the sources, the names that could not be matched).
Usage: createUtilityCounties.py [year]   (needs the network; stdlib only; year defaults to 2024)
"""
import io, re, struct, sys, urllib.request, zipfile
import xml.etree.ElementTree as ET

YEAR = sys.argv[1] if len(sys.argv) > 1 else '2024'
EIA = 'https://www.eia.gov/electricity/data/eia861/zip/f861%s.zip' % YEAR
CENSUS = 'https://www2.census.gov/geo/tiger/GENZ2023/shp/cb_2023_us_county_20m.zip'
OUT = 'res/utility_counties.txt'

def get(url):
    request = urllib.request.Request(url, headers={'User-Agent': 'wxqt resource builder'})
    return urllib.request.urlopen(request, timeout=120).read()

def xlsx_rows(data):
    book = zipfile.ZipFile(io.BytesIO(data))
    m = '{http://schemas.openxmlformats.org/spreadsheetml/2006/main}'
    strings = []
    if 'xl/sharedStrings.xml' in book.namelist():
        for si in ET.fromstring(book.read('xl/sharedStrings.xml')).iter(m + 'si'):
            strings.append(''.join(t.text or '' for t in si.iter(m + 't')))
    for row in ET.fromstring(book.read('xl/worksheets/sheet1.xml')).iter(m + 'row'):
        out = {}
        for c in row.iter(m + 'c'):
            column = re.match(r'[A-Z]+', c.get('r')).group(0)
            v = c.find(m + 'v')
            if v is not None:
                out[column] = strings[int(v.text)] if c.get('t') == 's' else v.text
            else:
                inline = c.find(m + 'is')
                out[column] = ''.join(t.text or '' for t in inline.iter(m + 't')) if inline is not None else ''
        yield out

def dbf_rows(data):
    count, header, length = struct.unpack('<xxxxIHH', data[:12])
    fields, at = [], 32
    while data[at] != 0x0D:
        name = data[at:at + 11].split(b'\0')[0].decode()
        fields.append((name, data[at + 16]))
        at += 32
    for i in range(count):
        record = data[header + i * length: header + (i + 1) * length]
        if record[:1] == b'*':
            continue
        values, at = {}, 1
        for name, size in fields:
            values[name] = record[at:at + size].decode('utf-8', errors='replace').strip()
            at += size
        yield values

def key(name):
    """a county's name as both sources can be made to agree on it"""
    n = name.lower().replace('.', '').replace("'", '').replace('-', ' ')
    n = re.sub(r'\b(saint)\b', 'st', n)
    n = re.sub(r'\bste\b', 'st', n)   # (Ste. Genevieve)
    n = re.sub(r'\s+(county|parish|borough|census area|city and borough|municipality|municipio|planning region)$', '', n)
    return re.sub(r'\s+', ' ', n).strip()

def main():
    census = zipfile.ZipFile(io.BytesIO(get(CENSUS)))
    dbf = [n for n in census.namelist() if n.endswith('.dbf')][0]
    fips = {}
    for r in dbf_rows(census.read(dbf)):
        state, code = r['STUSPS'], r['STATEFP'] + r['COUNTYFP']
        fips[(state, key(r['NAME']))] = code
        fips.setdefault((state, key(r['NAMELSAD'])), code)   # ("Baltimore city", "St. Louis city": the independent cities by their own names)
    # names the two sources write differently
    aliases = {('AK', 'wade hampton'): ('AK', 'kusilvak'), ('SD', 'shannon'): ('SD', 'oglala lakota'), ('VA', 'bedford city'): ('VA', 'bedford'),
               ('NM', 'dona ana'): ('NM', 'doña ana'), ('IL', 'la salle'): ('IL', 'lasalle'), ('IN', 'la porte'): ('IN', 'laporte'),
               ('IN', 'de kalb'): ('IN', 'dekalb'), ('IL', 'de kalb'): ('IL', 'dekalb'), ('AL', 'de kalb'): ('AL', 'dekalb'), ('GA', 'de kalb'): ('GA', 'dekalb'),
               ('MO', 'de kalb'): ('MO', 'dekalb'), ('TN', 'de kalb'): ('TN', 'dekalb'), ('IL', 'du page'): ('IL', 'dupage'), ('LA', 'la salle'): ('LA', 'lasalle'),
               ('IL', 'dewitt'): ('IL', 'de witt'), ('LA', 'desoto'): ('LA', 'de soto')}
    # areas the Census has since split or replaced, each to the areas that took its place (approximate: a utility of the old area is taken to serve all of them).
    # Connecticut's eight counties became nine planning regions in 2022; Alaska's old census areas were split
    replaced = {('CT', 'fairfield'): ['09120', '09190'], ('CT', 'hartford'): ['09110'], ('CT', 'litchfield'): ['09160', '09190'], ('CT', 'middlesex'): ['09130'],
                ('CT', 'new haven'): ['09170', '09140'], ('CT', 'new london'): ['09180'], ('CT', 'tolland'): ['09110', '09150'], ('CT', 'windham'): ['09150'],
                ('AK', 'valdez cordova'): ['02063', '02066'], ('AK', 'wrangell petersburg'): ['02275', '02195'], ('AK', 'prince of wales ketchikan'): ['02198', '02130'],
                ('AK', 'skagway hoonah angoon'): ['02230', '02105']}
    book = zipfile.ZipFile(io.BytesIO(get(EIA)))
    sheet = [n for n in book.namelist() if n.startswith('Service_Territory')][0]
    utilities, unmatched = {}, set()
    for i, r in enumerate(xlsx_rows(book.read(sheet))):
        if i == 0 or not r.get('B') or not r.get('F'):
            continue
        number, name, state, county = r['B'].strip(), r.get('C', '').strip(), r.get('E', '').strip(), r['F'].strip()
        k = (state, key(county))
        k = aliases.get(k, k)
        code = fips.get(k) or fips.get((state, key(county + ' city')))
        codes = [code] if code is not None else replaced.get(k, [])
        if not codes:
            unmatched.add('%s/%s' % (state, county))
            continue
        entry = utilities.setdefault(number, [name, set()])
        entry[1].update(codes)
    with open(OUT, 'w', encoding='utf-8') as fh:
        print('# The counties each electric utility serves: EIA-861 %s Service Territory (eia.gov/electricity/data/eia861), counties as Census FIPS codes' % YEAR, file=fh)
        print('# (cb_2023_us_county_20m). Made by resourceCreation/createUtilityCounties.py. Columns: EIA utility number, name, counties.', file=fh)
        print('# Connecticut\'s old counties are given as the planning regions that replaced them, Alaska\'s old census areas as the areas they were split into (approximate).', file=fh)
        if unmatched:
            print('# Not matched to a Census county (%d): %s' % (len(unmatched), ', '.join(sorted(unmatched))), file=fh)
        for number in sorted(utilities, key=lambda n: int(n) if n.isdigit() else 0):
            name, codes = utilities[number]
            print('%s\t%s\t%s' % (number, name.replace('\t', ' '), ','.join(sorted(codes))), file=fh)
    print('%d utilities, %d county links, %d names not matched' % (len(utilities), sum(len(c) for _, c in utilities.values()), len(unmatched)))
    if unmatched:
        print('not matched:', ', '.join(sorted(unmatched)))

if __name__ == '__main__':
    main()
