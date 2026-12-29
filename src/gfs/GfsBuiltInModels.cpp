// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/GfsModelFile.h"

// The built-in models that are written as definition files (GfsModelFile.h). The ones that are not (the GFS, the blend, the GEFS, the REFS, the hurricane model, SPC's REFS store) have
// file names or protocols this format does not describe and stay in GfsData.cpp.
const std::vector<std::pair<std::string, std::string>>& GfsModelFile::builtIn() {
    static const std::vector<std::pair<std::string, std::string>> list{
        {"GEOS-FP", R"MODEL(
# NASA's GEOS-FP (Goddard Earth Observing System, forecast): the global 0.25 x 0.3125 degree system of the Global Modeling and Assimilation Office. The files are NetCDF-4, one per hour and
# collection; this reads the hourly time-averaged single-level collection (tavg1_2d_slv_Nx), which has the 2 m and 10 m fields, the sea level pressure and the heights, temperatures and winds
# at 1000, 850, 500 and 250 mb. The 3 hourly pressure-level collection (inst3_3d_asm_Np, 0.5 GB a file) would have every level. The 00Z run goes 10 days, the 12Z 5 days, the others 30 hours.
id = GEOS-FP
label = NASA GMAO GEOS-FP 0.25 degree
kind = netcdf
# the directory is the run; the file name has the run, then the time the average is for (stamped half an hour after the hour it begins); `+` is %2B in a url
url = {@geos-nccs}/Y{year}/M{month}/D{day}/H{cycle}/GEOS.fp.fcst.{file}.{date}_{cycle}%2B{valid}.V01.nc4
file = when level="aerosol" => tavg3_2d_aer_Nx
# the four levels of the hourly collection stay there; every other level is a band of the 3 hourly instantaneous collection (42 levels, 1000 to 0.1 hPa, one variable each: H, T, U, V, QV, OMEGA, EPV)
file = when level~"^(1000|850|500|250) mb$" => tavg1_2d_slv_Nx
file = when level~"^[0-9.]+ mb$" => inst3_3d_asm_Np
file = when level~"cloud layer$" => tavg1_2d_rad_Nx
file = tavg1_2d_slv_Nx
valid_offset = 30
# the instantaneous 3 hour collection is stamped at the hour itself (the offset is from the run's time plus the hour, not added to the 30 minutes of the averages)
valid_offset_file = inst3_3d_asm_Np:0
nc_levels = 1000, 975, 950, 925, 900, 875, 850, 825, 800, 775, 750, 725, 700, 650, 600, 550, 500, 450, 400, 350, 300, 250, 200, 150, 100, 70, 50, 40, 30, 20, 10, 7, 5, 4, 3, 2, 1, 0.7, 0.5, 0.4, 0.3, 0.1
# the 3 hour aerosol averages are stamped in the middle of their period: the one that ends at forecast hour 3 of the 12Z run is 13:30
valid_offset_file = tavg3_2d_aer_Nx:-90
# the NOAA names the charts use -> this file's names
nc_variable = when variable=HGT level~"^(1000|850|500|250) mb$" => H{mb}
nc_variable = when variable=TMP level~"^(1000|850|500|250) mb$" => T{mb}
nc_variable = when variable=UGRD level~"^(1000|850|500|250) mb$" => U{mb}
nc_variable = when variable=VGRD level~"^(1000|850|500|250) mb$" => V{mb}
nc_variable = when variable=SPFH level~"^(1000|850|500|250) mb$" => Q{mb}
nc_variable = when variable=VVEL level~"^(1000|850|500|250) mb$" => OMEGA{mb}
nc_variable = when variable=HGT level~"^[0-9.]+ mb$" => H@lev
nc_variable = when variable=TMP level~"^[0-9.]+ mb$" => T@lev
nc_variable = when variable=UGRD level~"^[0-9.]+ mb$" => U@lev
nc_variable = when variable=VGRD level~"^[0-9.]+ mb$" => V@lev
nc_variable = when variable=SPFH level~"^[0-9.]+ mb$" => QV@lev
nc_variable = when variable=VVEL level~"^[0-9.]+ mb$" => OMEGA@lev
nc_variable = when variable=EPV level~"^[0-9.]+ mb$" => EPV@lev
nc_variable = when variable=TMP level="2 m above ground" => T2M
nc_variable = when variable=SPFH level="2 m above ground" => QV2M
nc_variable = when variable=UGRD level="10 m above ground" => U10M
nc_variable = when variable=VGRD level="10 m above ground" => V10M
nc_variable = when variable=PRMSL => SLP
nc_variable = when variable=PRES level=surface => PS
nc_variable = when variable=LCDC => CLDLOW
nc_variable = when variable=MCDC => CLDMID
nc_variable = when variable=HCDC => CLDHGH
nc_variable = when variable=PWAT => TQV
# Kelvin to degrees C, as the GRIB models arrive
value_offset = TMP:-273.15
# Ertel potential vorticity comes in K m2 / kg / s: to PVU (1e-6 of it)
value_scale = EPV:1000000, LCDC:100, MCDC:100, HCDC:100
# NASA's GrADS Data Server gives one variable at one time of the hourly single-level collection: tried before the 48 MB file
partial = geos-opendap
# the grid is 0.3125 degrees of longitude by 0.25 of latitude: warped to a square 0.25 degree grid
warp = 0.25, -180.0, -90.0, 180.0, 90.0
probe_file = tavg1_2d_slv_Nx
probe_hour = 0
cycle_hours = 6
lag_hours = 8
cycles_to_try = 4
max_parallel = 4
hours = 0-239/1
run_length = 0:240, 12:120, else:30
run_every = 6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, UGRD, VGRD, SPFH, VVEL, PRMSL, PWAT, PRES, RH, LCDC, MCDC, HCDC
clone_fields = HGT|1000 mb, HGT|850 mb, HGT|500 mb, HGT|250 mb, TMP|850 mb, TMP|500 mb, TMP|250 mb, UGRD|850 mb, UGRD|500 mb, UGRD|250 mb, VGRD|850 mb, VGRD|500 mb, VGRD|250 mb, SPFH|850 mb, SPFH|500 mb, SPFH|250 mb, VVEL|500 mb, RH|850 mb, RH|500 mb, RH|250 mb, HGT|925 mb, TMP|925 mb, UGRD|925 mb, VGRD|925 mb, HGT|700 mb, TMP|700 mb, UGRD|700 mb, VGRD|700 mb, HGT|300 mb, TMP|300 mb, UGRD|300 mb, VGRD|300 mb, HGT|200 mb, TMP|200 mb, UGRD|200 mb, VGRD|200 mb, HGT|100 mb, TMP|100 mb, UGRD|100 mb, VGRD|100 mb, HGT|70 mb, TMP|70 mb, UGRD|70 mb, VGRD|70 mb, HGT|50 mb, TMP|50 mb, UGRD|50 mb, VGRD|50 mb, HGT|30 mb, TMP|30 mb, UGRD|30 mb, VGRD|30 mb, HGT|20 mb, TMP|20 mb, UGRD|20 mb, VGRD|20 mb, HGT|10 mb, TMP|10 mb, UGRD|10 mb, VGRD|10 mb, HGT|5 mb, TMP|5 mb, UGRD|5 mb, VGRD|5 mb, HGT|2 mb, TMP|2 mb, UGRD|2 mb, VGRD|2 mb, HGT|1 mb, TMP|1 mb, UGRD|1 mb, VGRD|1 mb
clone_pieces = false
clone_specific_humidity = true
clone_skip = anom, precip, thick, 850_vort_ht, 500_vort_ht, pv_ht, dt_
)MODEL"},
        {"GFS", R"MODEL(
# the GFS: the charts everything else is made from; NOMADS can cut a box of the fields out of a file, which is what a regional chart fetches
id = GFS
variant_label = 0.25 degree
alternate = IFS | ECMWF's global model, from ECMWF's server (a different model, not the same forecast)
label = NOAA/NCEP GFS 0.25 degree
kind = grib
url = {@gfs-aws}/gfs.{date}/{cycle}/atmos/gfs.t{cycle}z.pgrb2.0p25.f{hour3}
subset_url = https://nomads.ncep.noaa.gov/cgi-bin/filter_gfs_0p25.pl?dir=%2Fgfs.{date}%2F{cycle}%2Fatmos&file=gfs.t{cycle}z.pgrb2.0p25.f{hour3}{variables}{levels}&subregion=&leftlon={west}&rightlon={east}&toplat={north}&bottomlat={south}
cycle_hours = 6
lag_hours = 3
# a run is there when its hour 120 is (the end of the hourly part: its first file is up about half an hour before, the 3 hourly rest follows)
probe_hour = 120
hours = 0-243/3, 252-396/12
overlays = true
)MODEL"},
        {"GFS1", R"MODEL(
# the GFS at 1 degree, for quick looks: the same run and the same charts as the 0.25 degree GFS from files a tenth of the size (about 40 MB an hour, 3 hourly to 384; checked 2026-12-12)
id = GFS1
variant_of = GFS
variant_label = 1 degree (quick look)
alternate = GFS | the same model at 0.25 degree (larger files, finer maps)
label = NOAA/NCEP GFS 1 degree (quick look)
source_label = NOAA/NCEP GFS 1 degree
kind = grib
url = {@gfs-aws}/gfs.{date}/{cycle}/atmos/gfs.t{cycle}z.pgrb2.1p00.f{hour3}
cycle_hours = 6
lag_hours = 3
probe_hour = 120
hours = 0-384/3
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, TCDC, GUST, REFC, CRAIN, CSNOW, CFRZR, CICEP, SNOD
clone_levels = 10 mb, 30 mb, 50 mb, 100 mb, 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip_p01
)MODEL"},
        {"GFS05", R"MODEL(
# the GFS at 1 degree, for quick looks: the same run and the same charts as the 0.25 degree GFS from files a tenth of the size (about 40 MB an hour, 3 hourly to 384; checked 2026-12-12)
id = GFS05
variant_of = GFS
variant_label = 0.5 degree
alternate = GFS | the same model at 0.25 degree (larger files, finer maps); GFS1 is the 1 degree one
label = NOAA/NCEP GFS 0.5 degree
source_label = NOAA/NCEP GFS 0.5 degree
kind = grib
url = {@gfs-aws}/gfs.{date}/{cycle}/atmos/gfs.t{cycle}z.pgrb2.0p50.f{hour3}
cycle_hours = 6
lag_hours = 3
probe_hour = 120
hours = 0-384/3
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, TCDC, GUST, REFC, CRAIN, CSNOW, CFRZR, CICEP, SNOD
clone_levels = 10 mb, 30 mb, 50 mb, 100 mb, 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip_p01
)MODEL"},
        {"AQM", R"MODEL(
# NOAA's air quality forecast model, AQMv7 (CMAQ with the emissions of the cities, industry, traffic and fires), the contiguous United States on a 5 km Lambert grid, a run at 06 and 12Z, 72 hourly
# means. A file is one product of one run (all its hours in it, messages of 1 MB each) and has NO index: its index is made from the heads of its messages (index_suffix = .gribscan: see
# GribScanIndex). Each product also has a bias-corrected version (_bc) that the service adjusts with AirNow's observations: its charts have "stat" bc. Published about six hours after the run.
id = AQM
list = true
group = Air quality
label = NOAA/NWS air quality model AQMv7 (CMAQ), 5 km
source_label = NOAA/NWS air quality forecast model AQMv7
kind = grib
url = {@naqfc-aws}/AQMv7/CS/{date}/{cycle}/aqm.t{cycle}z.{file}.{date}.227.grib2
file_default = ave_1hr_pm25
file = when variable=PMTF stat=bc => ave_1hr_pm25_bc
file = when variable=PMTF => ave_1hr_pm25
file = when variable=OZCON stat=bc => ave_1hr_o3_bc
file = when variable=OZCON => ave_1hr_o3
probe_file = ave_1hr_pm25
index_suffix = .gribscan
forecast_text = {hour-1}-{hour} hour ave fcst
cycle_hours = 6
lag_hours = 6
probe_hour = 1
cycles_to_try = 4
warp = 0.05, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 1-72/1
)MODEL"},
        {"NBM", R"MODEL(
# the National Blend of Models: a run every hour (no hour 0 file), a Lambert grid warped to latitude / longitude, only the contiguous United States
id = NBM
label = NOAA/NWS National Blend of Models v4, 2.5 km
kind = grib
url = {@nbm-aws}/blend.{date}/{cycle}/core/blend.t{cycle}z.core.f{hour3}.co.grib2
cycle_hours = 1
lag_hours = 1
probe_hour = 1
cycles_to_try = 8
warp = 0.025, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 1-36/1, 39-192/3, 198-264/6
hourly_runs = true
on_missing = main_run
list = true
)MODEL"},
        {"GEFS", R"MODEL(
# the GEFS: the mean ("avg"), spread ("spr") and members (c00, p01 ... p30) are files of their own, in three sets: the 0.5 degree "a" set, the 0.25 degree surface set "s" (gusts, dew point, visibility,
# helicity, surface-based CAPE and CIN) and the second 0.5 degree set "b" (the most unstable parcel's CAPE). A file here is "<avg|spr|member>-<a|s|b>"; the name is "ge" and its first three letters.
id = GEFS
# the members (the charts made of them, the member picker): the control and the 30
members = c00, p01-p30
member_choices = mean
chance_fields = rain_over, rain_under, temp_under, temp_over, tmin_under, tmax_over, tmax_under, dewpoint_over, heat_over, rh_under, wind_over, gust_over, mslp_under, mslp_over, pw_over, cloud_under, cloud_over, cape_over, mucape_over, z500_over
member_precip = pieces 6
alternate = IFS-ENS | ECMWF's ensemble, from ECMWF's server (a different model, not the same forecast)
label = NOAA/NCEP GEFS 30 member ensemble, 0.5 degree
source_label = NOAA/NCEP GEFS mean and spread, 0.5 degree
kind = grib
url = when file~"-s$" => {@gefs-aws}/gefs.{date}/{cycle}/atmos/pgrb2sp25/ge{file3}.t{cycle}z.pgrb2s.0p25.f{hour3}
url = when file~"-b$" => {@gefs-aws}/gefs.{date}/{cycle}/atmos/pgrb2bp5/ge{file3}.t{cycle}z.pgrb2b.0p50.f{hour3}
url = {@gefs-aws}/gefs.{date}/{cycle}/atmos/pgrb2ap5/ge{file3}.t{cycle}z.pgrb2a.0p50.f{hour3}
file_default = avg-a
file = when variable=GUST,DPT,VIS,HLCY,MSLET stat~"^[cp][0-9][0-9]$" => {stat}-s
file = when variable=GUST,DPT,VIS,HLCY,MSLET stat=spr => spr-s
file = when variable=GUST,DPT,VIS,HLCY,MSLET => avg-s
file = when variable=CAPE,CIN level=surface stat~"^[cp][0-9][0-9]$" => {stat}-s
file = when variable=CAPE,CIN level=surface stat=spr => spr-s
file = when variable=CAPE,CIN level=surface => avg-s
file = when variable=CAPE level~"^255" stat~"^[cp][0-9][0-9]$" => {stat}-b
file = when variable=CAPE level~"^255" stat=spr => spr-b
file = when variable=CAPE level~"^255" => avg-b
file = when stat~"^[cp][0-9][0-9]$" => {stat}-a
file = when stat=spr => spr-a
file = avg-a
default_detail = *
probe_file = avg-a
cycle_hours = 6
lag_hours = 6
probe_hour = 384
hours = 0-384/6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, DPT, GUST, SNOD, WEASD, TMAX, TMIN, HLCY
clone_levels = 10 mb, 50 mb, 100 mb, 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_pieces = true
clone_prefix = "Mean "
clone_plain = precip_p
clone_skip = precip_p06, precip_p24, 500_vort_ht, 850_vort_ht
)MODEL"},
        {"REFS", R"MODEL(
# the RRFS ensemble: each member's files (rrfsens), the ready-made products (refs ensprod: "ens:avrg", "ens:eas", "ens:ffri") and the deterministic RRFS run of the same cycle (rrfs/...) for the charts
# that put it with the members. A member's file is "<m001>/<2dfld|prslev>".
id = REFS
# the five members (m001 is the control); a chart keeps each one's grid under its number
members = m001-m005
member_keys = 1-5
member_label = REFS M{nn}
member_choices = member_charts
chance_fields = rain_over, rain_under, temp_under, temp_over, dewpoint_over, wind_over, gust_over, cape_over
member_forecast = any
member_precip = pieces 1
alternate = SPCREFS | the same RRFS system from SPC's server, as ensemble products (the control member is one of them)
label = NOAA/NCEP REFS, 5 member 3 km ensemble
source_label = NOAA/NCEP REFS
kind = grib
url = when file~"^rrfs/" => {@rrfs-ops}/rrfs.{date}/{cycle}/rrfs.t{cycle}z.{name}.f{hour3}.conus.grib2
url = when file~"^ens:" => {@rrfs-ops}/refs.{date}/{cycle}/ensprod/refs.t{cycle}z.{tail}.f{hour2}.conus.grib2
url = {@rrfs-ops}/rrfsens.{date}/{cycle}/{dir}/rrfs.t{cycle}z.{dir}.{name}nomads.3km.f{hour3}.conus.grib2
file = when stat~"^ens:" => {stat}
file = when stat=rrfs level~"^[0-9]+ mb$" => rrfs/prslev.3km
file = when stat=rrfs => rrfs/2dfld.3km
file = when stat= level~"^[0-9]+ mb$" => m001/prslev
file = when stat= => m001/2dfld
file = when level~"^[0-9]+ mb$" => {stat}/prslev
file = {stat}/2dfld
default_detail = *
probe_file = m001/2dfld
cycle_hours = 6
lag_hours = 5
probe_hour = 60
cycles_to_try = 4
warp = 0.03, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 0-60/1
list = true
)MODEL"},
        {"HAFSA", R"MODEL(
# NCEP's hurricane model, version A, for one storm at a time ({storm} is the NHC number and basin letter, "09l"): a storm-following grid of 0.02 degrees (the atmosphere and the simulated
# satellite are files of their own, 3 hourly to 126 hours), the parent domain's swath, the track, and one file of waves for all the hours (the hour is in the record, not the file name)
id = HAFSA
label = NOAA/NCEP HAFS-A, 2 km storm-following grid
source_label = NOAA/NCEP HAFS-A storm-following grid, 2 km
kind = grib
storm = true
url = when file=swath => {@nomads}/hafs/prod/hfsa.{date}/{cycle}/{storm}.{date}{cycle}.hfsa.parent.swath.grb2
url = when file=trak => {@nomads}/hafs/prod/hfsa.{date}/{cycle}/{storm}.{date}{cycle}.hfsa.trak.atcfunix
url = when file=ww3 => {@nomads}/hafs/prod/hfsa.{date}/{cycle}/{storm}.{date}{cycle}.hfsa.ww3.grb2
url = {@nomads}/hafs/prod/hfsa.{date}/{cycle}/{storm}.{date}{cycle}.hfsa.{file}.f{hour3}.grb2
file_default = storm.atm
file = when stat=swath => swath
file = when stat=ww3 => ww3
file = when variable~"^var" => storm.sat
file = storm.atm
default_detail = *
extra_missing = 9999
probe_file = storm.atm
cycle_hours = 6
lag_hours = 4
probe_hour = 126
max_parallel = 4
cycles_to_try = 4
sectors = storm
hours = 0-126/3
on_missing = previous_cycle
list = true
)MODEL"},
        {"HAFSB", R"MODEL(
# NCEP's hurricane model, version B, for one storm at a time ({storm} is the NHC number and basin letter, "09l"): a storm-following grid of 0.02 degrees (the atmosphere and the simulated
# satellite are files of their own, 3 hourly to 126 hours), the parent domain's swath, the track, and one file of waves for all the hours (the hour is in the record, not the file name)
id = HAFSB
label = NOAA/NCEP HAFS-B, 2 km storm-following grid
source_label = NOAA/NCEP HAFS-B storm-following grid, 2 km
kind = grib
storm = true
url = when file=swath => {@nomads}/hafs/prod/hfsb.{date}/{cycle}/{storm}.{date}{cycle}.hfsb.parent.swath.grb2
url = when file=trak => {@nomads}/hafs/prod/hfsb.{date}/{cycle}/{storm}.{date}{cycle}.hfsb.trak.atcfunix
url = when file=ww3 => {@nomads}/hafs/prod/hfsb.{date}/{cycle}/{storm}.{date}{cycle}.hfsb.ww3.grb2
url = {@nomads}/hafs/prod/hfsb.{date}/{cycle}/{storm}.{date}{cycle}.hfsb.{file}.f{hour3}.grb2
file_default = storm.atm
file = when stat=swath => swath
file = when stat=ww3 => ww3
file = when variable~"^var" => storm.sat
file = storm.atm
default_detail = *
extra_missing = 9999
probe_file = storm.atm
cycle_hours = 6
lag_hours = 4
probe_hour = 126
max_parallel = 4
cycles_to_try = 4
sectors = storm
hours = 0-126/3
on_missing = previous_cycle
list = true
)MODEL"},
        {"CFS30", R"MODEL(
# the CFSv2's next 7, 14, 30, 60 or 90 days (the forecast hour is the stretch: 168 ... 2160) against the CFS's own normal: the four newest runs' fields of 40 times each (every third day, four times a day) from NOAA's open bucket, read by byte range by the program's own loader
# (registered for this id). The url is the run's first file, there to see that the run is: the run is the CFS's own.
id = CFS30
label = NOAA/NCEP CFSv2 the next days against its normal (a week to 90 days; the mean of the four newest runs)
source_label = NOAA/NCEP CFSv2, the next 30 days against the CFS normal
kind = custom
url = {@cfs-aws}/cfs.{date}/{cycle}/time_grib_01/{file}.01.{date}{cycle}.daily.grb2
file_default = tmp2m
probe_file = tmp2m
probe_hour = 6
cycle_hours = 6
lag_hours = 8
cycles_to_try = 6
max_parallel = 4
warp = 1.0, -180.0, -90.0, 180.0, 90.0
sectors = world
hours = 168-168/1, 336-336/1, 720-720/1, 1440-1440/1, 2160-2160/1
run_every = 6
list = true
)MODEL"},
        {"MPAS-HT", R"MODEL(
# NSSL's experimental MPAS run started from the HRRR (MPAS-HTPO-NSSL on cams.nssl.noaa.gov): 3 km over the contiguous United States, every 6 hours to 48 hours, with TEMPO microphysics. NSSL posts each run as
# one tar of gzipped GRIB2 files, an hour each; the tar is read by range and only the hour it needs is taken out (kind = tar). The tar appears when the run is done, about 8 hours after
# its time. Experimental research output of the NOAA National Severe Storms Laboratory: not for forecasting.
id = MPAS-HT
source_check = off | experimental NSSL run, its server is not kept up
label = NSSL experimental MPAS-HTPO, 3 km (research output, not for forecasting)
source_label = NOAA/NSSL experimental MPAS-HTPO (started from the HRRR), research output: not for forecasting
group = Convection allowing
kind = tar
url = {@nssl-thredds}/NSSL-MPAS/{year}/{yy}{month}{day}{cycle}_mpasht2.tar
tar_member = mpasht2_nssl_{date}{cycle}f{hour2}.grib2.gz
probe_hour = 0
cycle_hours = 6
lag_hours = 9
cycles_to_try = 6
max_parallel = 2
warp = 0.03, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 0-48/1
run_length = every 6 : 48 , else : 48
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, PWAT, CAPE, CIN, TCDC, GUST, WEASD, SNOD, REFC, HLCY, VIS, PRATE
clone_levels = 250 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
# the files have specific humidity on the pressure levels, not relative: the charts of relative humidity are worked out from it, with the temperature
clone_specific_humidity = true
# (the files' accumulated snow water (WEASD) is zero everywhere, the percent frozen (CPOFP) is never above zero, and the first hour has no snow depth: so no snowfall at 10:1 and no change from the start; the snow depth at the hour is the snow chart)
clone_skip = anom, snodpth_chng
clone_pieces = false
)MODEL"},
        {"MPAS-RN", R"MODEL(
# NSSL's second experimental MPAS run on its data server ("mpasrn" tars, 00Z and 12Z, about 15 hours after the run time), started from the experimental EMC RRFS with the NSSL 2-moment microphysics (the CAMs page says so): 3 km over the contiguous United States,
# to 84 hours; the same GRIB2 files and the same loader as the MPAS-HT. Experimental research output of the NOAA National Severe Storms Laboratory: not for forecasting.
id = MPAS-RN
source_check = off | experimental NSSL run, its server is not kept up
label = NSSL experimental MPAS-RN, 3 km, started from the RRFS (research output, not for forecasting)
source_label = NOAA/NSSL experimental MPAS-RN (started from the EMC RRFS), research output: not for forecasting
group = Convection allowing
kind = tar
url = {@nssl-thredds}/NSSL-MPAS/{year}/{yy}{month}{day}{cycle}_mpasrn.tar
tar_member = mpasrn_nssl_{date}{cycle}f{hour2}.grib2.gz
probe_hour = 0
cycle_hours = 12
lag_hours = 15
cycles_to_try = 6
max_parallel = 2
warp = 0.03, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 0-84/1
run_length = every 12 : 84 , else : 84
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, PWAT, CAPE, CIN, TCDC, GUST, WEASD, SNOD, REFC, HLCY, VIS, PRATE
clone_levels = 250 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
# (specific humidity on the pressure levels, as the MPAS-HT)
clone_specific_humidity = true
# (the files' accumulated snow water (WEASD) is zero everywhere, the percent frozen (CPOFP) is never above zero, and the first hour has no snow depth: so no snowfall at 10:1 and no change from the start; the snow depth at the hour is the snow chart)
clone_skip = anom, snodpth_chng
clone_pieces = false
)MODEL"},
        {"WPC-PPP", R"MODEL(
# the Weather Prediction Center's probabilistic precipitation portal (CONUS, public domain): the blend's amounts of rain, snow and freezing rain in 24, 36, 48 and 72 hour periods, expected, at a percentile or
# as the chance of an amount, a new run every hour. Each product is a zip of contour bands (a shapefile) filled onto a grid by the program's own loader (registered for this id). The forecast "hour" is
# the end of the period in hours from the run (the portal's own numbers: they depend on the run's hour, so each chart lists the hours its run has). The url is only there to see that the run is.
id = WPC-PPP
label = NOAA/WPC probabilistic precipitation portal (24 to 72 hour rain, snow and ice amounts and chances)
source_label = NOAA/NCEP WPC probabilistic precipitation portal
group = Probabilistic precipitation
kind = custom
url = {@wpc-ppp}/co/gis/ppp_gis_co_24hr_{date}{cycle}/ppp_co_24hr_expected_qpf_in_{date}{cycle}f{hour3}.zip
probe_hour = 24
cycle_hours = 1
lag_hours = 1
cycles_to_try = 8
max_parallel = 3
warp = 0.05, -130.0, 20.0, -60.0, 55.0
sectors = conus
hours = 19-73/1
run_every = 1
list = true
)MODEL"},
        {"EC46", R"MODEL(
# the ECMWF's extended range forecast (46 days): the mean of its 51 members for each week, from Open-Meteo's seasonal API (no key), read by the program's own loader (registered for this id). A forecast
# "hour" is a week (168 hours each). The url is only there to see that the service answers: a run is the day.
id = EC46
label = ECMWF EC46 extended range (weekly ensemble mean; data by Open-Meteo.com)
source_label = ECMWF EC46 weekly ensemble mean, data by Open-Meteo.com
kind = custom
url = {@openmeteo-seasonal}/v1/seasonal?latitude=40&longitude=-100&weekly=temperature_2m_mean&timezone=UTC
# the run is found by reading this url (a reply that begins with "{"): its "index" is the url itself
index_format = ecmwf
index_suffix = &timezone=UTC
index_replaces = &timezone=UTC
probe_hour = 0
cycle_hours = 24
lag_hours = 0
cycles_to_try = 2
max_parallel = 2
warp = 0.5, -180.0, -60.0, 180.0, 80.0
sectors = world
hours = 0-840/168
run_every = 24
list = true
)MODEL"},
        {"SEAS5", R"MODEL(
# the ECMWF's seasonal forecast (7 months): the mean of its 51 members for each month, from Open-Meteo's seasonal API (no key), read by the program's own loader (registered for this id). A forecast
# "hour" is a month (720 hours each). The url is only there to see that the service answers: a run is the day.
id = SEAS5
label = ECMWF SEAS5 seasonal forecast (monthly ensemble mean; data by Open-Meteo.com)
source_label = ECMWF SEAS5 monthly ensemble mean, data by Open-Meteo.com
kind = custom
url = {@openmeteo-seasonal}/v1/seasonal?latitude=40&longitude=-100&weekly=temperature_2m_mean&timezone=UTC
# the run is found by reading this url (a reply that begins with "{"): its "index" is the url itself
index_format = ecmwf
index_suffix = &timezone=UTC
index_replaces = &timezone=UTC
probe_hour = 0
cycle_hours = 24
lag_hours = 0
cycles_to_try = 2
max_parallel = 2
warp = 0.5, -180.0, -60.0, 180.0, 80.0
sectors = world
hours = 0-3600/720
run_every = 24
list = true
)MODEL"},
        {"SPCREFS", R"MODEL(
# SPC's REFS ensemble products, an open Zarr store a cycle: read by the program's own reader (the loader registered for this id), not by a download; the file is the store's own path
id = SPCREFS
alternate = REFS | the same ensemble from NOAA's AWS bucket (members and products)
label = SPC REFS ensemble products (open Zarr data)
kind = custom
url = {@spc-refs}/{year}/{month}/{day}/refs-spc_{date}_{cycle}00.zarr{/file}
probe_file = .zgroup
probe_hour = 0
cycle_hours = 6
lag_hours = 3
cycles_to_try = 6
max_parallel = 4
warp = 0.03, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 1-60/1
run_every = 6
list = true
)MODEL"},
        {"AIGFS", R"MODEL(
# NOAA's AI global model (GraphCast based): the pressure levels and the surface are files of their own
id = AIGFS
alternate = AIFS | ECMWF's AI global model, from ECMWF's server (a different model)
label = NOAA/NCEP AIGFS 0.25 degree (an AI model; experimental)
source_label = NOAA/NCEP AIGFS 0.25 degree (an AI model)
kind = grib
url = {@aigfs-aws}/aigfs.{date}/{cycle}/model/atmos/grib2/aigfs.t{cycle}z.{file}.f{hour3}.grib2
file_default = pres
file = when level~" mb$" => pres
file = sfc
probe_file = pres
cycle_hours = 6
lag_hours = 4
probe_hour = 0
hours = 0-384/6
overlays = true
list = true
clone = true
# the fields the two files have (checked in the index of a run: pressure levels HGT TMP UGRD VGRD VVEL SPFH at 13 levels; surface TMP and DPT at 2 m, UGRD and VGRD at 10 and 100 m, PRMSL, PRES, APCP):
# every chart that can be drawn from them is offered, and the ones that need a humidity are worked out (relative humidity from the specific humidity, 2 m humidity from the temperature and dewpoint)
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, SPFH, PRMSL, DPT, APCP
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb
clone_skip = precip_p01, precip_p03
clone_specific_humidity = true
)MODEL"},
        {"IFS", R"MODEL(
# ECMWF's open data (CC BY 4.0), replicated on Google's storage: a JSON index beside each file. Since the 06Z run of 2026-10-20 the 0.1 degree set is the default: two files a step, the
# pressure levels (350 MB) and the surface fields (80-100 MB), each with its index (so only the records of a chart are read), posted about 2 hours after the 0.25 degree files (until they are there a new run is read from the 0.25 degree file, `lag_hours` is for that). The 00Z and 12Z
# runs go to 360 hours, the 06Z and 18Z to 144. The runs before it are read from the 0.25 degree file.
id = IFS
variant_label = 0.1 degree
alternate = GFS | NOAA's global model, from NOAA's AWS bucket (a different model)
label = ECMWF IFS 0.1 degree (open data, CC BY 4.0)
legacy_label = ECMWF IFS 0.25 degree (open data, CC BY 4.0)
run_note = 0.1 degree
legacy_run_note = 0.25 degree
kind = grib
url = {@ecmwf-gcs}/{date}/{cycle}z/ifs/0p1/oper/{date}{cycle}0000-{hour}h-oper-fc-{file}.grib2
legacy_url = 2026102006 => {@ecmwf-gcs}/{date}/{cycle}z/ifs/0p25/oper/{date}{cycle}0000-{hour}h-oper-fc.grib2
file_default = sfc
file = when level~"^[0-9]+ mb$" => pl
file = sfc
probe_file = sfc
index_format = ecmwf
index_suffix = .index
index_replaces = .grib2
value_scale = APCP:1000, TCDC:100, LCDC:100, MCDC:100, HCDC:100
cycle_hours = 6
lag_hours = 8
probe_hour = 0
hours = 0-144/3, 150-360/6
run_length = 0:360, 12:360, else:144
run_every = 6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, SPFH, PRMSL, DPT, GUST, TCDC, PWAT, CAPE, APCP, PRATE, LCDC, MCDC, HCDC, CRAIN, CSNOW, CFRZR, CICEP
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb, 10 mb
clone_pieces = false
clone_skip = precip_p01
)MODEL"},
        {"IFS25", R"MODEL(
id = IFS25
variant_of = IFS
variant_label = 0.25 degree (posted about 2 hours earlier)
alternate = IFS | the same forecast at 0.1 degree (larger files, finer maps, posted about 2 hours later)
label = ECMWF IFS 0.25 degree (open data, CC BY 4.0; posted about 2 hours before the 0.1 degree set)
run_note = 0.25 degree
kind = grib
url = {@ecmwf-gcs}/{date}/{cycle}z/ifs/0p25/oper/{date}{cycle}0000-{hour}h-oper-fc.grib2
index_format = ecmwf
index_suffix = .index
index_replaces = .grib2
value_scale = APCP:1000, TCDC:100, LCDC:100, MCDC:100, HCDC:100
cycle_hours = 6
lag_hours = 8
probe_hour = 0
hours = 0-144/3, 150-360/6
run_length = 0:360, 12:360, else:144
run_every = 6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, SPFH, PRMSL, DPT, GUST, TCDC, PWAT, CAPE, APCP, PRATE, LCDC, MCDC, HCDC, CRAIN, CSNOW, CFRZR, CICEP
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb, 10 mb
clone_pieces = false
clone_skip = precip_p01
)MODEL"},
        {"IFS-ENS", R"MODEL(
# ECMWF's ensemble (ENS): 50 members of the physical model, each a message of the step's file (4 GB a step, read by its JSON index); a member is chosen by its number (`stat` e01 ... e50)
id = IFS-ENS
members = e01-e50
member_choices = member_charts
chance_fields = rain_over, rain_under, temp_under, temp_over, wind_over, gust_over, mslp_under, mslp_over, cape_over
member_precip = total 0-{hour} hour acc fcst
alternate = GEFS | NOAA's ensemble, from NOAA's AWS bucket (a different model)
label = ECMWF IFS ensemble (ENS), 50 members, 0.25 degree (open data, CC BY 4.0)
kind = grib
url = {@ecmwf-gcs}/{date}/{cycle}z/ifs/0p25/enfo/{date}{cycle}0000-{hour}h-enfo-ef.grib2
index_format = ecmwf
index_suffix = .index
index_replaces = .grib2
value_scale = APCP:1000, WEASD:1000, LCDC:100, MCDC:100, HCDC:100
cycle_hours = 6
lag_hours = 9
probe_hour = 0
max_parallel = 6
hours = 0-144/3, 150-360/6
run_length = 0:360, 12:360, else:144
run_every = 6
list = true
)MODEL"},
        {"AIFS-ENS", R"MODEL(
# ECMWF's AI ensemble (AIFS ENS): 50 perturbed members (the control is a file of its own, `cf`, left out as the IFS ensemble's is), the 6 hourly steps to 360 hours, a run every 6 hours
# (checked 2026-12-14 in the bucket: pf files of 2.9 GB a step, each with a JSON index of its messages, whole run posted about 7 hours after its time; fields 2t 2d 10u 10v 100u 100v msl sp tcw tp cp sf hcc mcc lcc tcc ssrd strd
# and on pressure levels z t u v w q). A member is chosen by its number (`stat` e01 ... e50), as for the IFS ensemble.
id = AIFS-ENS
members = e01-e50
member_choices = member_charts
chance_fields = rain_over, rain_under, temp_under, temp_over, wind_over, mslp_under, mslp_over
member_precip = total 0-{hour} hour acc fcst
alternate = IFS-ENS | ECMWF's physical ensemble (a different model, not the same forecast)
label = ECMWF AIFS ensemble (AIFS ENS), 50 members, 0.25 degree (an AI model; open data, CC BY 4.0)
source_label = ECMWF AIFS ensemble (an AI model)
kind = grib
url = {@ecmwf-gcs}/{date}/{cycle}z/aifs-ens/0p25/enfo/{date}{cycle}0000-{hour}h-enfo-pf.grib2
index_format = ecmwf
index_suffix = .index
index_replaces = .grib2
# (the AIFS gives the precipitation in millimeters already, the cloud as percent: as the single AIFS; its height is the geopotential z in m2/s2 (no gh in these files): 1 / 9.80665 makes meters of it)
value_scale = TCDC:100, HGT:0.10197162
cycle_hours = 6
lag_hours = 8
probe_hour = 0
max_parallel = 6
hours = 0-360/6
run_every = 6
list = true
)MODEL"},
        {"ENS-ALL", R"MODEL(
# the ECMWF ensemble, the GEFS and the GEPS read together as one ensemble: its run is the ECMWF's (the 00Z and 12Z are the runs all three make), the members of the others are read by the
# charts for the same valid time (GfsRender, pool); this file is only the ECMWF's index and the hours the three share
id = ENS-ALL
# the ensembles pooled, and the letter of each one's members (I07 is the ECMWF's member 7)
pool = IFS-ENS I, GEFS G, GEPS C
label = All ensembles pooled: ECMWF ENS, GEFS and GEPS (102 members), 0.5 degree
kind = grib
url = {@ecmwf-gcs}/{date}/{cycle}z/ifs/0p25/enfo/{date}{cycle}0000-{hour}h-enfo-ef.grib2
index_format = ecmwf
index_suffix = .index
index_replaces = .grib2
cycle_hours = 12
lag_hours = 10
probe_hour = 0
max_parallel = 6
hours = 6-240/6
run_length = 0:240, 12:240, else:240
run_every = 12
list = true
)MODEL"},
        {"AIFS", R"MODEL(
# ECMWF's open data (CC BY 4.0), replicated on Google's storage: a JSON index beside each file
id = AIFS
alternate = AIGFS | NOAA's AI global model, from NOAA's AWS bucket (a different model)
label = ECMWF AIFS 0.25 degree (an AI model; open data, CC BY 4.0)
kind = grib
url = {@ecmwf-gcs}/{date}/{cycle}z/aifs-single/0p25/oper/{date}{cycle}0000-{hour}h-oper-fc.grib2
index_format = ecmwf
index_suffix = .index
index_replaces = .grib2
# the AIFS gives the precipitation in millimeters already (the IFS gives meters)
value_scale = TCDC:100
# (its low, middle and high cloud are percent already, unlike the IFS's fractions: checked 16 Nov 2026, a max of 10000 with the scale)
cycle_hours = 6
lag_hours = 8
probe_hour = 0
hours = 0-360/6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, SPFH, PRMSL, DPT, GUST, TCDC, APCP, PRATE, LCDC, MCDC, HCDC
# the open data has specific humidity on the pressure levels, not relative: the charts of relative humidity are worked out from it, with the temperature
clone_specific_humidity = true
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb
clone_pieces = false
clone_skip = precip_p01, precip_p03, 1000_500_thick, 1000_850_thick, 850_700_thick, 850_temp_mslp_precip, 10m_wnd_precip
)MODEL"},
        {"HRDPS", R"MODEL(
# Canada's High Resolution Deterministic Prediction System: 2.5 km over Canada and the northern United States (a rotated latitude / longitude grid, put on a regular 0.05 degree one), every
# 6 hours to 48 hours, from Environment and Climate Change Canada's Datamart. A file for each field and hour (3 to 4 MB); only the last day or two are kept there.
id = HRDPS
alternate = RRFS-NA | NOAA's 3 km North America model, from NOAA's AWS bucket (a different model)
label = Canadian ECCC HRDPS 2.5 km (Canada and the northern US)
kind = whole
url = {@msc-datamart}/{date}/WXO-DD/model_hrdps/continental/2.5km/{cycle}/{hour3}/{date}T{cycle}Z_MSC_HRDPS_{file}_RLatLon0.0225_PT{hour3}H.grib2
file = when level~"^[0-9]+ mb$" => {variable}_ISBL_{mb4}
file = when variable=GUST => GUST_AGL-10m
file = when level="2 m above ground" => {variable}_AGL-2m
file = when level="10 m above ground" => {variable}_AGL-10m
file = when level="mean sea level" => PRMSL_MSL
file = {variable}_Sfc
probe_file = TMP_AGL-2m
probe_hour = 0
cycle_hours = 6
lag_hours = 5
cycles_to_try = 4
max_parallel = 4
warp = 0.05, -165.0, 20.0, -45.0, 78.0
sectors = world
hours = 0-48/1
run_every = 6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, CAPE, TCDC, GUST, SPFH, SNOD, APCP
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
# (the running total of the precipitation, APCP_Sfc, is in each file: the 1 to 48 hour amounts and the snowfall from the snow depth's rises come from it as for the GFS; the model's own thickness charts are not made)
clone_skip = anom, precip_p36, precip_p48, precip_p60, 1000_500_thick, 1000_850_thick, 850_700_thick, 850_temp_mslp_precip, 10m_wnd_precip
clone_pieces = false
)MODEL"},
        {"RDPS", R"MODEL(
# Canada's Regional Deterministic Prediction System: 10 km over North America, the Arctic and the oceans round them (a rotated latitude / longitude grid, put on a regular 0.15 degree one), a run at 00, 06, 12
# and 18Z, hourly to 84 hours, from Environment and Climate Change Canada's Datamart. A file for each field and hour (0.5 to 2 MB); only the last day or two are kept there. It has the snow depth and the
# running total of the precipitation, so the charts of rain and snowfall (from the snow depth's rises) are here as for the GFS.
id = RDPS
alternate = RAP | NOAA's 13 km Rapid Refresh, from NOAA's AWS bucket (a different model)
label = Canadian ECCC RDPS 10 km (North America)
group = Regional
kind = whole
url = {@msc-datamart}/{date}/WXO-DD/model_rdps/10km/{cycle}/{hour3}/{date}T{cycle}Z_MSC_RDPS_{file}_RLatLon0.09_PT{hour3}H.grib2
file = when variable=HGT level~"^[0-9]+ mb$" => GeopotentialHeight_IsbL-{mb4}
file = when variable=TMP level~"^[0-9]+ mb$" => AirTemp_IsbL-{mb4}
file = when variable=RH level~"^[0-9]+ mb$" => RelativeHumidity_IsbL-{mb4}
file = when variable=UGRD level~"^[0-9]+ mb$" => WindU_IsbL-{mb4}
file = when variable=VGRD level~"^[0-9]+ mb$" => WindV_IsbL-{mb4}
file = when variable=TMP level="2 m above ground" => AirTemp_AGL-2m
file = when variable=DPT level="2 m above ground" => DewPoint_AGL-2m
file = when variable=RH level="2 m above ground" => RelativeHumidity_AGL-2m
file = when variable=UGRD level="10 m above ground" => WindU_AGL-10m
file = when variable=VGRD level="10 m above ground" => WindV_AGL-10m
file = when variable=GUST => WindGust_AGL-10m
file = when variable=PRMSL => Pressure_MSL
file = when variable=CAPE => CAPE_Sfc
file = when variable=TCDC => TotalCloudCover_Sfc
file = when variable=APCP => Precip-Accum_Sfc
file = when variable=SNOD => SnowDepth_Sfc
file = when variable=WEASN => Snow-Accum_Sfc
file = when variable=WEAFR => FreezingRain-Accum_Sfc
file = when variable=WEAPE => IcePellets-Accum_Sfc
file = when variable=WEASN => WEASN_Sfc
file = when variable=WEAFR => WEAFR_Sfc
file = when variable=WEAPE => WEAPE_Sfc
file = none
probe_file = AirTemp_AGL-2m
probe_hour = 0
cycle_hours = 6
lag_hours = 4
cycles_to_try = 4
max_parallel = 4
warp = 0.15, -180.0, 0.0, 179.85, 90.0
sectors = world
hours = 0-84/1
run_every = 6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, CAPE, TCDC, GUST, SNOD, APCP
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip_p60, 1000_500_thick, 1000_850_thick, 850_700_thick, 850_temp_mslp_precip, 10m_wnd_precip
clone_pieces = false
)MODEL"},
        {"ICON-D2", R"MODEL(
# DWD's ICON-D2: 2.2 km over Germany and the countries round it, a run every 3 hours to 48 hours, hourly, from DWD's open data (v1/m/icon-d2): the fields are on ICON's triangular grid, unpacked in the program and put
# on a regular 0.02 degree grid by the nearest point (see ICON). Pressure levels 1000 to 200 hPa. The geopotential is in m2/s2 (x 0.1019716).
id = ICON-D2
label = DWD ICON-D2 2.2 km (Germany and central Europe)
group = Convection allowing
kind = whole
url = {@dwd-opendata}/v1/m/icon-d2/p/{file}/r/{year}-{month}-{day}T{cycle}%3A00/s/PT{hour3}H00M.grib2
file = when variable=HGT level~"^[0-9]+ mb$" => FI/lvt1/100/lv1/{pa}
file = when variable=TMP level~"^[0-9]+ mb$" => T/lvt1/100/lv1/{pa}
file = when variable=RH level~"^[0-9]+ mb$" => RELHUM/lvt1/100/lv1/{pa}
file = when variable=UGRD level~"^[0-9]+ mb$" => U/lvt1/100/lv1/{pa}
file = when variable=VGRD level~"^[0-9]+ mb$" => V/lvt1/100/lv1/{pa}
file = when variable=TMP level="2 m above ground" => T_2M
file = when variable=DPT level="2 m above ground" => TD_2M
file = when variable=RH level="2 m above ground" => RELHUM_2M
file = when variable=UGRD level="10 m above ground" => U_10M
file = when variable=VGRD level="10 m above ground" => V_10M
file = when variable=GUST => VMAX_10M
file = when variable=PRMSL => PMSL
file = when variable=CAPE => CAPE_ML
file = when variable=TCDC => CLCT
file = when variable=LCDC => CLCL
file = when variable=MCDC => CLCM
file = when variable=HCDC => CLCH
file = when variable=APCP => TOT_PREC
file = when variable=SNOD => H_SNOW
file = none
unstructured = CLAT, CLON, 0.05
value_scale = HGT:0.1019716
warp = 0.02, -3.9, 43.2, 20.3, 58.1
probe_file = T_2M
probe_hour = 0
cycle_hours = 3
lag_hours = 2
cycles_to_try = 6
max_parallel = 4
hours = 0-48/1
run_every = 3
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, CAPE, TCDC, GUST, SNOD, APCP, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb
clone_skip = anom, 1000_500_thick, 1000_850_thick, 850_700_thick, 850_temp_mslp_precip, 10m_wnd_precip
clone_pieces = false
)MODEL"},
        {"ICON", R"MODEL(
# DWD's global ICON (13 km): a run every 6 hours, hourly to 78 hours and 3 hourly after, to 180 hours (00 and 12Z) or 120 (06 and 18Z). DWD's open data (opendata.dwd.de/weather/nwp/v1/m/icon) has a file for each field,
# level and hour (3 MB) on ICON's own triangular grid, packed with CCSDS: it is unpacked in the program (libaec) and put on a regular 0.15 degree grid by the nearest point of the triangles (the places of the points are two more
# files of the model, CLAT and CLON, read once and kept). The geopotential is in m2/s2 (the charts' heights are in meters: x 0.1019716). 18 pressure levels from 1000 to 30 hPa.
id = ICON
alternate = GFS | NOAA's global model, from NOAA's AWS bucket (a different model)
label = DWD ICON global 13 km
group = Global
kind = whole
url = {@dwd-opendata}/v1/m/icon/p/{file}/r/{year}-{month}-{day}T{cycle}%3A00/s/PT{hour3}H00M.grib2
file = when variable=HGT level~"^[0-9]+ mb$" => FI/lvt1/100/lv1/{pa}
file = when variable=TMP level~"^[0-9]+ mb$" => T/lvt1/100/lv1/{pa}
file = when variable=RH level~"^[0-9]+ mb$" => RELHUM/lvt1/100/lv1/{pa}
file = when variable=UGRD level~"^[0-9]+ mb$" => U/lvt1/100/lv1/{pa}
file = when variable=VGRD level~"^[0-9]+ mb$" => V/lvt1/100/lv1/{pa}
file = when variable=TMP level="2 m above ground" => T_2M
file = when variable=DPT level="2 m above ground" => TD_2M
file = when variable=RH level="2 m above ground" => RELHUM_2M
file = when variable=UGRD level="10 m above ground" => U_10M
file = when variable=VGRD level="10 m above ground" => V_10M
file = when variable=GUST => VMAX_10M
file = when variable=PRMSL => PMSL
file = when variable=CAPE => CAPE_ML
file = when variable=TCDC => CLCT
file = when variable=LCDC => CLCL
file = when variable=MCDC => CLCM
file = when variable=HCDC => CLCH
file = when variable=APCP => TOT_PREC
file = when variable=SNOD => H_SNOW
file = none
unstructured = CLAT, CLON, 0.5
value_scale = HGT:0.1019716
warp = 0.15, -180.0, -90.0, 180.0, 90.0
probe_file = T_2M
probe_hour = 0
cycle_hours = 6
lag_hours = 4
cycles_to_try = 4
max_parallel = 4
hours = 0-78/1, 81-180/3
run_length = 0:180, 12:180, else:120
run_every = 6
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, CAPE, TCDC, GUST, SNOD, APCP, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb
clone_skip = anom, 1000_500_thick, 1000_850_thick, 850_700_thick, 850_temp_mslp_precip, 10m_wnd_precip
clone_pieces = false
)MODEL"},
        {"UKMO", R"MODEL(
# The Met Office's global deterministic model (about 10 km: 2560 x 1920 points, 0.140625 by 0.09375 degrees, put on a square 0.09375 degree grid), as Open-Meteo keeps it (open-meteo/om-file-format).
# Hourly to 54 hours, then 3 hourly; the 00Z and 12Z runs go to 7 days, the others to 60 hours. The winds are given as speed and direction (`speed/direction`) and made into components.
id = UKMO
group = Global
label = UK Met Office global 10 km (via Open-Meteo)
source_label = UK Met Office global 10 km, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/ukmo_global_deterministic_10km/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_speed_{mb}hPa/wind_direction_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_speed_{mb}hPa/wind_direction_{mb}hPa
nc_variable = when variable=UGRD level="10 m above ground" => wind_speed_10m/wind_direction_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_speed_10m/wind_direction_10m
nc_variable = when variable=GUST => wind_gusts_10m
nc_variable = when variable=CAPE => cape
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=PRMSL => pressure_msl
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
value_scale = PRMSL:100
probe_hour = 0
cycle_hours = 6
lag_hours = 7
cycles_to_try = 4
max_parallel = 3
hours = 0-54/1, 57-144/3, 150-168/6
run_length = 0:168, 12:168, else:60
run_every = 6
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, PRMSL, CAPE, TCDC, GUST, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 100 mb, 50 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"GSM", R"MODEL(
# The Japan Meteorological Agency's Global Spectral Model on a regular 0.5 degree grid, as Open-Meteo keeps it (open-meteo/om-file-format). Every 6 hours, 6 hourly to 132 hours; the 00Z and 12Z runs
# go to 11 days. No gusts, CAPE or 2 m dew point in these files.
id = GSM
group = Global
label = JMA GSM global 0.5 degree (via Open-Meteo)
source_label = JMA GSM global 0.5 degree, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/jma_gsm/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_u_component_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_v_component_{mb}hPa
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=PRMSL => pressure_msl
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
# the file's heights are the geometric height divided by 9.80665 (581.7 for the 5704 m of the 500 mb surface; Open-Meteo's API converts them back)
value_scale = PRMSL:100, HGT:9.80665
probe_hour = 0
cycle_hours = 6
lag_hours = 10
cycles_to_try = 4
max_parallel = 3
hours = 0-264/6
run_length = 0:264, 12:264, else:132
run_every = 6
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, PRMSL, TCDC, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"ARPEGE", R"MODEL(
# Meteo-France's global ARPEGE on a regular 0.25 degree grid, as Open-Meteo keeps it (open-meteo/om-file-format). Hourly to 48 hours, then 3 hourly to 102; a run every 6 hours.
id = ARPEGE
group = Global
label = Meteo-France ARPEGE global 0.25 degree (via Open-Meteo)
source_label = Meteo-France ARPEGE global 0.25 degree, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/meteofrance_arpege_world025/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_u_component_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_v_component_{mb}hPa
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=GUST => wind_gusts_10m
nc_variable = when variable=CAPE => cape
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=PRMSL => pressure_msl
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
value_scale = PRMSL:100
probe_hour = 0
cycle_hours = 6
lag_hours = 5
cycles_to_try = 4
max_parallel = 3
hours = 0-48/1, 51-102/3
run_every = 6
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, PRMSL, CAPE, TCDC, GUST, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 100 mb, 50 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"GRAPES", R"MODEL(
# The China Meteorological Administration's GRAPES global model on a regular 0.125 degree grid, as Open-Meteo keeps it (open-meteo/om-file-format). 3 hourly to 5 days, a run every 6 hours.
id = GRAPES
group = Global
label = CMA GRAPES global 0.125 degree (via Open-Meteo)
source_label = CMA GRAPES global 0.125 degree, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/cma_grapes_global/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_u_component_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_v_component_{mb}hPa
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=GUST => wind_gusts_10m
nc_variable = when variable=CAPE => cape
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=PRMSL => pressure_msl
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
value_scale = PRMSL:100
probe_hour = 0
cycle_hours = 6
lag_hours = 6
cycles_to_try = 4
max_parallel = 3
hours = 0-120/3
run_every = 6
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, PRMSL, CAPE, TCDC, GUST, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 100 mb, 50 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"HGEFS", R"MODEL(
# NOAA's Hybrid GEFS: the ensemble mean of the GEFS combined with the AI ensemble (AIGEFS), on a regular 0.25 degree grid, as Open-Meteo keeps it (open-meteo/om-file-format; the files also hold each
# field's spread, `_spread`, which no chart here uses yet). Every 6 hours to 10 days, 6 hourly from hour 6 (there is no hour 0).
id = HGEFS
group = Ensembles
label = NOAA/NCEP Hybrid GEFS ensemble mean, 0.25 degree (via Open-Meteo)
source_label = NOAA/NCEP Hybrid GEFS ensemble mean, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/ncep_hgefs025_ensemble_mean/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_u_component_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_v_component_{mb}hPa
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=PRMSL => pressure_msl
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
value_scale = PRMSL:100
probe_hour = 6
cycle_hours = 6
lag_hours = 10
cycles_to_try = 4
max_parallel = 3
hours = 6-240/6
run_every = 6
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, PRMSL, TCDC, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb
clone_prefix = "Mean "
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"AROME", R"MODEL(
# Meteo-France's AROME: 2.5 km over France and the countries round it (a regular 0.025 degree grid), a run every 3 hours, hourly to 51 hours, as Open-Meteo keeps it (open-meteo/om-file-format).
id = AROME
group = Convection allowing
label = Meteo-France AROME France 2.5 km (via Open-Meteo)
source_label = Meteo-France AROME France 2.5 km, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/meteofrance_arome_france0025/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_u_component_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_v_component_{mb}hPa
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=GUST => wind_gusts_10m
nc_variable = when variable=CAPE => cape
nc_variable = when variable=PRMSL => pressure_msl
value_scale = PRMSL:100
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
probe_hour = 0
cycle_hours = 3
lag_hours = 5
cycles_to_try = 6
max_parallel = 3
hours = 0-51/1
run_every = 3
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, PRMSL, CAPE, TCDC, GUST, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 950 mb, 925 mb, 900 mb, 850 mb, 800 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"AROME-HD", R"MODEL(
# Meteo-France's AROME at its finest: 1.3 km over France (a regular 0.01 degree grid), a run every 3 hours, hourly to 51 hours, as Open-Meteo keeps it (open-meteo/om-file-format). Surface fields only:
# the 2 m temperature and humidity, the 10 m wind and gusts and the CAPE.
id = AROME-HD
group = Convection allowing
label = Meteo-France AROME France HD 1.3 km (via Open-Meteo)
source_label = Meteo-France AROME France HD 1.3 km, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/meteofrance_arome_france_hd/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=GUST => wind_gusts_10m
nc_variable = when variable=CAPE => cape
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
probe_hour = 0
cycle_hours = 3
lag_hours = 5
cycles_to_try = 6
max_parallel = 3
hours = 0-51/1
run_every = 3
sectors = world
overlays = true
list = true
clone = true
clone_variables = TMP, RH, UGRD, VGRD, CAPE, GUST, LCDC, MCDC, HCDC
clone_levels = 1 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"ARPEGE-EU", R"MODEL(
# Meteo-France's ARPEGE over Europe and the North Atlantic (the stretched grid's finest part, put on a regular grid), a run every 6 hours, hourly to 102 hours, as Open-Meteo keeps it (open-meteo/om-file-format). Surface fields only.
id = ARPEGE-EU
group = Regional
label = Meteo-France ARPEGE Europe 0.1 degree (via Open-Meteo)
source_label = Meteo-France ARPEGE Europe, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/meteofrance_arpege_europe/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=GUST => wind_gusts_10m
nc_variable = when variable=PRMSL => pressure_msl
value_scale = PRMSL:100
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
probe_hour = 0
cycle_hours = 6
lag_hours = 5
cycles_to_try = 6
max_parallel = 3
hours = 0-102/1
run_every = 6
sectors = world
overlays = true
list = true
clone = true
clone_variables = TMP, RH, UGRD, VGRD, PRMSL, TCDC, GUST, LCDC, MCDC, HCDC
clone_levels = 1 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"GDPS", R"MODEL(
# Environment Canada's Global Deterministic Prediction System: 15 km (a regular 0.15 degree grid), a run at 00 and 12Z, 3 hourly to 10 days, from Environment and Climate Change Canada's Datamart. A file for each
# field and hour (about 4 MB). It has the snow depth and the running total of the precipitation, so the charts of rain and snowfall (from the snow depth's rises) are here as for the GFS.
id = GDPS
alternate = GFS | NOAA's global model, from NOAA's AWS bucket (a different model)
group = Global
label = Canadian CMC GDPS global 15 km
kind = whole
url = {@msc-datamart}/{date}/WXO-DD/model_gdps/15km/{cycle}/{hour3}/{date}T{cycle}Z_MSC_GDPS_{file}_LatLon0.15_PT{hour3}H.grib2
file = when variable=HGT level~"^[0-9]+ mb$" => GeopotentialHeight_IsbL-{mb4}
file = when variable=TMP level~"^[0-9]+ mb$" => AirTemp_IsbL-{mb4}
file = when variable=RH level~"^[0-9]+ mb$" => RelativeHumidity_IsbL-{mb4}
file = when variable=UGRD level~"^[0-9]+ mb$" => WindU_IsbL-{mb4}
file = when variable=VGRD level~"^[0-9]+ mb$" => WindV_IsbL-{mb4}
file = when variable=TMP level="2 m above ground" => AirTemp_AGL-2m
file = when variable=DPT level="2 m above ground" => DewPoint_AGL-2m
file = when variable=RH level="2 m above ground" => RelativeHumidity_AGL-2m
file = when variable=UGRD level="10 m above ground" => WindU_AGL-10m
file = when variable=VGRD level="10 m above ground" => WindV_AGL-10m
file = when variable=GUST => WindGust_AGL-10m
file = when variable=PRMSL => Pressure_MSL
file = when variable=CAPE => CAPE_Sfc
file = when variable=TCDC => TotalCloudCover_Sfc
file = when variable=APCP => Precip-Accum_Sfc
file = when variable=SNOD => SnowDepth_Sfc
file = when variable=WEASN => Snow-Accum_Sfc
file = when variable=WEAFR => FreezingRain-Accum_Sfc
file = when variable=WEAPE => IcePellets-Accum_Sfc
file = none
probe_file = AirTemp_AGL-2m
probe_hour = 0
cycle_hours = 12
lag_hours = 6
cycles_to_try = 4
max_parallel = 4
hours = 0-240/3
run_every = 12
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, CAPE, TCDC, GUST, SNOD, APCP
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb
clone_skip = anom, precip_p01, 1000_500_thick, 1000_850_thick, 850_700_thick, 850_temp_mslp_precip, 10m_wnd_precip
clone_pieces = false
)MODEL"},
        {"MF-WAVE", R"MODEL(
# Meteo-France's global wave model (MFWAM) on a regular 1/12 degree grid, as Open-Meteo keeps it (open-meteo/om-file-format): the significant height, period and direction of all the waves, of the wind sea, of the main
# swell and of the second swell. 3 hourly to 10 days, a run at 00 and 12Z. A file is about 26 MB of the whole globe, of which a chart reads the fields it needs by byte ranges.
id = MF-WAVE
alternate = GFS-WAVE | NOAA's global wave model, from NOAA's AWS bucket (a different model)
group = Waves and ocean
label = Meteo-France MFWAM global waves 1/12 degree (via Open-Meteo)
source_label = Meteo-France MFWAM waves, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/meteofrance_wave/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HTSGW => wave_height
nc_variable = when variable=PERPW => wave_period
nc_variable = when variable=DIRPW => wave_direction
nc_variable = when variable=WVHGT => wind_wave_height
nc_variable = when variable=WVPER => wind_wave_period
nc_variable = when variable=WVDIR => wind_wave_direction
nc_variable = when variable=SWELL level="1 in sequence" => swell_wave_height
nc_variable = when variable=SWPER level="1 in sequence" => swell_wave_period
nc_variable = when variable=SWDIR level="1 in sequence" => swell_wave_direction
nc_variable = when variable=SWELL level="2 in sequence" => secondary_swell_wave_height
nc_variable = when variable=SWPER level="2 in sequence" => secondary_swell_wave_period
nc_variable = when variable=SWDIR level="2 in sequence" => secondary_swell_wave_direction
probe_hour = 0
cycle_hours = 12
lag_hours = 13
cycles_to_try = 3
max_parallel = 3
hours = 0-240/3
run_length = 0:240, else:240
run_every = 12
sectors = world
overlays = true
list = true
clone = false
)MODEL"},
        {"MF-CURRENT", R"MODEL(
# Meteo-France's global ocean currents and sea level (the ocean model behind its wave system) on a regular 1/12 degree grid, as Open-Meteo keeps it (open-meteo/om-file-format): the surface current, the height of the sea
# surface (tide, eddies and the lift or sag the air pressure makes). Hourly to 10 days, a run a day at 00Z.
id = MF-CURRENT
group = Waves and ocean
label = Meteo-France ocean currents and sea level 1/12 degree (via Open-Meteo)
source_label = Meteo-France ocean currents, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/meteofrance_currents/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=UOGRD => ocean_u_current
nc_variable = when variable=VOGRD => ocean_v_current
nc_variable = when variable=SSHG => sea_level_height_msl
nc_variable = when variable=IBHG => invert_barometer_height
probe_hour = 0
cycle_hours = 24
lag_hours = 13
cycles_to_try = 3
max_parallel = 3
hours = 0-239/1
run_length = 0:239, else:239
run_every = 24
sectors = world
overlays = true
list = true
clone = false
)MODEL"},
        {"MF-SST", R"MODEL(
# Meteo-France's global sea surface temperature analysis and forecast (the ocean model of Meteo-France's wave and current system, on a regular 1/12 degree grid), as Open-Meteo keeps it (open-meteo/om-file-format).
# One run a day, 6 hourly: the last day's analysis then the forecast to 10 days.
id = MF-SST
group = Waves and ocean
label = Meteo-France sea surface temperature 1/12 degree (via Open-Meteo)
source_label = Meteo-France sea surface temperature, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/meteofrance_sea_surface_temperature/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=WTMP level="surface" => sea_surface_temperature
probe_hour = 0
cycle_hours = 24
lag_hours = 13
cycles_to_try = 3
max_parallel = 3
hours = 0-240/6
run_length = 0:240, else:240
run_every = 24
sectors = world
overlays = true
list = true
clone = false
)MODEL"},
        {"COPERNICUS", R"MODEL(
# The Copernicus Atmosphere Monitoring Service's (CAMS; not the NSSL convection allowing models, also called CAMs, of the screen "CAMS") global forecast of the air: fine and coarse particles (PM2.5, PM10), dust, sea salt, ozone, nitrogen dioxide and monoxide, sulphur dioxide, carbon monoxide, formaldehyde, glyoxal,
# PAN, the aerosol optical depth and the UV index, on a 0.4 degree grid, hourly to 5 days, a run at 00 and 12Z, as Open-Meteo keeps it (open-meteo/om-file-format). The amounts are the concentrations at the surface in
# micrograms per cubic metre (the aerosol optical depth and the UV index have no unit).
id = COPERNICUS
group = Air quality
label = Copernicus atmosphere service (CAMS) global air quality and UV 0.4 degree (via Open-Meteo)
source_label = Copernicus CAMS global atmospheric composition, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/cams_global/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=PM25 => pm2_5
nc_variable = when variable=PM10 => pm10
nc_variable = when variable=DUST => dust
nc_variable = when variable=SALT => sea_salt_aerosol
nc_variable = when variable=O3 => ozone
nc_variable = when variable=NO2 => nitrogen_dioxide
nc_variable = when variable=NO => nitrogen_monoxide
nc_variable = when variable=SO2 => sulphur_dioxide
nc_variable = when variable=CO => carbon_monoxide
nc_variable = when variable=HCHO => formaldehyde
nc_variable = when variable=GLYX => glyoxal
nc_variable = when variable=PAN => peroxyacyl_nitrates
nc_variable = when variable=AOD => aerosol_optical_depth
nc_variable = when variable=UVI => uv_index
nc_variable = when variable=UVIC => uv_index_clear_sky
probe_hour = 0
cycle_hours = 12
lag_hours = 10
cycles_to_try = 3
max_parallel = 3
hours = 0-120/1
run_length = 0:120, else:120
run_every = 12
sectors = world
overlays = true
list = true
clone = false
)MODEL"},
        {"MSM", R"MODEL(
# The Japan Meteorological Agency's Meso-Scale Model: 5 km over Japan and the seas round it, a run every 3 hours, hourly to 39 hours (to 78 at 00 and 12Z), as Open-Meteo keeps it (open-meteo/om-file-format). Surface fields only.
id = MSM
group = Regional
label = JMA MSM 5 km Japan (via Open-Meteo)
source_label = JMA MSM 5 km, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/jma_msm/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=UGRD level="10 m above ground" => wind_u_component_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_v_component_10m
nc_variable = when variable=PRMSL => pressure_msl
value_scale = PRMSL:100
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
probe_hour = 0
cycle_hours = 3
lag_hours = 4
cycles_to_try = 6
max_parallel = 3
hours = 0-78/1
run_length = 0:78, 12:78, else:39
run_every = 3
sectors = world
overlays = true
list = true
clone = true
clone_variables = TMP, RH, UGRD, VGRD, PRMSL, TCDC, LCDC, MCDC, HCDC
clone_levels = 1 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"MSM-UL", R"MODEL(
# The upper-air fields of the JMA Meso-Scale Model (the surface fields are the model "MSM"): 5 km over Japan and the seas round it on 16 pressure levels, a run every 3 hours, 3 hourly to 39 hours, as Open-Meteo
# keeps it (open-meteo/om-file-format).
id = MSM-UL
group = Regional
label = JMA MSM 5 km Japan, pressure levels (via Open-Meteo)
source_label = JMA MSM 5 km upper air, data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/jma_msm_upper_level/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_u_component_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_v_component_{mb}hPa
probe_hour = 0
cycle_hours = 3
lag_hours = 4
cycles_to_try = 6
max_parallel = 3
hours = 0-39/3
run_length = 0:39, else:39
run_every = 3
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD
clone_levels = 1000 mb, 975 mb, 950 mb, 925 mb, 900 mb, 850 mb, 800 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"ICON-2I", R"MODEL(
# Italy's ICON-2I (ARPAE and Italia Meteo): 2.2 km over Italy and the seas round it, a run at 00 and 12Z, hourly to 72 hours, as Open-Meteo keeps it (open-meteo/om-file-format). The winds are given as speed
# and direction. Six pressure levels.
id = ICON-2I
group = Convection allowing
label = ARPAE ICON-2I 2.2 km Italy (via Open-Meteo)
source_label = ARPAE ICON-2I 2.2 km (Italy), data by Open-Meteo.com
kind = om
om_grid = regular
url = {@openmeteo-s3}/italia_meteo_arpae_icon_2i/{year}/{month}/{day}/{cycle}00Z/{valid_iso}.om
nc_variable = when variable=HGT level~"^[0-9]+ mb$" => geopotential_height_{mb}hPa
nc_variable = when variable=TMP level~"^[0-9]+ mb$" => temperature_{mb}hPa
nc_variable = when variable=RH level~"^[0-9]+ mb$" => relative_humidity_{mb}hPa
nc_variable = when variable=UGRD level~"^[0-9]+ mb$" => wind_speed_{mb}hPa/wind_direction_{mb}hPa
nc_variable = when variable=VGRD level~"^[0-9]+ mb$" => wind_speed_{mb}hPa/wind_direction_{mb}hPa
nc_variable = when variable=TMP level="2 m above ground" => temperature_2m
nc_variable = when variable=RH level="2 m above ground" => relative_humidity_2m
nc_variable = when variable=UGRD level="10 m above ground" => wind_speed_10m/wind_direction_10m
nc_variable = when variable=VGRD level="10 m above ground" => wind_speed_10m/wind_direction_10m
nc_variable = when variable=GUST => wind_gusts_10m
nc_variable = when variable=CAPE => cape
nc_variable = when variable=PRMSL => pressure_msl
value_scale = PRMSL:100
nc_variable = when variable=TCDC => cloud_cover
nc_variable = when variable=LCDC => cloud_cover_low
nc_variable = when variable=MCDC => cloud_cover_mid
nc_variable = when variable=HCDC => cloud_cover_high
probe_hour = 0
cycle_hours = 12
lag_hours = 3
cycles_to_try = 6
max_parallel = 3
hours = 0-72/1
run_every = 12
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, PRMSL, CAPE, TCDC, GUST, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 500 mb, 250 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"GEPS", R"MODEL(
# Canada's ensemble: one file per field and hour, the 21 members as its messages
id = GEPS
members = c00, p01-p20
member_choices = mean
chance_fields = rain_over, rain_under, temp_under, temp_over, wind_over, mslp_under, mslp_over
member_forecast = any
member_precip = total 0-*
alternate = GEFS | NOAA's ensemble, from NOAA's AWS bucket (a different model)
label = Canadian ECCC GEPS 21 member ensemble, 0.5 degree
kind = whole
url = {@msc-datamart}/{date}/WXO-DD/ensemble/geps/grib2/raw/{cycle}/{hour3}/CMC_geps-raw_{file}_latlon0p5x0p5_{date}{cycle}_P{hour3}_allmbrs.grib2
file = when level~"^[0-9]+ mb$" => {variable}_ISBL_{mb4}
file = when variable=SPFH level="2 m above ground" => {variable}_TGL_2
file = when level="2 m above ground" => {variable}_TGL_2m
file = when variable=WIND level="10 m above ground" => {variable}_TGL_10
file = when level="10 m above ground" => {variable}_TGL_10m
file = when level="mean sea level" => {variable}_MSL_0
file = when level~"^entire atmosphere" => {variable}_EATM_0
file = {variable}_SFC_0
member = c00:1, p01-p20:2-21
probe_file = TMP_TGL_2m
cycle_hours = 12
lag_hours = 6
probe_hour = 384
cycles_to_try = 4
hours = 0-192/3, 198-384/6
run_every = 12
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, PRMSL, PWAT, CAPE, CIN, APCP, TCDC, SNOD, WEASD, TMAX, TMIN
clone_fields = HGT|10 mb, TMP|10 mb, UGRD|10 mb, VGRD|10 mb, HGT|50 mb, TMP|50 mb, UGRD|50 mb, VGRD|50 mb, HGT|100 mb, TMP|100 mb, UGRD|100 mb, VGRD|100 mb, HGT|200 mb, TMP|200 mb, UGRD|200 mb, VGRD|200 mb, HGT|250 mb, TMP|250 mb, UGRD|250 mb, VGRD|250 mb, HGT|500 mb, TMP|500 mb, UGRD|500 mb, VGRD|500 mb, HGT|700 mb, TMP|700 mb, UGRD|700 mb, VGRD|700 mb, HGT|850 mb, TMP|850 mb, UGRD|850 mb, VGRD|850 mb, HGT|925 mb, TMP|925 mb, UGRD|925 mb, VGRD|925 mb, HGT|1000 mb, TMP|1000 mb, UGRD|1000 mb, VGRD|1000 mb, RH|10 mb, RH|50 mb, RH|100 mb, RH|200 mb, RH|250 mb, RH|500 mb, RH|700 mb, RH|850 mb, RH|925 mb, RH|1000 mb, HGT|300 mb, UGRD|300 mb, VGRD|300 mb, HGT|400 mb, UGRD|400 mb, VGRD|400 mb, VVEL|850 mb
clone_pieces = false
clone_prefix = "Mean "
clone_skip = anom, 500_vort_ht, 850_vort_ht, 850_stream_vort, 850vor_500ht_200wd, precip_p01
)MODEL"},
        {"RRFS-AK", R"MODEL(
# The RRFS for Alaska (the same open data bucket and runs as the contiguous United States one): 3 km, every hour, to 84 hours from 00, 06, 12 and 18Z. The 2D fields and the pressure levels
# are files of their own; the grid is put on a regular 0.04 degree one.
id = RRFS-AK
label = NOAA/NCEP RRFS Alaska, 3 km
kind = grib
url = {@rrfs-ops}/rrfs.{date}/{cycle}/rrfs.t{cycle}z.{file}.f{hour3}.ak.grib2
file_default = 2dfld.3km
file = when level~"^[0-9]+ mb$" => prslev.3km
file = 2dfld.3km
probe_file = 2dfld.3km
cycle_hours = 1
lag_hours = 2
probe_hour = 0
cycles_to_try = 8
warp = 0.04, -180.0, 40.0, -90.0, 75.0
sectors = world
hours = 0-84/1
hourly_runs = true
on_missing = previous_run
preload_hours = 12
run_length = every 6 : 84 , else : 18
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLET
)MODEL"},
        {"RRFS-FIREWX", R"MODEL(
# The RRFS fire weather nest (the one that replaces the NAM's, retired in November 2026): 1.5 km (a 1.27 km grid, 522 x 390 points, about 660 x 495 km), a run at 00, 06 and 12Z, hourly to 36 hours. The nest
# is put over a different part of the West by the forecasters (the run's own file says where: 39 N 112 W, Utah and Nevada, or 42 N 122.3 W, Oregon, so far), so each run is warped to a box round its own centre;
# the fixed box is what holds both places (and is used when the centre can't be read). The 2D fields and the pressure levels are files of their own.
id = RRFS-FIREWX
label = NOAA/NCEP RRFS fire weather nest, 1.5 km
kind = grib
url = {@rrfs-ops}/firewx.{date}/{cycle}/rrfs.t{cycle}z.{file}.f{hour3}.firewx_lcc.grib2
file_default = 2dfld.1p5km
file = when level~"^[0-9]+ mb$" => prslev.1p5km
file = 2dfld.1p5km
probe_file = 2dfld.1p5km
cycle_hours = 6
lag_hours = 3
probe_hour = 0
cycles_to_try = 6
warp = 0.0125, -127.5, 36.4, -107.5, 44.6
nest_center = https://noaa-rrfs-ops-pds.s3.amazonaws.com/firewx.{date}/{cycle}/input/rrfs.t{cycle}z.firewxnest_center_latlon, 340, 255
sectors = world
hours = 0-36/1
run_every = 6
on_missing = previous_run
preload_hours = 12
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLET
)MODEL"},
        {"RRFS-HI", R"MODEL(
# The RRFS for Hawaii (the same open data bucket and runs as the contiguous United States one): 2.5 km, every hour, to 84 hours from 00, 06, 12 and 18Z. The 2D fields and the pressure levels
# are files of their own; the grid is put on a regular 0.025 degree one.
id = RRFS-HI
label = NOAA/NCEP RRFS Hawaii, 2.5 km
kind = grib
url = {@rrfs-ops}/rrfs.{date}/{cycle}/rrfs.t{cycle}z.{file}.f{hour3}.hi.grib2
file_default = 2dfld.2p5km
file = when level~"^[0-9]+ mb$" => prslev.2p5km
file = 2dfld.2p5km
probe_file = 2dfld.2p5km
cycle_hours = 1
lag_hours = 2
probe_hour = 0
cycles_to_try = 8
warp = 0.025, -162.5, 17.5, -153.0, 23.5
sectors = world
hours = 0-84/1
hourly_runs = true
on_missing = previous_run
preload_hours = 12
run_length = every 6 : 84 , else : 18
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLET
)MODEL"},
        {"RRFS-PR", R"MODEL(
# The RRFS for Puerto Rico and the Virgin Islands (the same open data bucket and runs as the contiguous United States one): 2.5 km, every hour, to 84 hours from 00, 06, 12 and 18Z. The 2D fields and the pressure levels
# are files of their own; the grid is put on a regular 0.025 degree one.
id = RRFS-PR
label = NOAA/NCEP RRFS Puerto Rico and the Virgin Islands, 2.5 km
kind = grib
url = {@rrfs-ops}/rrfs.{date}/{cycle}/rrfs.t{cycle}z.{file}.f{hour3}.pr.grib2
file_default = 2dfld.2p5km
file = when level~"^[0-9]+ mb$" => prslev.2p5km
file = 2dfld.2p5km
probe_file = 2dfld.2p5km
cycle_hours = 1
lag_hours = 2
probe_hour = 0
cycles_to_try = 8
warp = 0.025, -76.5, 14.0, -62.0, 23.0
sectors = world
hours = 0-84/1
hourly_runs = true
on_missing = previous_run
preload_hours = 12
run_length = every 6 : 84 , else : 18
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLET
)MODEL"},
        {"RRFS-NA", R"MODEL(
# The RRFS for North America (the same open data bucket and runs as the contiguous United States one): 13 km, every hour, to 84 hours, from the 00, 06, 12 and 18Z runs only (the other hours' runs have no North America files). The 2D fields and the pressure levels
# are files of their own; the grid is put on a regular 0.1 degree one.
id = RRFS-NA
alternate = HRDPS | Canada's 2.5 km model, which covers the northern United States, from Environment Canada's server (a different model)
label = NOAA/NCEP RRFS North America, 13 km
kind = grib
url = {@rrfs-ops}/rrfs.{date}/{cycle}/rrfs.t{cycle}z.{file}.f{hour3}.na.grib2
file_default = 2dfld.13km
file = when level~"^[0-9]+ mb$" => prslev.13km
file = 2dfld.13km
probe_file = 2dfld.13km
cycle_hours = 6
lag_hours = 5
probe_hour = 0
cycles_to_try = 4
warp = 0.1, -180.0, 0.0, -5.0, 85.0
sectors = world
hours = 0-84/1
run_every = 6
on_missing = previous_run
preload_hours = 12
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLET
)MODEL"},
        {"RRFS", R"MODEL(
# the 3 km Rapid Refresh Forecast System: the 2D fields and the pressure levels are files of their own
id = RRFS
alternate = SPCREFS | the same RRFS system from SPC's server, as ensemble products (the control member is one of them)
label = NOAA/NCEP RRFS 3 km
kind = grib
url = {@rrfs-ops}/rrfs.{date}/{cycle}/rrfs.t{cycle}z.{file}.f{hour3}.conus.grib2
file_default = 2dfld.3km
file = when level~"^[0-9]+ mb$" => prslev.3km
file = 2dfld.3km
probe_file = 2dfld.3km
cycle_hours = 1
lag_hours = 2
probe_hour = 0
cycles_to_try = 8
warp = 0.03, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 0-84/1
hourly_runs = true
on_missing = previous_run
preload_hours = 12
run_length = every 6 : 84 , else : 18
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLET
)MODEL"},
        {"CFS-ANL", R"MODEL(
# The CFS analysis (the Climate Data Assimilation System, the CFSR kept going): four analyses a day, 1 degree, on AWS (open data bucket noaa-cfs-pds, 22 April 2023 on, about a day behind). The
# pressure levels, the sea level pressure and the precipitable water are in `pgrblanl`; the 2 m and 10 m fields are in the surface flux file `sfluxgrbf00`. Older analyses (2011 on, and the CFSR
# of 1979-2010) are in NCEI's monthly files, which have no index: not read here yet.
id = CFS-ANL
label = NOAA/NCEP CFS analysis (CDAS), 1 degree
kind = grib
url = {@cfs-aws}/cdas.{date}/cdas1.t{cycle}z.{file}.grib2
file_default = pgrblanl
file = when level="2 m above ground" => sfluxgrbf00
file = when level="10 m above ground" => sfluxgrbf00
file = pgrblanl
probe_file = pgrblanl
probe_hour = 0
cycle_hours = 6
lag_hours = 8
cycles_to_try = 8
max_parallel = 4
warp = 1.0, -180.0, -90.0, 180.0, 90.0
sectors = world
hours = 0-0/1
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, UGRD, VGRD, SPFH, PRMSL, PWAT, RH
# (the fields the NCEI monthly files have, so that the same charts draw for 1979 on)
clone_fields = HGT|100 mb, HGT|50 mb, HGT|30 mb, HGT|10 mb, TMP|100 mb, TMP|50 mb, TMP|30 mb, TMP|10 mb, UGRD|100 mb, UGRD|50 mb, UGRD|30 mb, UGRD|10 mb, VGRD|100 mb, VGRD|50 mb, VGRD|30 mb, VGRD|10 mb, HGT|1000 mb, HGT|850 mb, HGT|700 mb, HGT|500 mb, HGT|200 mb, TMP|850 mb, TMP|700 mb, TMP|500 mb, TMP|250 mb, UGRD|850 mb, UGRD|700 mb, UGRD|500 mb, UGRD|250 mb, VGRD|850 mb, VGRD|700 mb, VGRD|500 mb, VGRD|250 mb, SPFH|850 mb, SPFH|700 mb, SPFH|500 mb, RH|850 mb, RH|700 mb, RH|500 mb
clone_skip = precip, thick, 850_vort_ht, 500_vort_ht
clone_pieces = false
# relative humidity is worked out from the specific humidity of the level and its temperature
clone_specific_humidity = true
)MODEL"},
        {"CFS", R"MODEL(
# NOAA's Climate Forecast System version 2 on AWS (open data bucket noaa-cfs-pds, 31 October 2018 on): a nine month forecast four times a day, 1 degree, 6 hourly. Each variable is a file of its own
# (time_grib_01 is the first member) that holds every forecast hour as a record, found by the index. The grid is a Gaussian one, put on a regular 1 degree grid. Temperatures come in degrees C.
id = CFS
label = NOAA/NCEP CFSv2 seasonal forecast, member 1, 1 degree
kind = grib
url = {@cfs-aws}/cfs.{date}/{cycle}/time_grib_01/{file}.01.{date}{cycle}.daily.grb2
forecast_text = {hour} hour fcst
file_default = tmp2m
file = when variable=TMP level="2 m above ground" => tmp2m
file = when variable=TMAX => tmax
file = when variable=TMIN => tmin
file = when variable=PRMSL => prmsl
file = when variable=PWAT => pwat
file = when variable=PRATE => prate
file = when variable=UGRD,VGRD level="10 m above ground" => wnd10m
file = when variable=HGT level~"^[0-9]+ mb$" => z{mb}
file = when variable=TMP level~"^[0-9]+ mb$" => t{mb}
file = when variable=UGRD,VGRD level~"^[0-9]+ mb$" => wnd{mb}
file = when variable=SPFH level~"^[0-9]+ mb$" => q{mb}
file = when variable=VVEL level="500 mb" => vvel500
probe_file = tmp2m
probe_hour = 6
cycle_hours = 6
lag_hours = 8
cycles_to_try = 6
max_parallel = 4
warp = 1.0, -180.0, -90.0, 180.0, 90.0
sectors = world
hours = 6-240/6, 264-6552/24
preload_hours = 24
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, UGRD, VGRD, PRMSL, PWAT, SPFH, RH
# only the fields the bucket has (checked for 404: no 250 mb height, 925 mb temperature or 250 / 1000 mb humidity)
clone_fields = HGT|1000 mb, HGT|850 mb, HGT|700 mb, HGT|500 mb, HGT|200 mb, TMP|850 mb, TMP|700 mb, TMP|500 mb, TMP|250 mb, UGRD|850 mb, UGRD|700 mb, UGRD|500 mb, UGRD|250 mb, VGRD|850 mb, VGRD|700 mb, VGRD|500 mb, VGRD|250 mb, SPFH|850 mb, SPFH|700 mb, SPFH|500 mb, RH|850 mb, RH|700 mb, RH|500 mb
on_missing = previous_run
clone_skip = precip, thick, 850_vort_ht, 500_vort_ht
clone_pieces = false
# relative humidity is worked out from the specific humidity of the level and its temperature
clone_specific_humidity = true
)MODEL"},
        {"HRRR-AK", R"MODEL(
# The 3 km High-Resolution Rapid Refresh for Alaska (the HRRR bucket's alaska folder): a run every 3 hours to 48 hours, the 2D fields (sfc) and the pressure levels (prs) in files of their own. The
# polar stereographic grid is put on a regular 0.04 degree one east of the date line (the western Aleutians are cut).
id = HRRR-AK
label = NOAA/NCEP HRRR Alaska 3 km
kind = grib
url = {@hrrr-aws}/hrrr.{date}/alaska/hrrr.t{cycle}z.wrf{file}f{hour2}.ak.grib2
file_default = sfc
file = when level~"^[0-9]+ mb$" => prs
file = sfc
probe_file = sfc
cycle_hours = 3
lag_hours = 3
probe_hour = 0
cycles_to_try = 6
warp = 0.04, -180.0, 40.0, -90.0, 75.0
sectors = world
hours = 0-48/1
run_every = 3
on_missing = previous_run
preload_hours = 12
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLMA
)MODEL"},
        {"ICON-EU", R"MODEL(
# DWD's ICON-EU: 6.5 km over Europe, a run every 3 hours, hourly to 78 hours and 3 hourly to 120 (the 00, 06, 12 and 18Z runs; the others go to 48), from DWD's open data (v1/m/icon-eu): the fields are on ICON's
# triangular grid, unpacked in the program and put on a regular 0.0625 degree grid by the nearest point (see ICON). The geopotential is in m2/s2 (x 0.1019716).
id = ICON-EU
label = DWD ICON-EU 6.5 km (Europe)
group = Regional
kind = whole
url = {@dwd-opendata}/v1/m/icon-eu/p/{file}/r/{year}-{month}-{day}T{cycle}%3A00/s/PT{hour3}H00M.grib2
file = when variable=HGT level~"^[0-9]+ mb$" => FI/lvt1/100/lv1/{pa}
file = when variable=TMP level~"^[0-9]+ mb$" => T/lvt1/100/lv1/{pa}
file = when variable=RH level~"^[0-9]+ mb$" => RELHUM/lvt1/100/lv1/{pa}
file = when variable=VVEL level~"^[0-9]+ mb$" => OMEGA/lvt1/100/lv1/{pa}
file = when variable=UGRD level~"^[0-9]+ mb$" => U/lvt1/100/lv1/{pa}
file = when variable=VGRD level~"^[0-9]+ mb$" => V/lvt1/100/lv1/{pa}
file = when variable=TMP level="2 m above ground" => T_2M
file = when variable=DPT level="2 m above ground" => TD_2M
file = when variable=RH level="2 m above ground" => RELHUM_2M
file = when variable=UGRD level="10 m above ground" => U_10M
file = when variable=VGRD level="10 m above ground" => V_10M
file = when variable=GUST => VMAX_10M
file = when variable=PRMSL => PMSL
file = when variable=CAPE => CAPE_ML
file = when variable=TCDC => CLCT
file = when variable=LCDC => CLCL
file = when variable=MCDC => CLCM
file = when variable=HCDC => CLCH
file = when variable=APCP => TOT_PREC
file = when variable=SNOD => H_SNOW
file = none
unstructured = CLAT, CLON, 0.15
value_scale = HGT:0.1019716
warp = 0.0625, -23.5, 29.5, 62.5, 70.5
probe_file = T_2M
probe_hour = 0
cycle_hours = 3
lag_hours = 3
cycles_to_try = 6
max_parallel = 4
hours = 0-78/1, 81-120/3
run_length = 0:120, 6:120, 12:120, 18:120, else:48
run_every = 3
sectors = world
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, VVEL, DPT, PRMSL, CAPE, TCDC, GUST, SNOD, APCP, LCDC, MCDC, HCDC
clone_levels = 1000 mb, 925 mb, 850 mb, 700 mb, 600 mb, 500 mb, 400 mb, 300 mb, 250 mb, 200 mb, 150 mb, 100 mb, 50 mb
clone_skip = anom, 1000_500_thick, 1000_850_thick, 850_700_thick, 850_temp_mslp_precip, 10m_wnd_precip
clone_pieces = false
)MODEL"},
        {"HRRR", R"MODEL(
# the 3 km High-Resolution Rapid Refresh on AWS (NOAA's open data bucket, kept from mid 2014): the 2D fields (sfc) and the pressure levels (prs) are files of their own
id = HRRR
alternate = SPCREFS | an ensemble that holds time-lagged HRRR members, from the Storm Prediction Center's server (ensemble products)
label = NOAA/NCEP HRRR 3 km
kind = grib
url = {@hrrr-aws}/hrrr.{date}/conus/hrrr.t{cycle}z.wrf{file}f{hour2}.grib2
file_default = sfc
file = when level~"^[0-9]+ mb$" => prs
file = sfc
probe_file = sfc
cycle_hours = 1
lag_hours = 2
probe_hour = 0
cycles_to_try = 8
warp = 0.03, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 0-48/1
hourly_runs = true
on_missing = previous_run
preload_hours = 12
run_length = every 6 : 48 , else : 18
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, APCP, CRAIN, CSNOW, CFRZR, CICEP, TCDC, GUST, SNOD, WEASD, REFC, HLCY, VIS, PRATE
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom
clone_pieces = false
clone_rename = PRMSL:MSLMA
)MODEL"},
        {"ERA5", R"MODEL(
# ECMWF's ERA5 reanalysis, hourly, 0.25 degree, global, January 1940 to March 2023 (the NCAR copy in the open data bucket nsf-ncar-era5): NetCDF files for each variable, a month of hours for the
# surface fields and a day of hours and 37 pressure levels for the upper air (1 GB a file, read by range: a field is a few MB). Every hour is an analysis; the run is the hour itself.
id = ERA5
check_run = 2020061512
label = ECMWF ERA5 reanalysis (NCAR archive), 0.25 degree
group = Archive
kind = netcdf
url = {@era5-ncar}/e5.oper.an.{file}.nc
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 1
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, SPFH, VVEL, DPT, PRMSL, PWAT, CAPE, TCDC, LCDC, MCDC, HCDC
clone_levels = 10 mb, 30 mb, 50 mb, 100 mb, 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"GFS-ANL", R"MODEL(
# The GFS analysis of the years before the open data bucket (2007 to mid 2014 with an index file; NCEI's historical folder), 0.5 degree, four a day: the analysis is the only hour. The 1 degree
# GRIB1 files of 2004-2007 are not read here. A 00Z analysis is missing on some days (27 April 2011, say): that run shows an error.
# (10, 30 and 50 mb in the clone levels: the files have them, checked 2026-11-19 against their newest runs; they are the polar vortex charts)
id = GFS-ANL
check_run = 2012061512
label = NOAA/NCEP GFS analysis (NCEI archive), 0.5 degree
group = Archive
kind = grib
url = {@ncei-models}/global-forecast-system/access/historical/analysis/{year}{month}/{date}/gfsanl_4_{date}_{cycle}00_000.grb2
index_replaces = .grb2
index_suffix = .inv
cycle_hours = 6
lag_hours = 6
probe_hour = 0
cycles_to_try = 2
sectors = world
hours = 0-0/1
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, VVEL
clone_levels = 10 mb, 30 mb, 50 mb, 100 mb, 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"GFS1-ANL", R"MODEL(
# The 1 degree GFS analysis of NCEI's archive, 4 March 2004 to 15 May 2020, four a day, with the analysis and its 3 and 6 hour forecasts in each cycle's files. GRIB1 until 7 April 2017 (wgrib
# inventories, NceiInventory), GRIB2 after. Where the 0.5 degree GFS-ANL has the years (2007 to mid 2014) that one is finer.
id = GFS1-ANL
check_run = 2010061512
label = NOAA/NCEP GFS analysis (NCEI archive), 1 degree
group = Archive
kind = grib
url = {@ncei-models}/global-forecast-system/access/historical/analysis/{year}{month}/{date}/gfsanl_3_{date}_{cycle}00_{hour3}.grb
index_replaces = .grb2|.grb
index_suffix = .inv
cycle_hours = 6
lag_hours = 6
probe_hour = 0
cycles_to_try = 2
sectors = world
hours = 0-6/3
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, ABSV, DPT, PRMSL, PWAT, CAPE, CIN, VVEL
clone_levels = 10 mb, 30 mb, 50 mb, 100 mb, 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"ARWEN", R"MODEL(
# ArWen (FahrenheitResearch/arwen), the GPU regional model, as it ran on this computer: a run is a folder of hourly WRF-format history files (wrfout_d01_...), its time the first file's. The folders are
# searched in the places ArWen puts them (`out/<study>/<run>/run/wrfout` under ~/arwen or ~/Claude/arwen); the setting WRF_FOLDERS_ARWEN (folders, `;` between them, globs allowed) says where else. The grid is
# the run's own (Lambert conformal), put on latitude / longitude from the file's XLAT / XLONG; the winds are turned east / north with its SINALPHA / COSALPHA; there is no sea level pressure in the files, so it is
# worked out from the surface pressure, the 2 m temperature and the terrain.
id = ARWEN
source_check = off | a run on this computer: no server to ask
group = Convection allowing
label = ArWen regional run (WRF history on this computer)
source_label = ArWen regional run (local)
kind = wrf
run_folders = ~/arwen/out/*/*/run-*/run/wrfout; ~/arwen/out/*/run-*/run/wrfout; ~/Claude/arwen/out/*/*/run-*/run/wrfout; ~/Claude/arwen/out/*/run-*/run/wrfout
run_folders_pref = WRF_FOLDERS_ARWEN
nc_variable = when variable=TMP level="2 m above ground" => T2
nc_variable = when variable=UGRD level="10 m above ground" => earth(U10,V10)
nc_variable = when variable=VGRD level="10 m above ground" => earth(U10,V10)
nc_variable = when variable=PRMSL => slp()
nc_variable = when variable=REFC => max(REFL_10CM)
value_offset = TMP:-273.15
cycle_hours = 6
lag_hours = 0
cycles_to_try = 16
max_parallel = 2
hours = 0-72/1
run_every = 6
sectors = conus
list = true
clone = true
clone_variables = TMP, UGRD, VGRD, PRMSL, REFC
clone_levels = 1 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"WOOF-NAM", R"MODEL(
# WOOF-NAM (recastsystems/woof-nam), the GPU port of the NAM's NMMB that NCEP retired on 2026-11-03, as it ran on this computer: the hourly wrfout_d01 history files of each run (`runs/<name>/run` under
# ~/woof-nam or ~/Claude/woof-nam; the setting WRF_FOLDERS_WOOFNAM says where else). Its nests are on the NAM's rotated latitude / longitude grid, put on a regular one from the file's XLAT / XLONG.
id = WOOF-NAM
source_check = off | a run on this computer: no server to ask
group = Convection allowing
label = WOOF-NAM, the NAM's NMMB on a GPU (runs on this computer)
source_label = WOOF-NAM (local run)
kind = wrf
run_folders = ~/woof-nam/runs/*/run; ~/Claude/woof-nam/runs/*/run
run_folders_pref = WRF_FOLDERS_WOOFNAM
nc_variable = when variable=TMP level="2 m above ground" => T2
nc_variable = when variable=UGRD level="10 m above ground" => U10
nc_variable = when variable=VGRD level="10 m above ground" => V10
nc_variable = when variable=PRMSL => MSLP
nc_variable = when variable=REFC => REFDMAX
value_offset = TMP:-273.15
cycle_hours = 6
lag_hours = 0
cycles_to_try = 16
max_parallel = 2
hours = 0-72/1
run_every = 6
sectors = conus
list = true
clone = true
clone_variables = TMP, UGRD, VGRD, PRMSL, REFC
clone_levels = 1 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"WOOF-NAM-HOSTED", R"MODEL(
# WOOF-NAM, the GPU port of the NAM's NMMB (recastsystems/woof-nam; NCEP retired the NAM on 2026-11-03), from the files its operators publish at woof-nam.recastsystems.com (CC BY 4.0, not NOAA data): NCEP grid 218, 12 km, four runs
# a day (00, 06, 12, 18Z) to 84 hours, the first file 3.5 hours after the run and the last at about 4.3. A run is 5.9 GB, so only the fields wanted are read, by the index file's ranges. The Lambert grid is put on a regular 0.1 degree one.
# Only the plain `wxqt` agent and a request or two a second: the site is a volunteer's. The precipitation type fields are there from the 12Z run of 9 November 2026.
id = WOOF-NAM-HOSTED
group = Convection allowing
label = WOOF-NAM, the NAM's NMMB on a GPU (Recast, hosted), 12 km
source_label = WOOF-NAM by Recast (hosted, CC BY 4.0)
kind = grib
url = {@woof-nam}/woof-nam/12km/{date}/{cycle}z/woof-nam.t{cycle}z.awphys{hour2}.tm00.grib2
index_suffix = .idx
cycle_hours = 6
lag_hours = 4
probe_hour = 0
cycles_to_try = 4
max_parallel = 1
warp = 0.1, -152.0, 12.0, -49.0, 62.0
sectors = conus
hours = 0-84/1
run_every = 6
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, PWAT, CAPE, CIN, CRAIN, CSNOW, CFRZR, CICEP, SNOD, TCDC, GUST, REFC, HLCY, VIS
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip, snodpth_chng
clone_pieces = false
)MODEL"},
        {"MRMS", R"MODEL(
# MRMS's composite reflectivity as it was observed, to put beside the models' (Compare: difference from the main model, or models at the same valid time). A run is an hour and its one hour 0 the first scan
# of it, from NOAA's open bucket noaa-mrms-pds (2020 on): the 0.01 degree grid taken to 0.04 degrees by its largest value, read by the program's own loader (registered for this id).
id = MRMS
group = Archive
label = NOAA/NSSL MRMS observed composite reflectivity
source_label = NOAA/NSSL MRMS observed composite reflectivity
kind = custom
url = {@mrms-aws}/CONUS/MergedReflectivityQCComposite_00.50/
probe_file = none
cycle_hours = 1
lag_hours = 1
cycles_to_try = 1
max_parallel = 2
hours = 0-0/1
hourly_runs = true
sectors = conus
list = true
clone = true
clone_variables = REFC
clone_levels = 1 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"RTMA", R"MODEL(
# The Real-Time Mesoscale Analysis, hourly, from the open data bucket noaa-rtma-pds (19 March 2013 on). The 2.5 km CONUS Lambert grid is put on a regular 0.03 degree one. Surface fields only: the 2 m temperature and dew point, the 10 m wind and gust, the visibility and the cloud cover (the charts are
# this model's own, in GfsChart.cpp). Before May 2017 there is no index file: one is made from the head of each message and kept.
id = RTMA
label = NOAA/NCEP RTMA surface analysis, 2.5 km
group = NWS analysis
kind = grib
url = {@rtma-aws}/rtma2p5.{date}/rtma2p5.t{cycle}z.2dvaranl_ndfd.grb2_wexp
index_suffix = .idx
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 3
warp = 0.03, -135.0, 20.0, -60.0, 55.0
sectors = conus
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"RTMA-RU", R"MODEL(
# The RTMA's Rapid Update: the surface analysis every 15 minutes, from the open data bucket noaa-rtma-pds (September 2020 on). The same fields and charts as the hourly RTMA; the 15 minute viewer loops them.
# The address of a time is built in the code (rtma2p5_ru.<date>/rtma2p5_ru.t<HHMM>z): the url here is the hour's own.
id = RTMA-RU
label = NOAA/NCEP RTMA Rapid Update surface analysis, 2.5 km, every 15 minutes
group = NWS analysis
kind = grib
url = {@rtma-aws}/rtma2p5_ru.{date}/rtma2p5_ru.t{cycle}00z.2dvaranl_ndfd.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 3
warp = 0.03, -135.0, 20.0, -60.0, 55.0
sectors = conus
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"URMA", R"MODEL(
# The UnRestricted Mesoscale Analysis (the RTMA made again with later observations), hourly, from the open data bucket noaa-urma-pds (29 January 2014 on). The 2.5 km CONUS Lambert grid is put on a regular 0.03 degree one. Surface fields only: the 2 m temperature and dew point, the 10 m wind and gust, the visibility and the cloud cover (the charts are
# this model's own, in GfsChart.cpp). Before May 2017 there is no index file: one is made from the head of each message and kept.
id = URMA
label = NOAA/NCEP URMA surface analysis, 2.5 km
group = NWS analysis
kind = grib
url = {@urma-aws}/urma2p5.{date}/urma2p5.t{cycle}z.2dvaranl_ndfd.grb2_wexp
index_suffix = .idx
cycle_hours = 1
lag_hours = 6
probe_hour = 0
cycles_to_try = 8
warp = 0.03, -135.0, 20.0, -60.0, 55.0
sectors = conus
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"RTMA-AK", R"MODEL(
# The Real-Time Mesoscale analysis for Alaska, hourly, from the open data bucket noaa-rtma-pds: the same fields and charts as the contiguous United States one (3 km). The grid is put on a regular one.
id = RTMA-AK
label = NOAA/NCEP RTMA Alaska surface analysis, 3 km
group = NWS analysis
kind = grib
url = {@rtma-aws}/akrtma.{date}/akrtma.t{cycle}z.2dvaranl_ndfd_3p0.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 3
warp = 0.04, -180.0, 40.0, -90.0, 75.0
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"URMA-AK", R"MODEL(
# The UnRestricted Mesoscale analysis for Alaska, hourly, from the open data bucket noaa-urma-pds: the same fields and charts as the contiguous United States one (3 km). The grid is put on a regular one.
id = URMA-AK
label = NOAA/NCEP URMA Alaska surface analysis, 3 km
group = NWS analysis
kind = grib
url = {@urma-aws}/akurma.{date}/akurma.t{cycle}z.2dvaranl_ndfd_3p0.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 6
probe_hour = 0
cycles_to_try = 8
warp = 0.04, -180.0, 40.0, -90.0, 75.0
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"RTMA-HI", R"MODEL(
# The Real-Time Mesoscale analysis for Hawaii, hourly, from the open data bucket noaa-rtma-pds: the same fields and charts as the contiguous United States one (2.5 km). The grid is put on a regular one.
id = RTMA-HI
label = NOAA/NCEP RTMA Hawaii surface analysis, 2.5 km
group = NWS analysis
kind = grib
url = {@rtma-aws}/hirtma.{date}/hirtma.t{cycle}z.2dvaranl_ndfd.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 3
warp = 0.025, -162.5, 17.5, -153.0, 23.5
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"URMA-HI", R"MODEL(
# The UnRestricted Mesoscale analysis for Hawaii, hourly, from the open data bucket noaa-urma-pds: the same fields and charts as the contiguous United States one (2.5 km). The grid is put on a regular one.
id = URMA-HI
label = NOAA/NCEP URMA Hawaii surface analysis, 2.5 km
group = NWS analysis
kind = grib
url = {@urma-aws}/hiurma.{date}/hiurma.t{cycle}z.2dvaranl_ndfd.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 6
probe_hour = 0
cycles_to_try = 8
warp = 0.025, -162.5, 17.5, -153.0, 23.5
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"RTMA-PR", R"MODEL(
# The Real-Time Mesoscale analysis for Puerto Rico and the Virgin Islands, hourly, from the open data bucket noaa-rtma-pds: the same fields and charts as the contiguous United States one (2.5 km). The grid is put on a regular one.
id = RTMA-PR
label = NOAA/NCEP RTMA Puerto Rico and the Virgin Islands surface analysis, 2.5 km
group = NWS analysis
kind = grib
url = {@rtma-aws}/prrtma.{date}/prrtma.t{cycle}z.2dvaranl_ndfd.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 3
warp = 0.025, -68.5, 16.5, -63.5, 20.0
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"URMA-PR", R"MODEL(
# The UnRestricted Mesoscale analysis for Puerto Rico and the Virgin Islands, hourly, from the open data bucket noaa-urma-pds: the same fields and charts as the contiguous United States one (2.5 km). The grid is put on a regular one.
id = URMA-PR
label = NOAA/NCEP URMA Puerto Rico and the Virgin Islands surface analysis, 2.5 km
group = NWS analysis
kind = grib
url = {@urma-aws}/prurma.{date}/prurma.t{cycle}z.2dvaranl_ndfd.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 6
probe_hour = 0
cycles_to_try = 8
warp = 0.025, -68.5, 16.5, -63.5, 20.0
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"RTMA-GU", R"MODEL(
# The Real-Time Mesoscale analysis for Guam, hourly, from the open data bucket noaa-rtma-pds (there is no URMA for Guam): the same fields and charts as the contiguous United States one (2.5 km). The grid is put on a regular one.
id = RTMA-GU
label = NOAA/NCEP RTMA Guam surface analysis, 2.5 km
group = NWS analysis
kind = grib
url = {@rtma-aws}/gurtma.{date}/gurtma.t{cycle}z.2dvaranl_ndfd.grb2
index_suffix = .idx
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 3
warp = 0.025, 143.5, 12.2, 148.5, 17.0
sectors = world
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
)MODEL"},
        {"NARR", R"MODEL(
# The North American Regional Reanalysis, 32 km, every 3 hours from January 1979 to September 2014 (NCEI's archive; GRIB1 with wgrib inventories). A file of 55 MB for each analysis. The Lambert grid is
# put on a regular 0.25 degree one. The pressure levels are every 25 mb; the fields the charts need at them are height, temperature, wind and humidity (no relative humidity or vorticity).
id = NARR
check_run = 2010061512
label = NOAA/NCEP North American Regional Reanalysis (NCEI archive), 32 km
group = Archive
kind = grib
url = {@ncei-models}/north-american-regional-reanalysis/access/3-hourly/{year}{month}/{date}/narr-a_221_{date}_{cycle}00_000.grb
index_replaces = .grb
index_suffix = .inv
cycle_hours = 3
run_every = 3
lag_hours = 3
probe_hour = 0
cycles_to_try = 2
warp = 0.25, -175.0, 5.0, -45.0, 80.0
sectors = conus
hours = 0-0/1
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, UGRD, VGRD, SPFH, DPT, PRMSL, PWAT, CAPE, CIN, HLCY, RH
clone_fields = HGT|1000 mb, HGT|850 mb, HGT|700 mb, HGT|500 mb, HGT|300 mb, HGT|250 mb, HGT|200 mb, TMP|850 mb, TMP|700 mb, TMP|500 mb, TMP|300 mb, TMP|250 mb, TMP|200 mb, UGRD|850 mb, UGRD|700 mb, UGRD|500 mb, UGRD|300 mb, UGRD|250 mb, UGRD|200 mb, VGRD|850 mb, VGRD|700 mb, VGRD|500 mb, VGRD|300 mb, VGRD|250 mb, VGRD|200 mb, SPFH|850 mb, SPFH|700 mb, SPFH|500 mb, TMP|2 m above ground, DPT|2 m above ground, UGRD|10 m above ground, VGRD|10 m above ground, PRMSL|mean sea level, CAPE|surface, CIN|surface, PWAT|entire atmosphere (considered as a single layer), HLCY|3000-0 m above ground, RH|850 mb, RH|700 mb, RH|500 mb
clone_skip = anom, precip, thick, 850_vort_ht, 500_vort_ht
clone_pieces = false
# relative humidity is worked out from the specific humidity of the level and its temperature
clone_specific_humidity = true
)MODEL"},
        {"NAM-ANL", R"MODEL(
# The NAM analysis of the years before the open data bucket (4 March 2004 to April 2020; NCEI's historical folder), 12 km, four cycles a day, each cycle's file for the analysis and its 3 and 6 hour
# forecasts. GRIB1 files with wgrib inventories (NceiInventory puts them in NOAA's form). The Lambert grid is put on a regular 0.1 degree one.
id = NAM-ANL
check_run = 2015061512
label = NOAA/NCEP NAM analysis (NCEI archive), 12 km
group = Archive
kind = grib
url = {@ncei-models}/north-american-mesoscale-model/access/historical/analysis/{year}{month}/{date}/namanl_218_{date}_{cycle}00_{hour3}.grb
index_replaces = .grb
index_suffix = .inv
cycle_hours = 6
lag_hours = 6
probe_hour = 0
cycles_to_try = 2
warp = 0.1, -152.0, 12.0, -49.0, 62.0
sectors = conus
hours = 0-6/3
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, PRMSL, PWAT, CAPE, CIN, REFC, HLCY, VVEL, ABSV
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip
clone_pieces = false
)MODEL"},
        {"RAP-ANL", R"MODEL(
# The hourly analysis of the Rapid Update Cycle (to April 2012) and the Rapid Refresh that followed it, 13 km over North America, from NCEI's model archive (5 January 2005 on; the
# open data bucket takes over in 2021; NCEI's own folder goes on to the present, with its files from 16 May 2020 on). A file of 20 MB for every hour, with its own index. The grid is a Lambert one, put on a regular 0.1 degree one. The only forecast hour is the analysis.
id = RAP-ANL
check_run = 2015061512
label = NOAA/NCEP RUC / RAP hourly analysis (NCEI archive), 13 km
group = Archive
kind = grib
url = {@ncei-models}/rapid-refresh/access/historical/analysis/{year}{month}/{date}/rap_130_{date}_{cycle}00_000.grb2
index_replaces = .grb2
index_suffix = .inv
cycle_hours = 1
lag_hours = 1
probe_hour = 0
cycles_to_try = 2
warp = 0.1, -142.0, 15.0, -50.0, 58.0
sectors = conus
hours = 0-0/1
hourly_runs = true
overlays = true
list = true
clone = true
clone_variables = HGT, TMP, RH, UGRD, VGRD, DPT, MSLMA, PWAT, CAPE, CIN, REFC, HLCY, GUST, VIS, SPFH
clone_levels = 200 mb, 250 mb, 300 mb, 400 mb, 500 mb, 700 mb, 850 mb, 925 mb, 1000 mb
clone_skip = anom, precip
clone_pieces = false
clone_rename = PRMSL:MSLMA
)MODEL"},
        {"HREF", R"MODEL(
# the High-Resolution Ensemble Forecast on NOMADS: its own ready-made products (mean, pmmn, lpmm, avrg, sprd, prob, eas, ffri)
id = HREF
source_check = off | archive only: retired in Nov 2026, NOMADS no longer has it
alternate = REFS | its successor, the RRFS ensemble, from NOAA's AWS bucket
label = NOAA/NCEP HREF, 10 member 3 km ensemble, retired Nov 2026
group = Archive
kind = grib
url = {@nomads}/href/prod/href.{date}/ensprod/href.t{cycle}z.conus.{file}.f{hour2}.grib2
file_default = mean
file = when stat= => mean
file = {stat}
default_detail = *
probe_file = mean
cycle_hours = 6
lag_hours = 4
probe_hour = 36
cycles_to_try = 5
max_parallel = 4
warp = 0.03, -127.0, 22.0, -65.0, 52.0
sectors = conus
hours = 1-48/1
list = true
)MODEL"},
        {"SPCPOST", R"MODEL(
# SPC's post-processing of the REFS (SPC_POST v3, NWS SCN 26-77; the test area until it is in the real one)
id = SPCPOST
label = SPC post-processing of the REFS: calibrated thunder and severe guidance
source_label = SPC post-processing of the REFS
kind = whole
url = {@nomads}/spc_post/prod/spc_post.{date}/{dir}/spc_post.t{cycle}z.{name}.f{hour3}.grib2
file = {level}
member = b1-b9:1-9
probe_file = refsct/refsct_1hr
probe_hour = 1
cycle_hours = 6
lag_hours = 5
cycles_to_try = 4
max_parallel = 4
warp = 0.1, -170.0, 10.0, -50.0, 72.0
sectors = conus
hours = 1-60/1
run_every = 6
list = true
)MODEL"},
        {"SPCGEFS", R"MODEL(
# SPC's post-processing of the GEFS: the daily calibrated thunder and the machine-learning severe guidance
id = SPCGEFS
label = SPC post-processing of the GEFS: daily calibrated thunder, machine-learning severe
source_label = SPC post-processing of the GEFS
kind = whole
url = {@nomads}/spc_post/prod/spc_post.{date}/{dir}/spc_post.t{cycle}z.{name}.f{hour3}.grib2
file = {level}
member = b1-b9:1-9
probe_file = gefsct/gefsct
probe_hour = 36
cycle_hours = 12
lag_hours = 6
cycles_to_try = 4
max_parallel = 4
warp = 0.1, -170.0, 10.0, -50.0, 72.0
sectors = conus
hours = 36-204/24
run_every = 12
list = true
)MODEL"},
        {"_spc_post", R"MODEL(
# what SPC's post-processed NetCDF models (the mesoanalysis, the RRFS fields) have alike: a NetCDF file read by range, warped to 0.03 degrees over the contiguous United States, a run every hour
kind = netcdf
max_parallel = 4
warp = 0.03, -127.0, 22.0, -65.0, 52.0
nc_levels = 925, 850, 700, 500, 250
nc_variable = when variable=hght level~"^[0-9.]+ mb$" => hght@lev
nc_variable = when variable=tmpk level~"^[0-9.]+ mb$" => tmpk@lev
nc_variable = when variable=uwin level~"^[0-9.]+ mb$" => uwin@lev
nc_variable = when variable=vwin level~"^[0-9.]+ mb$" => vwin@lev
sectors = conus
hourly_runs = true
list = true
)MODEL"},
        {"SFCOA", R"MODEL(
# SPC's mesoanalysis (surface objective analysis, HRRR background), one NetCDF file an hour: a field is read by range
id = SFCOA
label = SPC mesoanalysis (SFCOA-HRRR)
include = spc_post
url = {@nomads}/spc_post/prod/spc_post.{date}/sfcoa-hrrr/spc_post.t{cycle}z.sfcoa_hrrr.final.nc
probe_hour = 0
cycle_hours = 1
lag_hours = 1
cycles_to_try = 6
hours = 0-0/1
)MODEL"},
        {"RRFSD", R"MODEL(
# the same fields computed from the RRFS forecasts, a NetCDF file for each hour of each run
id = RRFSD
alternate = RRFS | the same RRFS, from NOAA's AWS bucket
label = SPC severe weather fields from the RRFS (RRFSD)
source_label = SPC severe weather fields from the RRFS
include = spc_post
url = {@nomads}/spc_post/prod/spc_post.{date}/rrfsd/spc_post.t{cycle}z.rrfs_d.f{hour3}.nc
probe_hour = 1
cycle_hours = 1
lag_hours = 3
cycles_to_try = 8
hours = 0-84/1
on_missing = previous_run
preload_hours = 6
run_length = every 6 : 84 , else : 18
)MODEL"},
        {"GFS-WAVE", R"MODEL(
# GFS-Wave: the global 0.16 degree sea state, one file for each hour
id = GFS-WAVE
alternate = MF-WAVE | Meteo-France's global wave model, via Open-Meteo (a different model)
label = NOAA/NCEP GFS-Wave 0.16 degree
kind = grib
url = {@gfs-aws}/gfs.{date}/{cycle}/wave/gridded/gfswave.t{cycle}z.global.0p16.f{hour3}.grib2
cycle_hours = 6
lag_hours = 5
probe_hour = 384
extra_missing = 9999
hours = 0-120/1, 123-384/3
list = true
)MODEL"},
        {"GEFS-WAVE", R"MODEL(
# GEFS-Wave: the control member's sea state, 0.25 degree
id = GEFS-WAVE
alternate = MF-WAVE | Meteo-France's global wave model, via Open-Meteo (a different model)
label = NOAA/NCEP GEFS-Wave, control member, 0.25 degree
kind = grib
url = {@gefs-aws}/gefs.{date}/{cycle}/wave/gridded/gefs.wave.t{cycle}z.c00.global.0p25.f{hour3}.grib2
cycle_hours = 6
lag_hours = 7
probe_hour = 384
extra_missing = 9999
hours = 0-240/3, 246-384/6
list = true
)MODEL"},
    };
    return list;
}
