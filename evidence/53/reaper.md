# Isolated REAPER render

REAPER 7.86 rendered `gallery/reed/patch.json` through the built CLAP bundle from a separate resource folder: `-cfgfile "$PWD/build/reaper_cfg/reaper.ini"`, with `CLAP_PATH` pointing at `build/oc/pm_orchestra_assets`. The script `scripts/reaper_render_53.lua` logged `resource .../build/reaper_cfg`, loaded the plugin as FX 0, loaded the Patch as `clap_chunk`, inserted a C4 note at 0.1 s, saved `evidence/53/reaper/reaper.rpp`; the render command then wrote `evidence/53/reaper/reaper.wav`.

`pmo-analyze` reports both channels not silent, peak 0.1273 / 0.1190, rms 0.0493 / 0.0471, onset at sample 4925, zero NaN, Inf and denormals (`reaper_check.txt`, `reaper_analysis.json`). The user's REAPER `reaper.ini` and CLAP cache SHA-256 hashes are unchanged (`user-resource.txt`). The exact commands are in `evidence/53/reaper/command.txt`; `reaper_script.log` records the isolated resource path.
