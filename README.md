[TOC]
# wxqt: Qt/C++ port of "wX" US Advanced Weather application (open source GPL3)

This is a fork of [joshua.tee/wxqt](https://gitlab.com/joshua.tee/wxqt) - all
credit for the original app and port goes to Joshua Tee; see below for what's
different here.

[screenshot](https://gitlab.com/joshua.tee/wxqt/-/blob/main/wxqt.png)

## What this fork adds

This fork ([intelati26/wxqt-grib](https://github.com/intelati26/wxqt-grib)) keeps everything in the original app and adds
model, ensemble, tropical and climate tools, native sounding analysis, and a packaged build for Windows and Linux. Everything
below is in the toolbar (group names in the grouped toolbar style are in brackets).

### Models and ensembles  [Models]
- **Model Viewer** (Ctrl-M) - model charts drawn here from NOAA's and ECMWF's open GRIB data (GDAL decodes, wxqt draws): GFS, GEFS (mean, spread,
  member probabilities, spaghetti), the National Blend, RRFS and its 5-member ensemble REFS, AIGFS, ECMWF IFS / AIFS, HAFS, GFS-Wave and GEFS-Wave,
  with the colour scales and layout of NCEP's model guidance pages at a higher resolution. About 600 charts in a **grouped, searchable chart
  picker** (favourites, and lines or wind barbs ticked onto a chart), a grouped model and area picker, **hover read-out** and **zoom / pan**
  (wheel, Ctrl + / Ctrl -), a **timeline** with the hours that are ready, read-ahead of the hours to come (12 / 24 hours or the whole run), a
  loop, **change since an earlier run**, **maximum over 24 hours or Day 1**, saved views, a click for a **sounding**, the newest and
  yesterday's runs marked, and Save (the picture, the loop or a whole comparison). Only the box of a region is downloaded where NOAA's server can
  cut one. Fields are kept for 48 hours (2 GB) in the cache; Settings shows its size.
- **Models made on this computer** - ArWen and WOOF-NAM (the GPU port of the NAM that NCEP retired on 3 November 2026) are Model Viewer models like the others: a run is a
  folder of hourly WRF-format history files (`wrfout_d01_*`), read with GDAL and put on latitude / longitude from the file's own `XLAT` / `XLONG`, so a Lambert or a rotated
  grid both work. Settings > Local Runs gives the folders to look in and lists the runs found; the run box lists the runs the model has (with their dates) instead of every
  cycle of the day, and the area box offers the run's own domain, so the compare tiles draw the other models for that box. **Compare: difference from the main model (same valid
  time)** draws a tile as its model minus the main chart's, with the hover read-out of the difference; **MRMS** (the observed composite reflectivity, NOAA's open bucket)
  is a model too, so a simulated reflectivity can be put beside what was observed. There is no plugin system: another WRF-format model is one more definition file
  (`kind = wrf`, `run_folders`; see `docs/model-files.md`). Servers, model layouts and maps are text files you can change yourself, without waiting for a new version: `docs/editing-rules.md`.
- **Your own GDAL** - the Model Viewer decodes its files with GDAL's programs. The program uses the `gdal` folder next to it (the Windows package has one) and then the PATH; Settings > GDAL takes a folder instead (on Windows the `bin` folder of an OSGeo4W, QGIS or conda install: GDAL's and PROJ's tables are taken from the `share` folder beside it) and says which GDAL is in use and whether it has GRIB, netCDF and HDF5. The IFS and AIFS need a GDAL built with libaec.
- **Verify against MRMS** (Analysis menu, on a reflectivity chart) - every run of the model that has a forecast for a time on the hour, scored
  against the MRMS composite reflectivity of that time (or the maximum of the hour): POD, FAR, CSI and bias at 20 / 35 / 50 dBZ, the Fractions Skill Score over
  10 / 25 / 50 km, and the model, MRMS and hit / miss / false alarm pictures. A run the server does not have for that hour says so.
- **Compare tiles** - 1 x 2, 1 x 3 or 2 x 2 charts of one hour: other charts of the model, the same chart from other models, or the same valid time
  from older runs, with one zoom, pan and read-out across them and Play stepping through the hours drawn in every tile.
- **Ensemble members** - a member picker for GEFS (the control and 30 members), GEPS (the control and 20) and REFS (5): the chart for one member
  instead of the mean, on the charts made of the mean's fields. REFS charts also have a Members graph (each member's value at a clicked point over
  the hours). GEPS is Environment and Climate Change Canada's ensemble from its open data server: the mean charts, the spread of the members, and
  the chance of freezing or 90 F.
- **SPC models** - SPC's post-processing of the NWS models as Model Viewer models, from NOMADS (the `prod` directories since 3 Nov 2026; the test `para`
  ones are gone): SPCPOST (REFS calibrated thunder, tornado, hail and wind probabilities), SPCGEFS (GEFSCT daily thunder, GEFS-MLP severe), and the
  mesoanalysis fields SFCOA-HRRR (the SPC mesoanalysis: CAPE, CIN, SRH, STP, SCP, SHIP, shear, lapse rates, ...) and RRFSD (the same from the RRFS to 84 h).
  SPCREFS is SPC's own REFS viewer data (its open Zarr store: means, maxima, probabilities and paintballs of 10 members, about 100 products, with a member picker for the
  one-member products). The two NetCDF ones are read by range, a field at a time (0.5 to 1 GB files, about a minute or two a field).
- **GEOS-FP** - NASA's global forecast system (NetCDF-4 from the NASA Center for Climate Simulation), read by range through GDAL: heights, temperatures, winds and humidity at 1000/850/500/250 mb, the 2 m and 10 m fields and sea level pressure, out to 10 days. It is a model file like the others (`docs/model-files.md`), the first made from a server found by the user.
- **Colors** - the Colors button edits the color scale of the chart on screen: stops, colors and transparency, flat bands or smooth, import and
  export as a text file. A scale replaces the default one for every chart that uses it (every temperature chart), and "Back to default" undoes it.
- **Build a chart** - maps made to order from the members of the GEFS: the chance of rain over a limit in a period of 6 to 240 hours (or under
  it), of a precipitation type, a temperature, dew point, heat index, humidity, wind, gust, pressure, precipitable water, cloud, CAPE or height over
  or under a limit, of an anomaly of so many standard deviations, and "heavy rain potential" (precipitable water, MUCAPE and rain together). The
  GEFS also has 10th / 50th / 90th percentile maps and an extreme forecast index. The REFS group has the mean, spread and probability charts of the
  old SREF screens, and SHIP and STP are RRFS charts.
- **Network window** (Ctrl-Shift-N, or click the activity line) - every download the program has going or waiting, who is waiting for it, and
  what was retried. One persistent network client (a few connections to each server, retries, "on screen" before "read ahead").
- **SPC REFS** - SPC's experimental REFS ensemble read from its open Zarr data (no GDAL): product by SPC's own titles, cycle, time,
  member, probabilities, paintball plots, updraft helicity, loop, hover and crosshair read-out, and the standard SPC mesoscale
  sectors as cropped, smoothed zooms. Saves with SPC-style information bars.
- **REFS ensemble viewer** - 4-panel mean / spread / probability / paintball comparison of the RRFS ensemble, linked hover,
  point plume chart, export of the whole comparison.
- **Parametric index viewer** - SHIP and STP computed locally (no Python), with max-over-range and run-to-run change maps (the same two
  indices are now charts in the Model Viewer).
- **SPC Post slideshow**, **NSSL CAMs** (MPAS, WRF, HRRR, RRFS and others, with loops), **NSSL WRF**, **SPC HRRR**,
  **WPC GEFS**, and the **ESRL** and **WPC GEFS** picture viewers (the "Image models" menu of the Model Viewer).

### Where the model data comes from  [Models]
The Model Viewer's models by group, with the server each one is read from. The data is GRIB2 unless a note says otherwise. The NAM (with its nests), HiResW (the Guam domain stays on), HREF and SREF were retired on 3 Nov 2026 at 12 UTC (NWS notices SCN 26-47 and 26-48); they are under Archive
and their old runs stay. The program has no SREF.

**Global**

| Model | Scope | Source | Notes |
|---|---|---|---|
| GFS | global, 0.25 degree | NOAA open data on AWS (`noaa-gfs-bdp-pds`) | |
| AIGFS | global | AWS (`noaa-nws-graphcastgfs-pds`) | AI model, experimental |
| IFS, AIFS | global | ECMWF open data (Google Cloud `ecmwf-open-data`) | CC BY 4.0; AIFS is an AI model |
| GEFS | global ensemble, 30 members | AWS (`noaa-gefs-pds`) | |
| IFS-ENS | global ensemble, 50 members | ECMWF open data | |
| GEPS | global ensemble, 21 members | ECCC datamart (`dd.weather.gc.ca`) | |
| ENS-ALL | the three ensembles pooled | the three above | |
| GEOS-FP | global | NASA Center for Climate Simulation | NetCDF-4, read by range |
| NBM | CONUS blend, 2.5 km | AWS (`noaa-nbm-grib2-pds`) | |
| ICON-EU | Europe, 6.5 km | DWD open data (`opendata.dwd.de`) | |
| GFS-WAVE, GEFS-WAVE | global waves | AWS (the GFS and GEFS buckets) | |

**CONUS** (convection allowing, about 3 km)

| Model | Scope | Source | Notes |
|---|---|---|---|
| RRFS (RRFS-EMC on the NSSL CAMs) | CONUS, 3 km | AWS (`noaa-rrfs-ops-pds`) | operational 3 Nov 2026 |
| REFS | CONUS, 5 member ensemble | AWS (`noaa-rrfs-ops-pds`) | replaces the HREF |
| SPC REFS and post-processing | CONUS | SPC open Zarr data; NOMADS `spc_post` | experimental |
| HRRR | CONUS | AWS (`noaa-hrrr-bdp-pds`) | |
| ArWen, WOOF-NAM | the run's own domain | files on this computer (Settings > Local Runs) | WRF-format history; ArWen is Lambert, WOOF-NAM's nests are on the NAM's rotated grid |
| MRMS (observed) | CONUS | AWS (`noaa-mrms-pds`) | composite reflectivity only, the first scan of each hour, for comparing the models with |
| MPAS-HT (MPAS-HTPO-NSSL) | CONUS, 3 km | NSSL data server (`FRDD/NSSL-MPAS`, `*_mpasht2.tar`) | started from the HRRR; research output, not for forecasting |
| MPAS-RN (MPAS-RN-NSSL) | CONUS, 3 km | NSSL data server (`*_mpasrn.tar`, 00 and 12Z, to 84 h) | started from the RRFS; research output, not for forecasting |

**Outside CONUS** (regional models, most of them convection allowing)

| Model | Scope | Source | Notes |
|---|---|---|---|
| RRFS-FIREWX | The fire weather nest, 1.5 km, over the part of the West the forecasters chose for each run (the NAM nest it replaces is in Archive) | AWS (`noaa-rrfs-ops-pds`) | |
| RRFS-AK, RRFS-HI, RRFS-PR | Alaska (3 km), Hawaii and Puerto Rico (2.5 km) | AWS (`noaa-rrfs-ops-pds`) | |
| RRFS-NA | North America, 13 km | AWS (`noaa-rrfs-ops-pds`) | not convection allowing |
| HRRR-AK | Alaska, 3 km | AWS (`noaa-hrrr-bdp-pds`) | |
| HRDPS | Canada, 2.5 km | ECCC datamart | |
| ICON-D2 | Germany and central Europe, 2.2 km | DWD open data | |
| HAFS-A, HAFS-B | storm-following, 2 km | NOMADS | tropical cyclones |

The GSL's MPAS-RRFSA runs and the NSSL CAMs pictures of them are only pictures: no GRIB2 source has been found (see the model's About text).

**Archived** (retired models stay as history; analyses and reanalyses)

| Model | Scope | Source | Notes |
|---|---|---|---|
| NAM | CONUS and North America, 12 km | NCEP model guidance pages (pictures, not GRIB2) | retired 3 Nov 2026 |
| NAM fire weather nest (FIREWX) | fire weather areas | NCEP model guidance pages (pictures, not GRIB2) | retired 3 Nov 2026 |
| NAM CONUS nest (NAM-HIRES) | CONUS, 3 km | NCEP model guidance pages (pictures, not GRIB2) | retired 3 Nov 2026 |
| HiResW (ARW, ARW2, FV3) | CONUS, 3 km | NCEP model guidance pages (pictures, not GRIB2) | retired 3 Nov 2026 (Guam stays on, not in the program) |
| HREF | CONUS ensemble, 10 members | NOMADS | retired 3 Nov 2026; the REFS replaces it |
| RAP | CONUS and North America, 13 km | NCEP model guidance pages (pictures, not GRIB2); RAP-ANL is GRIB2 from NCEI, below | retirement pending |
| NAM-ANL, RAP-ANL, GFS-ANL, GFS1-ANL, NARR | analyses and reanalysis | NCEI model archive | |
| RTMA, URMA | 2.5 km surface analyses | AWS (`noaa-rtma-pds`, `noaa-urma-pds`) | |
| ERA5 | global reanalysis, 0.25 degree | NCAR archive on AWS (`nsf-ncar-era5`) | NetCDF |

**Climate**

| Model | Scope | Source | Notes |
|---|---|---|---|
| CFS, CFS-ANL, CFS30 | global, seasonal | AWS (`noaa-cfs-pds`) | CFS30 is the next days against the model's normal |
| EC46, SEAS5 | global, weekly and monthly | ECMWF data by Open-Meteo.com | ensemble means; JSON API, no key |

The WPC probabilistic precipitation portal (`ftp-wpc.ncep.noaa.gov`) is read as shapefiles and drawn as its own model. Each model's About text in the Model Viewer
links to its server for fixing or finding another source.

### Soundings  [Forecast and observations / Models]
- A native sounding engine and viewer (SHARPpy algorithms ported to C++, BSD licence, see `licenses/sharppy-notice.md`) for SPC's
  observed soundings and for **model soundings** built from an RRFS column at a point (or an area mean).
- Skew-T on SPC's axes with the usual annotations, SPC-style hodograph, wind-speed, storm-relative wind, theta-e, inferred
  temperature advection and STP / SHIP box-and-whisker panels, parcel / kinematic / composite index tables (STP, SCP, SHIP,
  DCAPE, K index, Corfidi vectors, critical angle, BRN shear, ...), the tornado probability box, and **SARS analogues**
  from SPC's databases. Checked against SPC's own graphics for OUN and FWD.
- SPC's 1180 x 968 layout by default (or a layout that fills the window); Save exports on a white background at twice size.

### Radar  [Radar and satellite]
- **MRMS radar** - opens the master map at the current location with the MRMS mosaic (the full product list: reflectivity, hail MESH / POSH, rotation, azimuthal shear, rain rate and QPE,
  echo tops), the NWS warning and watch polygons and the SPC mesoscale discussions. The map's own time bar loops it and steps back through the archive; there is no separate MRMS window.
- A MRMS still can be a picture on the home screen (Settings > Home Screen Order).
- **MRMS is the only radar.** The single-site NEXRAD (Level III) radar windows were removed from this fork. For raw radar files
  (Level II / III, single-site base products and velocity) use [Supercell Wx](https://github.com/dpaulat/supercell-wx).
- **Rivers** - the NWS river gauges (about 13,000) on the same map, coloured by flood category; click a gauge for its hydrograph
  with the NWS forecast and the National Water Model, now / modelled / record statistics and the flood impacts.

### Tropical  [National, tropical and marine]
- **Tropical screen** - every active tropical cyclone in the world (CIRA / RAMMB's list) by basin with a current infrared picture;
  the NHC tool (Atlantic, East and Central Pacific outlooks, advisories, SST) is a child of it.
- **Storm pages** - satellite and guidance products, infrared and 89 GHz microwave loops, forecast and track history,
  rapid-intensification tables; a CIRA button in NHC's own storm window.
- **Track map and recon** - the NHC track, the cone, watches and warnings and the model guidance, with the reconnaissance: flight tracks coloured by
  the wind with barbs, the centre fixes of the vortex messages and the dropsondes (click one for its profile), for **the last 3 to 48 hours** or all
  of it. The one-flight page (the aircraft on the storm's own satellite picture) draws the same way and has the same options (hours, centre fixes,
  dropsondes, labels, barbs); the labels keep off each other.
- **Western Pacific, Indian Ocean, Southern Hemisphere**: JTWC's warning text, forecast reasoning and warning graphic (or the
  basin outlook for an invest) and **JMA's analysis and forecast in English** (composed from JMA's data feed).

### Climate and ocean  [National, tropical and marine]
- A dashboard: the **ENSO Alert System status** and synopsis from CPC's diagnostic discussion (El Nino / La Nina watch,
  advisory, ...), bar charts of **RONI, ONI, the Nino regions, SOI, PDO, NAO, AO, PNA and AAO**, and picture sections:
  **sea surface temperature (raw)** and **SST anomaly** (global, regional, NHC's Atlantic and Pacific), marine heat (HotSpots,
  Degree Heating Weeks, bleaching alert), **ocean currents** (Global RTOFS and NCOM, OPC), CPC's ENSO figures with the subsurface
  and the official outlook, and tropical convection (MJO).
- **History and loops** for SST, anomaly, HotSpots, DHW and bleaching alert: a date picker back to 2020-01-01, frame count and
  spacing (daily / weekly / 30 days), play / scrub / save. NHC's 14-day SST loops too.
- Source tables (RONI, ONI, Nino indices, SOI, PDO, NAO, AO, MJO, ocean heat content) open as text.

### Drought  [National, tropical and marine]
- The **U.S. Drought Monitor** from its own map shapes, drawn sharp at any zoom over the states and counties, for the country, a state, a county, an NWS
  forecast office or an SPC map area; the change between two weeks; the share of the area in each category by week and a table, with the
  **history back to 2000** (rain, temperature, rank against every year on record, drought shares) kept as plain CSV files you can read and add to.
  Precipitation totals, departures and percent of normal, the outlooks and soil moisture, and a chart and table of the chosen area's last
  twelve months. The charts and the map save as pictures.

### Forecast point  [Home screen]
- The home screen's **forecast point** card (as the NWS "IDSS Forecast Points" page): the week at a glance of your location (highs and lows, wind, gusts,
  chances of rain and thunder, dew point, humidity, cloud) and what the SPC and WPC outlooks say of the point for the next three days. Its full
  page has every row, the hourly graph of any series (or all of them), the hourly table with CSV export, the office's forecast discussion and
  any saved location or point of your own. The master map has a layer of your saved locations. Settings > "Show the forecast point".

### Severe weather and forecasts
- Severe outlook comparison (SPC / CSU-MLP / Missouri ABPG, days 1-8), SPC outlook summaries, mesoanalysis, storm reports,
  RTMA, observations, lightning, national images, OPC and the other original screens.

### Saving, exporting and the renderer
- One Save for every picture and loop: animated PNG and animated GIF always (the GIF is written by the app itself: one 256 color palette for the whole loop); **JPEG XL, AVIF, WebP and MP4** when their free tools are installed
  (a "how to add them" help is in the Save dialog; the Windows package bundles `img2webp`). Files default to
  `yyyyMMdd_HHmmZ_product` using the time the server says the picture was produced; model images carry run / hour / valid time and
  SPC-style header bars. Right-click "Save image..." on any picture.
- The **Animation renderer** window: Save asks for the file and format, then the encode runs in the background, one job at a time,
  with waiting / rendering / done / failed status, so a long encode never locks the program up.

### Home screen, toolbar and settings
- A visual **home-screen layout editor** (zone templates; drag Severe / Thumbnails / Forecast / Text), reorderable and groupable
  toolbar with three styles (icons, icons + names grouped, menu bar), fixed-size wrapping thumbnails (GRIB latest-run render,
  SPC sounding, MRMS radar, NHC outlooks), middle-button drag to pan. The model picture keeps to the last model that looks ahead (not an analysis or the
  WPC PPP), and "RTMA temperature and wind - your last model area" draws the newest RTMA over the area you last used.
- **NWS notices** (toolbar) - the Service Change Notices and Public Information Statements of weather.gov/notification in one list, newest first, read again
  every 30 minutes, with a filter; a click opens the notice.
- The **radar** screen and the other screens opened "at now" follow the newest data and refresh by themselves (a layer pinned to a time never looks for newer scans).
- System / Light / Dark theme; each window remembers its size and position.
- **Contact email**: NWS asks API users to identify themselves, so the program asks for an email at each start until one is saved
  (Settings > General). It is sent only in the HTTP User-Agent, nowhere else.

### Builds and diagnostics
- **GitHub Actions** builds a **Windows x64 portable zip** (MSVC, minimal bundled GDAL, `img2webp`) and a **Linux x64 AppImage**
  on every push (`.github/workflows/build.yml`); the artifacts are on the run's page. A push builds in about four minutes: the compiler runs through
  sccache (the compile cache is kept in GitHub's cache; the Windows build is one `cl` per file and uses `jom`), so only the files that changed are
  compiled again. The default build is "lite" (QtWebEngine is
  optional: `./makeAll.py --webengine`).
- `wxqt.log` records start / exit, uncaught exceptions and Windows crash details; `--debug` / `WXQT_DEBUG=1` adds a debug trace.
  Settings on Windows live in an INI file next to the program when it is writable.
- Development aids (run with `QT_QPA_PLATFORM=offscreen`): `WXQT_OPEN=<toolbar id>` opens a tool, `WXQT_GRAB=<file.png>[,<ms>]`
  saves a picture of it and quits, `WXQT_SIZE=<w>x<h>` sizes it.

### Open-Meteo (what the program sends it)  [Models / Climate]
[Open-Meteo](https://open-meteo.com) is the one service the program uses that is free for non-commercial use under a **limit** rather than a key: **10,000 calls a day and 600 a minute, counted per IP address** (the address of your
connection, shared with every other program on it), from midnight UTC. There is no account and no API key. A request carries the coordinates of the place asked about, and Open-Meteo sees your IP address as any website does; nothing else
is sent, and the requests carry the program's name, and the contact address only if you entered one in Settings > General > "Contact email". The data is CC BY 4.0 (the forecasts are ECMWF's, the history is ERA5 from Copernicus / ECMWF).

| Feature | Where | What is asked | Cost against the allowance |
|---|---|---|---|
| Sea level pressure on the hourly graph | the forecast point's hourly graph (Settings > "Sea level pressure ..." turns it off) | the forecast MSL pressure, 8 days hourly, at the selected point; every third hour is drawn | 1 per look |
| Temperature history, "ERA5 reanalysis (anywhere)" | Temperature history window | the daily mean, high, low and rain since 1940 | about 2,300 the first time at a place; afterwards about 1 (below) |
| ECMWF EC46 and SEAS5 models | Model Viewer (EC46, SEAS5) and the master map's EC46 layer | the weekly or monthly ensemble mean of one field at the points of a 10 degree world grid (about 550) and a 4 degree grid over North America (about 250), 250 points to a request | **the heavy one**: each point counts as at least one call, so a field's map is some 800 calls and, if the service weighs the 92 day request by its size, up to about 5,000; every answer is kept on disk until the next UTC day (the forecasts are made daily), so reopening the map or restarting costs nothing |
| EC46 and SEAS5 plumes | CFS / seasonal plume window | every member's daily values at the point | a few calls; kept on disk until the next UTC day, so the same point again costs nothing |

- **The temperature history is kept for good** in the data folder (`data/temperature-history/`, one file of about 150 KB for each 0.25 degree grid point: tenths of a degree in 16 bits, zlib). A later visit asks only for the
  last 30 days, whose newest days ERA5 revises, so it costs one call. Delete the folder to start again.
- **Open-Meteo weighs a call by its size**, roughly (variables / 10) x (days / 14), at least 1, so a request for 87 years is not one call.
- **The Network window shows the day's count** ("Open-Meteo today (UTC): ..."): the requests the program has sent and their estimated weight against the 10,000, in red from 8,000. It is an estimate: it cannot see other programs on your
  address, and Open-Meteo does not report your usage. It is kept in the settings and starts again at midnight UTC.
- If you pass the limit Open-Meteo answers with an error for the rest of the day (or minute) and these features show nothing until it resets; nothing else in the program uses Open-Meteo.

### Data sources and credits
NOAA / NWS (NHC, SPC, WPC, OPC, CPC, NESDIS OSPO and Coral Reef Watch, NCEP, NSSL, MRMS), CIRA / RAMMB (Colorado State),
JTWC, JMA, ECMWF open data (CC BY 4.0), Open-Meteo (CC BY 4.0: the EC46 and SEAS5 forecasts, ERA5 history and the pressure line, see above), NOAA PSL (the reanalysis for the climatology), the U.S. Drought Monitor, AWS and Google Cloud open data (mirrors). SPC's REFS, CIRA's products and several NSSL models are **experimental**; this is not a
warning service - see the disclaimer below. Sounding algorithms: SHARPpy (BSD), see `licenses/sharppy-notice.md`.
zstd (BSD / GPLv2) is vendored for the Zarr reader, see `licenses/zstd-LICENSE.txt`. The om-file-format decoder (Open-Meteo) is vendored for their `.om` model files, see `src/external/omfile/LICENSE`. GDAL (MIT), PROJ (MIT), ECMWF ecCodes (Apache 2.0), Qt and the
data providers are credited in `licenses/CREDITS.md`.

Prerequisites:
* Qt 6.8 or newer (the packages are built with 6.11; Debian 13 has 6.8). Older Qt, 5 and 6.4 to 6.7 included, is not supported
* C++ compiler supporting C++17 (most modern Linux distributions are fine)
* Tested on the Linux distros mentioned below, the current version of macOS, and Windows 10. (as of Dec 2021)
```
wxqt is an efficient and configurable method to access weather content from the NWS, NSSL WRF, and blitzortung.org.
Software is provided \"as is\". Use at your own risk. Use for educational purposes and non-commercial purposes only.
Do not use for operational purposes.  Copyright 2020, 2021 joshua.tee@gmail.com .
Privacy Policy: this app does not collect any data from the user or the user’s device.
Please report bugs or suggestions via email."
wxqt is licensed under the GNU GPLv3 license. For more information on the license please go here:"
https://www.gnu.org/licenses/gpl-3.0.en.html
```

## For those interested in forking or running a modified program:
Please modify `GlobalVariables::appName` in `src/common/GlobalVariables.cpp`
(used in HTTP requests to the NWS). The contact email sent alongside it is
no longer hardcoded - it's blank by default and set per-install from
Settings > General > "Contact email for weather API requests," so nothing
personal needs to be edited in source at all.
FYI - you will notice that I've abstracted the native toolkit widgets. This was done as non-public ports to other UI tookits share this codebase, etc.

## Differences from mobile versions (similar in content to wXL23 but native desktop with keyboard shortcuts, etc):
- Single-site NEXRAD radar (Level II or III) is not included in this fork; MRMS is the radar here, and Supercell Wx handles raw radar files.
- No notifications or widgets
- Prebuilt Windows and Linux packages come from this repository's GitHub Actions (or compile it yourself)
- Best effort support from me (ie Mobile support takes priority)

## How to add your location
- From the main screen, tap the gear icon in the upper left.
- From the Settings window, tap the "Add Location" tab.
- Enter the name of your city in the text box, as type you will start getting matches. The best match will auto populate the name/lat/lon fields.
- If you want a differen result, tap button that most closely matches your location.
- Tap the save button, when all fields clear the new location has been saved.
- Close settings window
- From the main screen use the drop down to choose your new location

## FYI - output to local filesystem (file should NOT exist before running program for first time):
- MacOS (standard pref spot): `$HOME/Library/Preferences/com.tee@gmail.joshua.wxqt.plist`
- Linux distro: `$HOME/.config/joshua.tee@gmail.com/wxqt.conf`

## Bugs (that might never get fixed)
* At times if a thread gets stuck it will not exit properly, **recommendation is to always start program from command line**.

## Help
From the main screen and the map screens do `Ctrl-/` (? key) to get keyboard shortcuts. Mouse over on some icons will sometimes show a label or shortcut as well.

## Compile and run
1. Perform the [steps](https://gitlab.com/joshua.tee/wxqt/-/blob/main/README_OS.md) for your operating system, you will probably need 8GB of memory for compilation. I have used a 4GB Raspberry PI 400 (keyboard model) to compile.
2. Download the code and and compile/run
```bash
git clone https://gitlab.com/joshua.tee/wxqt.git
cd wxqt
# NOTE: Windows requires additional steps, please see README_WINDOWS.md
./makeAll.py          # qmake6
./makeAll.py --qt5    # (the name is old) uses the plain `qmake`, when that is the Qt 6.8+ one
```
3. After compilation you can simply launch with script
```bash
./run.bash
```
## Qt 6 note (TODO):
- need to add instructions but use "qmake6" instead
- need 
```bash
qt6-base
qt6-declarative
