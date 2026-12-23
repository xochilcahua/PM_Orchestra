-- SPDX-License-Identifier: GPL-3.0-or-later
local source = debug.getinfo(1, "S").source
local root = source:match("@(.*)/scripts/reaper_render_53.lua") or os.getenv("PMO_ROOT")
if not root or root == "" then root = "." end
local log = assert(io.open(root .. "/evidence/53/reaper/reaper_script.log", "w"))
local function say(...)
  local parts = {}
  for i = 1, select("#", ...) do parts[#parts + 1] = tostring(select(i, ...)) end
  log:write(table.concat(parts, " ") .. "\n")
  log:flush()
end
local function b64(s)
  local alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
  local out = {}
  local i = 1
  while i <= #s do
    local a = s:byte(i) or 0
    local b = s:byte(i + 1) or 0
    local c = s:byte(i + 2) or 0
    local n = (a << 16) | (b << 8) | c
    local x = (n >> 18) & 63
    out[#out + 1] = alphabet:sub(x + 1, x + 1)
    x = (n >> 12) & 63
    out[#out + 1] = alphabet:sub(x + 1, x + 1)
    if i + 1 <= #s then
      x = (n >> 6) & 63
      out[#out + 1] = alphabet:sub(x + 1, x + 1)
    else
      out[#out + 1] = "="
    end
    if i + 2 <= #s then
      x = n & 63
      out[#out + 1] = alphabet:sub(x + 1, x + 1)
    else
      out[#out + 1] = "="
    end
    i = i + 3
  end
  return table.concat(out)
end
local function run()
  local patch_file = assert(io.open(root .. "/gallery/reed/patch.json", "r"))
  local patch = patch_file:read("*a")
  patch_file:close()
  say("resource", reaper.GetResourcePath())
  reaper.InsertTrackAtIndex(0, true)
  local track = reaper.GetTrack(0, 0)
  local fx = reaper.TrackFX_AddByName(track, "CLAP: PM Orchestra (PM Orchestra contributors)", false, -1)
  say("fx", fx)
  if fx < 0 then return false end
  local set_ok = reaper.TrackFX_SetNamedConfigParm(track, fx, "clap_chunk", b64(patch))
  say("set_chunk", set_ok)
  local get_ok, chunk = reaper.TrackFX_GetNamedConfigParm(track, fx, "clap_chunk")
  say("get_chunk", get_ok, chunk and #chunk or "nil")
  local item = reaper.CreateNewMIDIItemInProj(track, 0.1, 0.7, false)
  local take = reaper.GetActiveTake(item)
  local note_ok = reaper.MIDI_InsertNote(take, false, false, 0, 960, 0, 60, 100, false)
  say("item", item ~= nil, "note", note_ok)
  reaper.MIDI_Sort(take)
  reaper.GetSetProjectInfo(0, "PROJECT_SRATE", 48000, true)
  reaper.GetSetProjectInfo(0, "PROJECT_SRATE_USE", 1, true)
  reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true)
  reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
  reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 1, true)
  reaper.GetSetProjectInfo(0, "RENDER_TAILFLAG", 0, true)
  reaper.GetSetProjectInfo(0, "RENDER_DITHER", 0, true)
  reaper.GetSetProjectInfo(0, "RENDER_ADDTOPROJ", 0, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAQ==", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", root .. "/evidence/53/reaper", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", "reaper", true)
  reaper.Main_SaveProjectEx(0, root .. "/evidence/53/reaper/reaper.rpp", 0)
  local saved = io.open(root .. "/evidence/53/reaper/reaper.rpp", "r")
  say("saved", saved ~= nil)
  if saved then saved:close() end
  reaper.Main_openProject("noprompt:" .. root .. "/evidence/53/reaper/reaper.rpp")
  return true
end
local ok, result = pcall(run)
say("ok", ok, result)
log:close()
reaper.Main_OnCommand(40004, 0)
