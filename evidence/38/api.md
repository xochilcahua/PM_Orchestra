# #37 Part 2 API

`<pmo/engine.h>` adds the live edit interface:

```cpp
class CompiledSchedule {
  static std::size_t live_count();
};

struct NoteEnd {
  int port = 0;
  int channel = 0;
  int key = 0;
  int note_id = -1;
  int frame = 0;
};

int output_converter_delay(int octaves);

class Engine {
  explicit Engine(std::unique_ptr<CompiledSchedule> schedule, std::size_t edit_queue_capacity = 64);
  bool post_schedule(std::unique_ptr<CompiledSchedule> next);
  bool post_param(uint32_t module, int index, float value);
  std::unique_ptr<CompiledSchedule> poll_replaced();
  void reset();
};

class PatchEditor {
 public:
  PatchEditor(const Patch& patch, const Registry& registry, double host_rate);
  const Patch& patch() const;
  bool dirty() const;
  const std::string& error() const;
  CompileResult build();
  bool add_module(const PatchModule& module);
  bool delete_module(uint32_t id);
  bool add_cable(const PatchCable& cable);
  bool delete_cable(std::size_t index);
  bool set_parameter(uint32_t module, const std::string& param, double value);
  bool set_cable_amount(std::size_t index, double amount);
  bool set_data(uint32_t module, const Json& data);
  bool set_settings(const PatchSettings& settings);
  bool flush(Engine& engine);
  void idle(Engine& engine);
};
```

`PatchEditor` owns the Patch and its `NodeCache`. Each edit marks the Patch dirty. `flush` compiles the latest Patch on the main thread and posts it through the Engine's edit queue; if the queue is full it returns false and leaves the Patch dirty. `idle` tries `flush` and then frees every schedule returned by `poll_replaced`. `build` compiles the current Patch with the same cache without posting it. `delete_module` also removes the Cables attached to the Module. `add_cable` appends to the Cable list in drawing order.

`post_param` and `post_schedule` use the same single-producer, single-consumer edit queue, so the audio thread applies them in the order they were posted at a block boundary. `reset` clears Voices, Module state, delay tails, Feedback buffers, boundary state, converters and the Safety Limiter without allocating or freeing memory. `CompiledSchedule::live_count` counts live schedules. `NoteEnd::frame` is the sample offset within the current `Engine::process` call, and `output_converter_delay` is shared by the Engine and the CLAP shell.
