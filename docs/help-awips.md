# Coming from AWIPS

The Master Map (on the toolbar) is the nearest thing to the D2D screen: one map, layers over it, a time bar. The menus across its top are D2D's headings; tick a layer to load it, **Clear** takes the
data off and leaves the background maps. The same setting, More > "D2D style (as AWIPS)", lists the loaded layers on the map and draws a scale bar; unticking it takes all three away. wxqt is not AWIPS and is not made by its authors.

## Keys on the Master Map
| Keys | What they do |
|---|---|
| Left, Right | step a frame |
| Ctrl+Left, Ctrl+Right | first, last frame |
| Page Up, Page Down | loop faster, slower |
| Ctrl+Shift+C | clear the data |

## Your word, ours
| D2D | Here |
|---|---|
| Resource stack | the list on the map at the bottom right: click a name to hide it, right click to move or unload it. Options are in the Layers panel at the right |
| Displays and procedures | Views: "Keep this view", and the starter views (the star on the toolbar) |
| Families (Tornado, Wind, Hail, Winter, Heavy rain) | starter views of the same names: Tornado, Damaging wind, Hail, Winter storm, Heavy rain |
| Volume Browser, plan view | Model Viewer: pick a model and a chart; 1 to 4 panes, zoom and read-out linked |
| NSHARP | Sounding (the button on the map, or a sounding station) |
| Cross section on a baseline | right click the map: "Radar cross section" (MRMS radar only) |
| Distance bearing, distance speed, time of arrival | right click the map: "Measure" |
| Range rings, distance scale | right click the map: "Range rings here"; the scale bar is at the bottom left |
| Four panel layout, Load to This Panel | right click the map: "Two panel layout" or "Four panel layout", then "Load into this panel only" (marked L); a name in a panel's stack can be moved to another panel. The panels share one view, and a kept view keeps them |
| Sample | "Sample" in the menu row: the card by the pointer reads every layer there |
| Load modes (Latest, previous run, dProg/dt, Analyses) | the "Load" box on the model chart's bar. dProg/dt holds the time that was on view; the bar then steps through runs |
| Interactive points and baselines | right click the map: "New point here" (A to J) or "New baseline here"; drag them, right click an end for rings, a radar cross section or delete |
| Model cross section along a baseline | switch a model chart on, make a baseline, right click an end: "Model cross section along it" (temperature, humidity, wind, potential temperature) |
| Color table editor | the color scale editor of a model chart |

## Not here
Model cross sections and time-height charts, most load modes (dProg/dt as a loop), KML export, shapefile import, single radar tilts (the radar here is the MRMS mosaic), WarnGen and the text
workstation.
