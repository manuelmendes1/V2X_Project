# SUMO — georeference toolchain smoke test

- Date: 2026-10-22
- Status: PASS for toolchain smoke test only
- Scope: temporary synthetic network; not a production scenario

## Environment

- OS reported: Ubuntu 26.04.1 LTS
- System converter: `/usr/bin/netconvert`
- System converter version: SUMO 1.25.0
- The converter completed successfully with `--proj.utm true`.

## Synthetic input

Two temporary nodes were used:

- `n0`: longitude -8.6200, latitude 41.1400
- `n1`: longitude -8.6100, latitude 41.1400

A single edge connected the nodes. The input and output were confined to
a temporary directory under `/tmp/sumo-georef-smoke.*`.

These coordinates are test fixtures chosen for this smoke test. They do not
establish the project's selected geographic area or the provenance of any
real road network. No OSM data was imported.

## Observed output metadata

- `netOffset`: `-531890.90,-4554368.16`
- `convBoundary`: `0.00,0.00,839.24,3.71`
- `origBoundary`: `-8.620000,41.140000,-8.610000,41.140000`
- `projParameter`: `+proj=utm +zone=29 +ellps=WGS84 +datum=WGS84 +units=m +no_defs`

The smoke test confirmed that the system converter can generate a network
with an explicit WGS84/UTM projection from geographic test coordinates.

## Toolchain issue

The converter in `/usr/local/bin` reports SUMO 1.26.0 but cannot load
`libgdal.so.34`. The system provides `libgdal.so.38`. Do not work around
this mismatch by creating a symlink between incompatible GDAL ABI versions.

For controlled network conversion tests, `/usr/bin/netconvert` was used
explicitly. No PATH, system library, or SUMO runtime configuration was
changed by this smoke test.

## Limitations

This result does not demonstrate:

- acquisition or provenance of actual cartographic data;
- a real OSM road network for the project's chosen area;
- correspondence between actual roads and their geographic positions;
- validated TraCI local-to-geographic conversion for the production scenario;
- integration with CPM or the ns-3 production pipeline.

The existing network under `scenario/legacy-local/` was not modified.

## Next gate

Select and document the actual geographic area and obtain a suitable
cartographic source. Generate the new network separately under
`scenario/georeferenced/`, validate its projection and known control points,
and preserve the generated scenario and source metadata as versioned evidence.
