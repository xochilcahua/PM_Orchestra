# #57 API

`<pmo/module.h>`

```cpp
struct ParamInfo {
  const char* id;
  const char* label;
  float min, max, def;
  Unit unit = Unit::Plain;
  std::span<const char* const> options = {};
  Taper taper = Taper::Linear;
  bool structural = false;
};

struct Setup {
  float sample_rate;
  int max_frames;
  std::span<const int> structural = {};
};
```

`ParamInfo::structural` is valid only with `Unit::Choice`. `Setup::structural` is indexed like `ModuleInfo::params` and holds the prepared Choice index for structural Parameters, with 0 in other slots.

`<pmo/engine.h>`

```cpp
struct StructuralRequest {
  uint32_t module = 0;
  int param = 0;
  int value = 0;
};

class Engine {
  bool has_structural_request() const;
  std::vector<StructuralRequest> take_structural_requests();
};
```

`has_structural_request` may be called from any thread. `take_structural_requests` runs on the main thread, returns at most one latest request per Module Parameter, and clears them. A structural change posted by an audio event leaves the running ParamSource at its prepared value.

`NodeCacheEntry` also carries the prepared structural values so `compile(..., &cache)` creates and prepares a fresh instance when one changes, keeping the old one for the crossfade.
