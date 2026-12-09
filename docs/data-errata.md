# Data errata

Problems found in the data wxqt reads, as opposed to bugs in wxqt. Each entry says what was seen, how it was checked,
what is not established, and what wxqt does about it. Findings are ours unless an entry says the provider confirmed them.

## 1. SPC mesoanalysis NetCDF (SFCOA-HRRR): u and v turned the wrong way

**Found** 2026-12-04. **Reported to SPC:** not yet. **Confirmed by SPC:** no.

**File:** `https://nomads.ncep.noaa.gov/pub/data/nccf/com/spc_post/prod/spc_post.YYYYMMDD/sfcoa-hrrr/spc_post.tHHz.sfcoa_hrrr.final.nc`,
variables `uwin`, `vwin` (and `uwin_10m`, `vwin_10m`).

**What the file says:** `standard_name = eastward_wind` (and northward), so true east and north.

**What is seen:** speeds are right; the direction is off by an amount that grows with the distance from 97.5 W (the
centre line of the HRRR's Lambert grid): about 30 degrees one way in the East, the other way in the West, nothing in
the middle. The numbers are those of the HRRR's grid-relative winds turned by the grid angle in the wrong direction,
that is, twice the grid angle away from the truth.

**Check against balloons**, 500 mb, 2026-12-04 12Z, 13 soundings (Iowa Environmental Mesonet's RAOB JSON):

| Winds | Average vector miss |
|---|---|
| SFCOA as in the file | 19.7 kt |
| HRRR analysis, turned to true north | 4.6 kt |
| SFCOA, turned back by twice the grid angle | 4.5 kt |

| Station | Balloon | File | Turned back |
|---|---|---|---|
| OKX | 295 / 52 kt | 261 / 49 | 292 / 49 |
| GYX | 300 / 80 | 268 / 73 | 302 / 73 |
| OAK | 325 / 60 | 355 / 59 | 324 / 59 |
| UIL | 360 / 40 | 036 / 40 | 003 / 40 |
| OUN | 245 / 43 | 258 / 42 | 258 / 42 |

**Other checks:** against the HRRR analysis (2026-12-03 18Z) the turned-back winds are within 0.4 to 1.6 kt (root mean
square) at 500 and 850 mb east of 80 W and west of 115 W; the file as it is, 12 to 24 kt. At 10 m the turned-back
winds are closer too (2.5 to 4.0 kt against 4.7 to 9.3), where the analysis also differs from the HRRR by design.

**Not established:**
- Whether SPC's own maps are affected: they may be drawn from other grids. Not compared.
- Balloons cover one time and one level. Surface winds were not checked against observations.
- Whether other `spc_post` NetCDF files (the RRFS fields) have the same.
- Nothing published about it was found in a web search on 2026-12-04.

**The correction** (longitude `lon` in degrees east, `u`, `v` as in the file):

    a = 2 * (lon + 97.5) * sin(38.5 deg)
    east  =  u cos a + v sin a
    north = -u sin a + v cos a

**In wxqt:** applied to every SFCOA wind as it is loaded (`windTurnOf` in `src/gfs/GfsData.cpp`). If SPC fixes the
file, this correction will turn the winds wrong again: repeat the balloon check from time to time, and when the file
changes.

## 2. Related, not data errors

**HRRR, RRFS, NAM-grid files: winds along the grid.** The GRIB files say so (the "components relative to the grid"
flag), so this was wxqt's to handle. wxqt now turns Lambert and polar stereographic winds to true north from the
file's grid description. Rotated latitude/longitude grids (HRDPS, RRFS North America) are not handled yet.

**SFCOA and HRRR heights.** At 500 mb the file's heights are about 10 m below the HRRR analysis and at 850 mb about
8 m above (whole grid), steady over four hours on two days. Cause unknown; no correction is made.

**SFCOA sea level pressure** matched the HRRR analysis's `MSLMA` exactly in those four hours.
