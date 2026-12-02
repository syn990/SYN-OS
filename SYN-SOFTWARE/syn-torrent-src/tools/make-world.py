#!/usr/bin/env python3
# Makes resources/world.txt, the map SYN-TORRENT draws its peers on, from
# Natural Earth (public domain, naturalearthdata.com):
#   ne_110m_land.geojson              the coastlines
#   ne_50m_admin_0_countries.geojson  a point and a name per country
# Both are in github.com/nvkelso/natural-earth-vector under geojson/.
#   make-world.py LAND.geojson COUNTRIES.geojson > resources/world.txt
# Lines:  C <ISO2> <lat> <lon> <name>      one per country
#         P <lon>,<lat> <lon>,<lat> ...    one per coastline ring
import json, sys

land = json.load(open(sys.argv[1]))
countries = json.load(open(sys.argv[2]))

seen = {}
for f in countries["features"]:
    p = f["properties"]
    cc = p["ISO_A2_EH"]
    if len(cc) != 2 or not cc.isalpha() or cc in seen:
        continue
    seen[cc] = (p["LABEL_Y"], p["LABEL_X"], p["NAME_EN"] or p["NAME"])
for cc in sorted(seen):
    lat, lon, name = seen[cc]
    print(f"C {cc} {lat:.2f} {lon:.2f} {name}")

for f in land["features"]:
    g = f["geometry"]
    polys = g["coordinates"] if g["type"] == "MultiPolygon" else [g["coordinates"]]
    for poly in polys:
        ring = poly[0]
        if min(y for _, y in ring) < -60:      # Antarctica: not on the map
            continue
        print("P " + " ".join(f"{x:.1f},{y:.1f}" for x, y in ring))
