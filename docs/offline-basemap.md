# Offline background map under the Master Map

A background map drawn from a file on the computer, under the weather layers. Started 2026-12-04. The trial is in `tools/maplibre-trial/` (its own workflow was removed on
2026-12-11: `build.yml` builds MapLibre from `tools/maplibre-trial/mln` for the packages, and `style.py` there writes the light and dark styles); the layer is in `src/mapkit/OfflineMapLayer.cpp`.

## Using it (developers, Linux)

1. Build MapLibre Native Qt at the pinned commit with the options in the workflow, and install it somewhere.
2. `python3 makeAll.py --pro`, then `qmake6 MAPLIBRE_DIR=/that/folder` and `make`. A plain `qmake6` leaves the layer out (touch
   `src/mapkit/LayerCatalog.cpp` and `src/mapkit/OfflineMapLayer.cpp` when switching).
3. Master Map, Layers tab: Background map, Offline map. With no map yet it asks whether to download one into `<data folder>/basemap/` (or the folder in
   `MM_OFFLINE_MAP_DIR`). A `basemap.pmtiles` and `fonts/` put there by hand work too (see pitfall 26 for the fonts).

For trying things: `MM_OFFLINE_MAP_BBOX` and `MM_OFFLINE_MAP_MAXZOOM` (settings) download a smaller map; `WXQT_OFFLINE_FETCH=1` (environment) starts
without asking and prints progress.

## The downloader

`src/mapkit/OfflineMapDownload.cpp`. go-pmtiles 1.31.2 (SHA-256 checked, removed afterwards), the newest daily build of the last 8 days, the Latin and
punctuation letter ranges from basemaps-assets at commit `028c18f7`, extract, verify, then replace the old map. Cancel and failures leave the old map. The
layer's options show the map's date and size, download a newer one, cancel and remove.

Tested on Linux (2026-12-04): the full lower 48 took 25 seconds on this connection, 843 MB; a drawing of it takes about 20 ms. Also tried: replacing a map,
a bad area, cancelling in the middle, no network. **Not tried:** Windows, and clicking the dialog and the buttons by hand.

## Layer so far

- Light and dark styles (Options: Map style); drawn on the flat map; wxqt's own borders stay on top.
- Checked on Linux: roads and state lines sit within about a pixel of wxqt's borders at the two scales looked at.
- Not checked: scaled (HiDPI) screens, a machine without OpenGL, exports, panning by hand.

## Decisions

| What | Decision |
|---|---|
| Map data | Protomaps daily build of OpenStreetMap, as one PMTiles file |
| Area and detail | The lower 48 (bbox -125, 24, -66.5, 49.5), zoom 0 to 11. About 843 MB (dry run, 2026-12-04). No finer tier, no area picker |
| Why zoom 11 | Weather features span several road blocks: main roads, towns and creeks place them well enough |
| Renderer | MapLibre Native Qt, 4.0 development, pinned at commit `399311ee6389c32240cc8bcaae7ad751749de1bb` (the released 3.0 cannot read PMTiles) |
| Parts of it used | The core library, OpenGL. No Quick, Widgets or Location parts |
| Download | Only after asking, on first use. Never in the installer or the AppImage |
| Existing maps | The USGS and OpenStreetMap tile layer stays. The offline map is one more choice |
| Platforms | Windows and Linux both |

Alternative considered: drawing the vector tiles ourselves with QPainter, as [forever-and-ever/hrrr](https://github.com/forever-and-ever/hrrr) does with
its own renderer. No new library, but tile reading, styling and label placement would all be ours to write. Not chosen.

## What is shown so far

- Linux (this computer, and CI with software OpenGL): builds and draws from a local file with no network.
- Windows (CI): builds. **Drawing is not shown**: the hosted runner has no OpenGL.
- MapLibre's library is about 13 MB on Linux and 6.3 MB on Windows.
- With the full lower-48 file (843 MB), a view draws in about 20 ms on this computer.

## Pitfalls

### Building

1. **Visual Studio 2026 (14.52) cannot compile it**: internal compiler errors on many files
   ([maplibre-native 5004](https://github.com/maplibre/maplibre-native/issues/5004), open). The trial uses `windows-2022`; MapLibre's own CI pins the
   14.44 compiler. The packages are built on `windows-latest`, so the MapLibre step needs one of the two. Prebuild and cache it, as Qt and GDAL are.
2. **zlib on Windows**: it includes Qt's bundled zlib, which the vcpkg Qt lacks. Wrapper and stand-in header: `tools/maplibre-trial/mln/`.
3. **Qt modules**: our vcpkg Qt has no Sql or Quick. Needs `MLN_QT_WITH_INTERNAL_SQLITE=ON` (set it explicitly: the top-level script checks before its
   own Windows default applies), Quick and Widgets off, and git long paths on Windows.
4. **Two build systems**: wxqt is qmake, MapLibre is CMake. Build and install it first, then link it from `wxqt.pro`.
5. **It must be optional**: without MapLibre installed, wxqt should still build and run, minus this layer. Developers should not need it.
6. **Arch**: the packaged MapLibre Native Qt is 3.0, too old. A local build of the pinned commit is needed (about 2 GB of sources, a few minutes).
7. **Unreleased version**: 4.0 may change under us. Move the pin deliberately, with the trial workflow run first.
8. **AppImage**: it is built on Ubuntu 24.04 against system ICU. The library and what it loads must be bundled; not tried.
9. `sccache` downloads failed twice in one day in the package build; unrelated, but a rerun cured both.

### Drawing

10. **No OpenGL** (some virtual machines, remote desktop, old drivers): the layer must say so and leave the map as it is, never crash. wxqt uses no
    OpenGL today, so this is a new way to fail.
11. **QPainter on one side, OpenGL on the other**: render into an offscreen buffer, read it back, draw the picture as a layer. Rendering is
    asynchronous: while panning, show the previous picture stretched to the new view.
12. **Camera match**: wxqt's flat map is Mercator, as MapLibre's, but the centre, zoom (512 pixel tiles) and screen scaling factor must be converted
    exactly or roads will sit off the weather. Check against known points at several zooms and on a scaled display.
13. **Globe and polar views**: MapLibre draws neither as wxqt does. The offline map is for the flat map only; the others keep what they have.
14. **Exports and the headless renders** must wait for the map to finish, or they save a picture without it.
15. **Borders and names twice**: wxqt draws its own state and county lines and place names. Decide which wins when the offline map is on.
16. **Analysis maps** are black lines on a light ground: they need a light style that stays pale enough not to compete.

### Style and data

17. Seen in the trial: river names mostly missing, odd names ending in a semicolon, the dark style faint, no street names or highway numbers. Ours to fix in
    the style file.
18. **Outside the box**: Alaska, Hawaii, Puerto Rico, Canada and Mexico are empty. A small world map at low zoom could fill in; size not measured.
19. **Labels need font files** (Protomaps' Noto Sans glyphs), shipped with wxqt or fetched with the map.
20. **A blank picture counts as success** in the trial's test: it fails only if rendering reports an error. Look at the pictures.

### Download

21. **Large**: about 843 MB. Show the size first, check free disk space, download to a temporary name, verify, then rename. Offer remove and update.
22. **Daily builds expire**: Protomaps keeps only recent ones, so the date cannot be pinned for good. Find a current one at download time.
23. **The extraction tool** (`go-pmtiles`) is a downloaded program: pin the version and check its SHA-256 before running it. Reading the map from
    Protomaps with our own code instead would avoid running it.
24. **Interrupted downloads**: whether the tool can resume is not checked. Assume it starts over.
25. **Terms**: OpenStreetMap data (ODbL) needs its credit on the map; Noto fonts are OFL; MapLibre is BSD-2, compatible with wxqt's GPL 3.

### Found while building the downloader

26. **A missing letter range blacks out the whole picture**, with no error to the program (only a line in MapLibre's log): the whole-country view reaches
    names in Canadian syllabics. The downloader writes every range it does not fetch as an empty file, which draws nothing.
27. **Replacing the file on Windows** may fail while MapLibre still holds it open. The layer lets go before the swap; not tried on Windows.

## Order of work

1. Windows drawing proven on a real machine (or a runner with software OpenGL). Put after 2, by choice (2026-12-04).
2. (first version done) `wxqt.pro` option and a local MapLibre build; a layer that draws a local file, camera matched, with the no-OpenGL fallback.
3. Light and dark styles; borders and names settled.
4. (done on Linux) The downloader: ask, size, verify, remove, update.
5. Packages: Windows compiler step, AppImage bundling, then a release.
