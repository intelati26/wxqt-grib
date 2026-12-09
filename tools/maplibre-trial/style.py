# usage: python style.py <fonts folder> <area.pmtiles>; writes light.json and dark.json here
import json, pathlib, sys
def where(a):   # a place under the folder the test runs in is written as @HERE@/..., which the test fills in: the folder may be moved to another computer
    p = pathlib.Path(a).resolve()
    try: return "@HERE@/" + p.relative_to(pathlib.Path.cwd().resolve()).as_posix()
    except ValueError: return p.as_uri()
fonts, area = (where(a) for a in sys.argv[1:3])
def style(c):
    L = [{"id": "bg", "type": "background", "paint": {"background-color": c['sea']}}]
    def add(i, t, src, paint, filt=None, layout=None, minz=None):
        l = {"id": i, "type": t, "source": "p", "source-layer": src, "paint": paint}
        if filt: l["filter"] = filt
        if layout: l["layout"] = layout
        if minz: l["minzoom"] = minz
        L.append(l)
    kind = lambda *k: ["in", ["get", "kind"], ["literal", list(k)]]
    width = lambda a, b: ["interpolate", ["exponential", 1.6], ["zoom"], 7, a, 14, b]
    add("earth", "fill", "earth", {"fill-color": c['land']}, ["==", ["geometry-type"], "Polygon"])
    add("urban", "fill", "landuse", {"fill-color": c['town']}, kind("residential", "commercial", "industrial", "urban_area"))
    add("water", "fill", "water", {"fill-color": c['water']}, ["==", ["geometry-type"], "Polygon"])
    add("river", "line", "water", {"line-color": c['water'], "line-width": width(0.8, 4)}, kind("river"))
    add("county", "line", "boundaries", {"line-color": c['county'], "line-width": 0.7}, [">=", ["get", "kind_detail"], 6])
    add("state", "line", "boundaries", {"line-color": c['state'], "line-width": 1.4, "line-dasharray": [4, 2, 1, 2]}, ["<=", ["get", "kind_detail"], 4])
    add("local", "line", "roads", {"line-color": c['road'], "line-width": width(0.1, 2)}, kind("minor_road"), minz=11)
    add("major", "line", "roads", {"line-color": c['road'], "line-width": width(0.5, 5)}, kind("major_road"), minz=8)
    add("highway", "line", "roads", {"line-color": c['highway'], "line-width": width(1.2, 8)}, kind("highway"))
    text = {"text-color": c['text'], "text-halo-color": c['land'], "text-halo-width": 1.5}
    add("rivername", "symbol", "water", {**text, "text-color": c['watertext']}, kind("river"), {"symbol-placement": "line", "text-field": ["get", "name"], "text-font": ["Noto Sans Italic"], "text-size": 12}, 9)
    add("place", "symbol", "places", text, ["==", ["get", "kind"], "locality"], {"text-field": ["get", "name"], "text-font": ["Noto Sans Regular"], "text-size": 13})
    return {"version": 8, "glyphs": fonts + "/{fontstack}/{range}.pbf",
            "sources": {"p": {"type": "vector", "url": "pmtiles://" + area, "attribution": "(c) OpenStreetMap"}}, "layers": L}
light = dict(land='#f2f0ea', sea='#c9dbe6', water='#bcd3e3', town='#e4e0d6', county='#cfcac0', state='#8d877c', road='#d3cdc1', highway='#b9a98c', text='#3d3a35', watertext='#5d7f99')
dark = dict(land='#23262b', sea='#16222d', water='#1b2c3b', town='#2c3036', county='#3a3f47', state='#7a808a', road='#3d424a', highway='#5a5348', text='#c8ccd2', watertext='#6f93ad')
for n, c in (('light', light), ('dark', dark)):
    json.dump(style(c), open(n + '.json', 'w'))
