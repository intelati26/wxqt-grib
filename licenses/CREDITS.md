# Credits

wxqt is licensed under the GNU GPLv3. It stands on the work of the projects and data providers below; the licences named are theirs. Where a library is only
called as a separate program, or only used to check our own code, that is said.

## Libraries and tools
- **Qt** (LGPLv3 / GPL): the user interface, networking, image drawing. https://www.qt.io
- **GDAL** (MIT, Copyright (c) Frank Warmerdam, Even Rouault and contributors): decodes GRIB2 and NetCDF, warps grids and reads Zarr; called as `gdal_translate`, `gdalwarp`
  and `gdalinfo` programs. https://gdal.org
- **PROJ** (MIT): map projections, through GDAL. https://proj.org
- **ECMWF ecCodes** (Apache License 2.0, Copyright ECMWF): the reference GRIB / BUFR decoder. The values the BUFR track reader's tests expect were read with its tools
  (`tests/hurricane/`), and the open-data GRIB reader for ECMWF's models uses its field names and index (ecCodes is not linked). https://confluence.ecmwf.int/display/ECC
- **SHARPpy** (BSD): the sounding algorithms ported to C++, see `sharppy-notice.md`.
- **libaec** (BSD 2-clause, Mathis Rosenhauer, Moritz Hanke, Joerg Behrens, Luis Kornblueh; its decoder only): vendored in `src/external/aec` to unpack the CCSDS-compressed GRIB2 fields of DWD's ICON, see `src/external/aec/LICENSE.txt`.
- **zstd** (BSD / GPLv2, Meta): vendored for the Zarr reader, see `zstd-LICENSE.txt`.
- **om-file-format** (Open-Meteo, Patrick Zippenfenig; the repository's LICENSE is GPL-2.0, and its TurboPFor compression code, Copyright (C) powturbo, is GPLv2 or later): vendored as the decoder for
  Open-Meteo's `.om` files in `src/external/omfile/`, with `LICENSE` beside it. https://github.com/open-meteo/om-file-format

## Data
- **Open-Meteo.com**: the `.om` files on its open bucket (ICON, UK Met Office, JMA GSM and MSM, ARPEGE and AROME, GRAPES, CMC GDPS, ARPAE ICON-2I, GeoSphere AROME, the Hybrid GEFS mean, the EC46 weekly maps). The data are the output of the weather
  services named in each model's Help page, redistributed by Open-Meteo under its own terms (https://open-meteo.com/en/terms): credit it where the data are shown, and read the terms before any commercial use. Not checked in detail.
- **NOAA / NWS / NCEP / NHC / SPC / WPC / OPC / NESDIS / NSSL / MRMS**: US government works. GFS, GEFS, NBM, HREF, RRFS, REFS, HAFS, GFS-Wave, AIGFS and the rest of the
  model guidance come from NOAA's open data (NOMADS and the AWS Open Data buckets).
- **U.S. Drought Monitor** (produced jointly by the National Drought Mitigation Center at the University of Nebraska-Lincoln, the USDA and NOAA; droughtmonitor.unl.edu): the weekly maps, the change maps and the area statistics on the drought screen.
- **NOAA Climate Prediction Center**: the precipitation totals and departures, the drought outlooks, soil moisture and the standardized precipitation index on the drought screen.
- **ECMWF open data** (CC BY 4.0): "Contains ECMWF open data", see `ecmwf-notice.md`.
- **NWS gridded forecasts** (api.weather.gov) and the **NOAA mapservices outlook layers** (SPC convective and WPC excessive rainfall outlooks): the forecast point card and page.
- **Google DeepMind Weather Lab** cyclone ensembles: used under the terms on their download pages (experimental; not for real world use).
- **CIRA / RAMMB** (Colorado State), **JTWC**, **JMA**, **NOAA PSL** (the NCEP / NCAR reanalysis: the daily means and the daily standard deviations, worked out from its daily averages, for the anomaly, extreme forecast index and standardized anomaly charts), **Natural Earth** (coastlines,
  public domain, see `naturalearth-notice.md`).
- The colour scales of the "model guidance site" look were read from the legends of NCEP's Model Analyses and Guidance pages (https://mag.ncep.noaa.gov).
- **Iowa Environmental Mesonet** (Iowa State University, https://mesonet.agron.iastate.edu): the maps of rain between two dates (Autoplot 84, from NOAA's MRMS), and the archives of radar, satellite, warnings
  and soundings.
- **Highways** (`resourceCreation/res/hwv4.bin`, the lines of the maps without a downloaded base map): U.S. Census Bureau, 2026 TIGER/Line primary and secondary roads; Bureau of
  Transportation Statistics and Federal Highway Administration, North American Roads (National Transportation Atlas Database). Both public domain; joined, thinned and simplified.

## Ideas
- The time bar, the grouped model menu and the compare modes follow the layout of Pivotal Weather's model pages; the code is our own.
- The app began as the Kotlin / C++ weather app of Joshua Tee, see the README.
