// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include "session.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace pmo::shell::detail {

bool load_patch_state(Shell* s, const std::string& text, std::string* error) {
  pmo::Patch next;
  const pmo::LoadResult loaded =
      pmo::load_patch(text, pmo::Registry::global(), next, float(s->sample_rate));
  if (!loaded.ok) {
    if (error != nullptr) *error = loaded.error;
    return false;
  }
  const bool active = s->active.load(std::memory_order_acquire) && s->engine != nullptr;
  const bool same_shape = matches_active_shape(s, next.settings);
  const bool polyphony_changed = next.settings.polyphony != s->patch.settings.polyphony;
  const pmo::Patch previous = s->patch;
  const pmo::SlotCounts counts = slot_counts(s);
  std::unique_ptr<pmo::CompiledSchedule> schedule;
  pmo::NodeCache next_cache = s->node_cache;
  if (active && same_shape) {
    pmo::CompileResult compiled =
        pmo::compile(next, pmo::Registry::global(), s->sample_rate, &next_cache);
    if (compiled.schedule == nullptr) {
      if (error != nullptr) *error = compiled.error;
      return false;
    }
    schedule = std::move(compiled.schedule);
  }
  commit_loaded_slots(s, previous, next, counts);
  s->patch = next;
  pmo::ui::FileState file = current_file(s);
  s->identity.remember(file);
  const PatchIdentity::Found given = s->identity.find(text, file.document);
  const bool known = given.kind == PatchIdentity::Kind::Known;
  const bool same_document = known && given.file.document == file.document;
  s->editor.replace_patch_from_host(s->patch, same_document);
  if (!known) {
    if (given.kind == PatchIdentity::Kind::Shared) file = {};
    file.host_loaded(s->editor.save(), s->patch.modules.empty());
  } else if (!same_document) {
    file = given.file;
    file.compare_with_disk();
  }
  s->file_state = file;
  if (s->gui) s->gui->restore_file_state(file);
  if (!active) {
    s->live_dirty = false;
    s->pending_restart = false;
  } else if (same_shape) {
    s->pending_restart = false;
    if (post_live_schedule(s, std::move(schedule), true, counts))
      s->node_cache = std::move(next_cache);
    else if (s->host != nullptr && s->host->request_callback != nullptr)
      s->host->request_callback(s->host);
  } else {
    s->live_dirty = false;
    s->pending_restart = true;
    request_restart(s);
  }
  if (polyphony_changed) announce_voice_info(s);
  announce_params_rescan(s);
  return true;
}

namespace {

bool st_save(const clap_plugin_t* p, const clap_ostream_t* os) {
  Shell* s = self(p);
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  const std::string text = pmo::save_patch(s->patch);
  size_t done = 0;
  while (done < text.size()) {
    const int64_t w = os->write(os, text.data() + done, text.size() - done);
    if (w <= 0) return false;
    done += size_t(w);
  }
  const pmo::ui::FileState file = current_file(s);
  s->identity.gave_to_host(text, file);
  if (runs_standalone(s) && s->session_started) {
    pmo::gui::save_session(text, file, file.known ? file.saved_text != s->editor.save() : !s->patch.modules.empty());
  }
  return true;
}

bool st_load(const clap_plugin_t* p, const clap_istream_t* is) {
  Shell* s = self(p);
  std::string text;
  char buffer[4096];
  for (;;) {
    const int64_t r = is->read(is, buffer, sizeof(buffer));
    if (r < 0) return false;
    if (r == 0) break;
    text.append(buffer, size_t(r));
  }
  try {
    if (!load_patch_state(s, text)) return false;
    s->session_started = true;
    if (runs_standalone(s) && s->identity.find(text, current_file(s).document).kind == PatchIdentity::Kind::New) {
      s->file_state = pmo::gui::load_session(text, s->editor.save(), s->patch.modules.empty());
      if (s->gui) s->gui->restore_file_state(s->file_state);
    }
    return true;
  } catch (...) {
    return false;
  }
}

}

const clap_plugin_state_t kState = {st_save, st_load};

}
