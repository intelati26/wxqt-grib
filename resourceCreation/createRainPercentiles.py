#!/usr/bin/env python3
# *****************************************************************************
# * This file is part of wxqt.  Licensed under the GNU General Public License v3.
# * See the COPYING file for the full license text.
# *****************************************************************************
#
# Builds res/rainpct.bin, how much rain a day has to bring to be a big one for the place and the time of year: the 90th, 95th and 99th percentile of the days that had rain, for each
# 0.25 degree cell of the contiguous United States and each month, 1991-2020. The source is NOAA PSL's copy of the CPC Unified Gauge-Based Analysis of Daily Precipitation over CONUS (one file
# of 365 or 366 days a year, 9 MB each: 270 MB for the thirty years, kept in --work and not needed again).
#
# A day is a wet day with 1 mm or more. Each month's percentiles are taken over the days of that month and the month on each side (a window of about three months), so that a dry place still
# has the samples (a cell with under 40 wet days in the window has no value: 65535). Values are in tenths of a millimeter, 16 bits.
#
# File: int32 magic "RNP1", int32 columns, rows, double lon0 (west edge), lat0 (north edge), step (degrees), then 12 months x 3 percentiles x rows x columns of uint16 (row 0 is the northern one).
#
# Usage:  createRainPercentiles.py --out res/rainpct.bin [--work DIR] [--first 1991] [--last 2020]
# Needs numpy and gdal_translate on the PATH.

import argparse, calendar, os, struct, subprocess, sys, time, urllib.request
import numpy as np

BASE = "https://psl.noaa.gov/thredds/fileServer/Datasets/cpc_us_precip/%sprecip.V1.0.%d.nc"   # (1948-2006 here, 2007 on in RT/)
COLUMNS, ROWS, LON0, LAT0, STEP = 300, 120, -130.0, 50.0, 0.25
WET_MM = 1.0
MIN_WET_DAYS = 40
PERCENTILES = (90.0, 95.0, 99.0)

def fetch(year, work):
    nc = os.path.join(work, "p%d.nc" % year)
    raw = os.path.join(work, "p%d.raw" % year)
    if not os.path.exists(raw):
        if not os.path.exists(nc):
            url = BASE % ("" if year <= 2006 else "RT/", year)
            # curl, not urllib: the server sometimes ends a transfer a few hundred KB short, and curl takes up from where it stopped (-C -)
            for attempt in range(5):
                done = subprocess.run(["curl", "-s", "-f", "-L", "-m", "300", "-C", "-", "-A", "wxqt", "-o", nc + ".part", url]).returncode == 0
                if done:
                    os.replace(nc + ".part", nc)
                    break
                print("year", year, "attempt", attempt + 1, "failed", flush=True)
                if attempt == 4:
                    sys.exit("could not fetch " + url)
                time.sleep(5)
            time.sleep(1)
        subprocess.run(["gdal_translate", "-q", "-of", "ENVI", "-ot", "Float32", nc, raw], check=True, stdout=subprocess.DEVNULL)
    days = 366 if calendar.isleap(year) else 365
    data = np.fromfile(raw, dtype="<f4")
    if data.size != days * ROWS * COLUMNS:
        sys.exit("%s: %d values, expected %d days of %d x %d" % (raw, data.size, days, COLUMNS, ROWS))
    return data.reshape(days, ROWS, COLUMNS)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", default="rain_work")
    ap.add_argument("--first", type=int, default=1991)
    ap.add_argument("--last", type=int, default=2020)
    args = ap.parse_args()
    os.makedirs(args.work, exist_ok=True)
    years = list(range(args.first, args.last + 1))
    for y in years:   # (the files first, one at a time: the server is not hurried)
        fetch(y, args.work)
        print("year", y, flush=True)
    out = np.full((12, len(PERCENTILES), ROWS, COLUMNS), 65535, dtype=np.uint16)
    for month in range(1, 13):
        wanted = {month, (month - 2) % 12 + 1, month % 12 + 1}
        stack = []
        for y in years:
            data = fetch(y, args.work)
            day = 0
            for m in range(1, 13):
                length = calendar.monthrange(y, m)[1]
                if m in wanted:
                    stack.append(data[day:day + length])
                day += length
        rain = np.concatenate(stack).astype(np.float32)
        rain[~np.isfinite(rain) | (rain < -1.0) | (rain > 2000.0)] = np.nan   # (the sea and Canada have no value)
        wet = np.where(rain >= WET_MM, rain, np.nan)
        count = np.sum(~np.isnan(wet), axis=0)
        values = np.nanpercentile(wet, PERCENTILES, axis=0)   # (percentile, rows, columns)
        for k in range(len(PERCENTILES)):
            tenths = np.round(values[k] * 10.0)
            tenths[(count < MIN_WET_DAYS) | np.isnan(tenths)] = 65535
            out[month - 1, k] = np.minimum(tenths, 65535).astype(np.uint16)
        print("month", month, "cells with a value", int(np.sum(out[month - 1, 1] != 65535)), flush=True)
    with open(args.out, "wb") as f:
        f.write(b"RNP1" + struct.pack("<ii", COLUMNS, ROWS) + struct.pack("<ddd", LON0, LAT0, STEP))
        f.write(out.astype("<u2").tobytes())
    print("wrote", args.out, os.path.getsize(args.out), "bytes")

main()
