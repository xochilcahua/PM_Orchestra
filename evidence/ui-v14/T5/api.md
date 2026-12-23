# T5 Cables API

Headers: `shell/ui/patchbay/cables.h`, `shell/ui/patchbay/cable_layer.h`, `shell/ui/patchbay/patch_editor.h`, `shell/ui/patchbay/patchbay.h`.

## Core cable rules (`patch_editor.h`)

```cpp
struct CableCheck {
  bool ok = false;
  std::string reason;
};

CableCheck check_cable(uint32_t from, std::string_view outlet, uint32_t to, std::string_view inlet,
                       std::string_view param) const;
```

`check_cable` is the single rule source for what may connect. It checks the real Registry `ModuleInfo` and `Patch` Modules: the source Module and Outlet must exist, the target is either an existing Inlet or an existing non-Choice Parameter of a Module in the Patch. Failures return the same messages `add_cable` reports: `A Cable runs from an Outlet to an Inlet or a Parameter.`, `That Module has no such Inlet.`, `That Module has no such Parameter.`, `A Choice takes no Cables.` Core allows a Module to connect to itself and allows duplicate summing Cables; no prototype-only ban is applied. `add_cable` calls `check_cable`.

`set_cable_amount(size_t index, double amount)` accepts finite amounts for Inlet Cables and Parameter Cables alike.

## Graph and routing (`cables.h`)

```cpp
struct CableEndpoint {
  uint32_t module = 0;
  PortKind kind = PortKind::Inlet;
  std::string port;
};

struct CableDragAnchor {
  PortKind kind = PortKind::Outlet;
  uint32_t module = 0;
  std::string port;
};

struct CablePortKey {
  uint32_t module = 0;
  PortKind kind = PortKind::Inlet;
  std::string port;
};

struct CableConnection {
  bool ok = false;
  bool reversed = false;
  std::string reason;
  uint32_t from_module = 0;
  std::string from_outlet;
  uint32_t to_module = 0;
  std::string to_inlet;
  std::string to_param;
};

CableConnection resolve_cable_connection(const PatchEditor& editor, const CableEndpoint& anchor,
                                         const CableEndpoint& target);

struct CableRoute {
  size_t index = 0;
  bool feedback = false;
  std::string source;
  std::vector<CanvasPoint> points;
};

struct CableJunction {
  CanvasPoint point{};
  std::string source;
};

struct CableCrossing {
  CanvasPoint point{};
};

struct CableRouteResult {
  std::vector<CableRoute> routes;
  std::vector<CableJunction> junctions;
  std::vector<CableCrossing> crossings;
};

std::vector<bool> cable_feedback_flags(const Patch& patch);
CableRouteResult route_cables(const Patch& patch, const std::vector<CanvasBox>& boxes);
std::vector<CanvasPoint> route_fast_cable(size_t index, CanvasPoint from, CanvasPoint to, bool feedback);
std::vector<CanvasPoint> route_preview_points(CanvasPoint outlet, CanvasPoint target);
int hit_test_cables(const CableRouteResult& routes, CanvasPoint world, float radius = 7.0f);
double polyline_distance(const std::vector<CanvasPoint>& points, CanvasPoint p);

struct CableHighlight {
  std::set<size_t> cables;
  std::set<CablePortKey> ports;
};

CableHighlight selected_cable_highlight(const Patch& patch, int index);
CableHighlight trace_cable_highlight(const Patch& patch, const std::set<uint32_t>& selected_modules);

const CanvasPort* find_canvas_port(const CanvasBox& box, PortKind kind, std::string_view id);
CanvasPoint port_world_center(const std::vector<CanvasBox>& boxes, const CableEndpoint& endpoint,
                              bool* found = nullptr);
```

`resolve_cable_connection` accepts either drag direction. `reversed` is true when the anchor is the Inlet/Parameter and the target is the Outlet. Port coordinates come from `CanvasBox` (T4a/T4b real port positions). Routes are world-space orthogonal polylines whose first and last points equal the real Outlet and target port centres, with feedback flags following the core compilation order rule. With fewer than 24 Module boxes routing uses the prototype grid router and fills crossings and junctions; with 24 or more boxes it uses the prototype fast 4/6-segment router. `hit_test_cables` uses a 7 world-px half-width hit target around each polyline. `selected_cable_highlight` highlights one Cable and its two ports; `trace_cable_highlight` highlights Cables touching selected Modules, following saved bypassed downstream Modules through signal Inlet Cables. `cable_is_feedback` is the existing T7 helper declared in `inspector/params_tab.h`.

## Route cache and drawing (`cable_layer.h`)

```cpp
class CableRouter {
 public:
  void update(const Patch& patch, const std::vector<CanvasBox>& boxes);
  void invalidate();
  const CableRouteResult& result() const;
  size_t last_routed_cables() const;
  uint64_t update_count() const;
};

void draw_cable_layer(const CableRouteResult& routes, const Theme& theme, const FontSet& fonts, const Rect& viewport,
                      const CanvasView& view, float ui_scale, int selected_cable, const std::set<size_t>& active_cables,
                      const std::set<uint32_t>& selected_modules, bool preview_active,
                      const std::vector<CanvasPoint>& preview_points);
void draw_highlighted_ports(const Theme& theme, const std::vector<CanvasBox>& boxes, const Rect& viewport,
                            const CanvasView& view, float ui_scale, const std::set<CablePortKey>& ports);
```

`CableRouter::update` routes only Cables whose endpoint positions, feedback flag or topology changed; an unchanged update routes 0 Cables. `last_routed_cables()` reports the count routed by the last update. `update_count()` counts `update` and `invalidate` calls. Drawing uses TAD tokens: all non-feedback signal Cables share `cable_audio` and `stroke.cable`; feedback Cables use `cable_feedback` and a 6/4 world-px dash; selected/active Cables use `cable_selected` and `stroke.cable_selected`; preview uses `accent`, `stroke.cable_selected` and a 4/3 dash; crossings draw a 3.5 px half-gap in `bg_canvas` with `stroke.cable` * 3; junctions are 3 world-px `cable_audio` circles; highlighted ports keep circle/diamond pin shapes in `accent`. Cables draw behind Module boxes; highlighted pins draw above them. No per-kind signal colour is used.

## View additions (`patchbay.h`)

```cpp
int selected_cable() const;
void set_selected_cable(int index);
void set_on_select_cable(std::function<void(int)> f);
void set_on_add_module_and_connect(std::function<void(CanvasPoint, CableDragAnchor)> f);
const CableRouteResult& cable_routes() const;
int hit_test_cable(CanvasPoint screen) const;
std::vector<CanvasPoint> cable_points_screen(size_t index) const;
bool cable_drag_active() const;
std::vector<CanvasPoint> cable_preview_points() const;
```

`selected_cable` is `-1` when none. Selecting a Cable clears Module selection; selecting a Module clears Cable selection. `set_on_select_cable` fires on canvas-driven selection changes. Dragging an Outlet or an unconnected Inlet/Parameter starts a dashed preview from/to the real port centre. Releasing on a valid port calls `PatchEditor::add_cable` and toasts `CONNECTED CABLE`, `SUMMED +N CABLES ON PORT` or `CONNECTED FEEDBACK LOOP`; invalid drops leave the Patch unchanged and toast the uppercase core message. Dragging an Inlet/Parameter with exactly one attached Cable detaches it and re-patches from its source Outlet (empty release disconnects and toasts `DISCONNECTED CABLE`; two or more Cables do not detach). Empty release of a moved non-detached wire calls `set_on_add_module_and_connect(screen, anchor)`. Clicking a Cable selects it; double-clicking it calls `PatchEditor::remove_cable` and toasts `DISCONNECTED CABLE`. `cable_points_screen` returns the current screen-space route; `cable_preview_points` returns the world-space preview while dragging.

Registered names: `patchbay/cables` (viewport), `patchbay/cable/<index>` (world route screen bounding rect for each non-empty route) and `patchbay/cable_preview` (screen bounding rect while a wire drag is active).
