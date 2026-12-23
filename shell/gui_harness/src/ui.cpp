// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/gui/ui.h>

#include <algorithm>
#include <stdexcept>

#include "png_io.h"
#include "rasterizer.h"

namespace pmo::gui {

bool WidgetRegistry::has(const std::string& name) const {
  auto it = std::lower_bound(items_.begin(), items_.end(), name,
                             [](const auto& p, const std::string& n) { return p.first < n; });
  return it != items_.end() && it->first == name;
}

Rect WidgetRegistry::rect(const std::string& name) const {
  auto it = std::lower_bound(items_.begin(), items_.end(), name,
                             [](const auto& p, const std::string& n) { return p.first < n; });
  if (it == items_.end() || it->first != name) throw std::out_of_range("no widget named '" + name + "'");
  return it->second;
}

std::vector<std::string> WidgetRegistry::names() const {
  std::vector<std::string> out;
  out.reserve(items_.size());
  for (const auto& p : items_) out.push_back(p.first);
  return out;
}

void WidgetRegistry::set(const std::string& name, Rect r) {
  auto it = std::lower_bound(items_.begin(), items_.end(), name,
                             [](const auto& p, const std::string& n) { return p.first < n; });
  if (it != items_.end() && it->first == name) it->second = r;
  else items_.insert(it, {name, r});
}

void name_rect(const char* name, Rect r) {
  if (!ImGui::GetCurrentContext()) return;
  auto* reg = static_cast<WidgetRegistry*>(ImGui::GetIO().UserData);
  if (reg) reg->set(name, r);
}

void name_item(const char* name) {
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  name_rect(name, {a.x, a.y, b.x, b.y});
}

struct Ui::Impl {
  UiConfig cfg;
  ImGuiContext* ctx = nullptr;
  std::function<void()> scene;
  Image image;
  WidgetRegistry current, last;
  uint64_t frames = 0, hash = 0, prev_hash = 0;

  struct Scope {
    explicit Scope(Impl& i) { ImGui::SetCurrentContext(i.ctx); }
  };
};

namespace {
uint64_t fnv(uint64_t h, const void* data, size_t n) {
  const auto* p = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < n; ++i) {
    h ^= p[i];
    h *= 1099511628211ull;
  }
  return h;
}
uint64_t hash_draw_data(ImDrawData* dd) {
  uint64_t h = 14695981039346656037ull;
  if (!dd) return h;
  for (const ImDrawList* dl : dd->CmdLists) {
    h = fnv(h, dl->VtxBuffer.Data, size_t(dl->VtxBuffer.Size) * sizeof(ImDrawVert));
    h = fnv(h, dl->IdxBuffer.Data, size_t(dl->IdxBuffer.Size) * sizeof(ImDrawIdx));
    for (const ImDrawCmd& c : dl->CmdBuffer) {
      h = fnv(h, &c.ClipRect, sizeof c.ClipRect);
      h = fnv(h, &c.VtxOffset, sizeof c.VtxOffset);
      h = fnv(h, &c.IdxOffset, sizeof c.IdxOffset);
      h = fnv(h, &c.ElemCount, sizeof c.ElemCount);
    }
  }
  return h;
}
}

Ui::Ui(UiConfig cfg) : impl_(std::make_unique<Impl>()) {
  impl_->cfg = cfg;
  impl_->ctx = ImGui::CreateContext();
  ImGui::SetCurrentContext(impl_->ctx);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.DisplaySize = ImVec2(float(cfg.width), float(cfg.height));
  io.DisplayFramebufferScale = ImVec2(cfg.dpi_scale, cfg.dpi_scale);
  io.DeltaTime = 1.0f / 60.0f;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
  io.ConfigMacOSXBehaviors = false;
  ImGui::GetStyle().AntiAliasedLinesUseTex = false;
  io.UserData = &impl_->current;
  io.Fonts->AddFontDefault();

  impl_->image.width = int(float(cfg.width) * cfg.dpi_scale);
  impl_->image.height = int(float(cfg.height) * cfg.dpi_scale);
  impl_->image.rgba.assign(size_t(impl_->image.width) * size_t(impl_->image.height) * 4, 0);
}

Ui::~Ui() {
  if (impl_ && impl_->ctx) {
    ImGui::SetCurrentContext(impl_->ctx);
    ImGui::GetIO().UserData = nullptr;
    ImGui::DestroyContext(impl_->ctx);
  }
}

void Ui::set_scene(std::function<void()> f) { impl_->scene = std::move(f); }

void Ui::step() {
  Impl::Scope s(*impl_);
  impl_->current = WidgetRegistry{};
  ImGui::NewFrame();
  if (impl_->scene) impl_->scene();
  ImGui::Render();
  ImDrawData* dd = ImGui::GetDrawData();
  raster_update_textures(dd);
  impl_->prev_hash = impl_->hash;
  impl_->hash = hash_draw_data(dd);
  if (impl_->cfg.rasterize) raster_render(dd, impl_->cfg.dpi_scale, impl_->cfg.clear, impl_->image);
  impl_->last = std::move(impl_->current);
  impl_->current = WidgetRegistry{};
  ++impl_->frames;
}

int Ui::settle() {
  constexpr int kMaxFrames = 60;
  step();
  step();
  int n = 2;
  while (impl_->hash != impl_->prev_hash && n < kMaxFrames) {
    step();
    ++n;
  }
  return n;
}

uint64_t Ui::frame_count() const { return impl_->frames; }
uint64_t Ui::draw_hash() const { return impl_->hash; }
uint64_t Ui::previous_draw_hash() const { return impl_->prev_hash; }
const Image& Ui::image() const { return impl_->image; }
std::vector<uint8_t> Ui::png_bytes() const { return detail::encode_png(impl_->image); }
bool Ui::write_png(const std::string& path) const { return detail::write_png_file(path, impl_->image); }
const WidgetRegistry& Ui::widgets() const { return impl_->last; }

void Ui::mouse_move(float x, float y) {
  Impl::Scope s(*impl_);
  ImGui::GetIO().AddMousePosEvent(x, y);
}
void Ui::mouse_button(int button, bool down) {
  Impl::Scope s(*impl_);
  ImGui::GetIO().AddMouseButtonEvent(button, down);
}
void Ui::key(ImGuiKey k, bool down) {
  Impl::Scope s(*impl_);
  ImGui::GetIO().AddKeyEvent(k, down);
}
void Ui::type_text(const std::string& utf8) {
  Impl::Scope s(*impl_);
  ImGui::GetIO().AddInputCharactersUTF8(utf8.c_str());
}

void Ui::click(float x, float y) {
  mouse_move(x, y);
  settle();
  mouse_button(0, true);
  step();
  mouse_button(0, false);
  settle();
}

void Ui::click(const std::string& widget) {
  const Rect r = impl_->last.rect(widget);
  click(r.cx(), r.cy());
}

void Ui::right_click(float x, float y) {
  mouse_move(x, y);
  settle();
  mouse_button(1, true);
  step();
  mouse_button(1, false);
  settle();
}

void Ui::right_click(const std::string& widget) {
  const Rect r = impl_->last.rect(widget);
  right_click(r.cx(), r.cy());
}

void Ui::drag(float x0, float y0, float x1, float y1, int move_frames) {
  mouse_move(x0, y0);
  settle();
  mouse_button(0, true);
  step();
  const int n = std::max(1, move_frames);
  for (int i = 1; i <= n; ++i) {
    const float t = float(i) / float(n);
    mouse_move(i == n ? x1 : x0 + (x1 - x0) * t, i == n ? y1 : y0 + (y1 - y0) * t);
    step();
  }
  mouse_button(0, false);
  step();
  mouse_move(x1 + 1.0f, y1);
  settle();
}

}
