# Research: plugin shell, ImGui hosting and toolchain

Ticket: GitHub issue 5. Researched 2026-12-13 on the development Mac (arm64, macOS 27.2.1, Apple clang 21, Command Line Tools only). Shallow, read-only clones were made at the pinned commits recorded below; they were not part of this repository. Nothing from the clones was built or run. The one program I compiled and ran was a temporary OpenGL probe (section 1), not kept in this repository. Anything I could not check is marked **unverified**.

## 0. Recommendation

Use exactly this stack. It agrees with ADR-0003, ADR-0004, ADR-0006 and ADR-0011. I found **no ADR conflict and no blocker** for pugl + OpenGL 3 on macOS.

- **Shell:** bare CLAP written as a static library, assembled into CLAP, VST3, AUv2 and standalone by `make_clapfirst_plugins()` from clap-wrapper v0.18.0. Skip AUv3: it needs the Xcode generator and full Xcode, which the Mac does not have.
- **Windowing and GL:** pugl (vendored, ISC) with an OpenGL 3.2 core context. On macOS that is a 4.1 core context, which I confirmed on this machine. Dear ImGui v1.92.9b with its stock `imgui_impl_opengl3` renderer and a small platform backend of our own that feeds pugl events into ImGui (about 300 lines).
- **Patch Bay:** imgui-node-editor v0.9.4 (commit `1e0e494`). Its own CI builds it against Dear ImGui v1.92.9b, which is the version we pin. Fallbacks are in section 2.
- **Screenshots:** a CPU rasterizer for `ImDrawData` plus `stb_image_write` produces PNGs. It needs no window, GPU or Mesa, and gives the same result on macOS, Linux and Windows. Input is injected through ImGui's own event queue (`io.AddMousePosEvent` and similar). **Do not adopt Dear ImGui Test Engine.** Its licence is custom and not GPL-compatible in any clear sense (section 3.3).
- **Conformance:** `clap-validator` 0.4.1 prebuilt binaries (MIT), the Steinberg `validator` built through clap-wrapper's `vst3_validator` target, and macOS `auval -strict`.
- **CI:** Linux on every push, macOS and Windows on pushes to `main` and nightly. The repo is private, so macOS minutes cost 10 times a Linux minute. Making the repo public would make all of it free (section 6).
- **Build tools:** CMake 4.5.1 and Ninja 1.13.2 (Homebrew). The owner installs nothing else (section 7).

### Dependency table

| Name | Pin | Licence (GPL-3.0-or-later compatible) | How brought in | Purpose |
|---|---|---|---|---|
| CMake | 4.5.1 (min required 3.24) | BSD-3 (tool only) | Homebrew / runner | Build |
| Ninja | 1.13.2 | Apache-2.0 (tool only) | Homebrew / runner | Build |
| CLAP headers | 1.2.10, `195b42a004144fab0b3cf95e9c067187d15365b7` | MIT | FetchContent (pinned SHA), target name `clap` | Plugin API |
| clap-wrapper | v0.18.0, `c3a2531a5e66572b4246fc64271e2103d0de37bb` | MIT | FetchContent (pinned SHA) | CLAP to VST3, AUv2, standalone |
| VST3 SDK | `v3.8.0_build_66` (tag the wrapper pins; latest is `v3.8.1_build_84`) | MIT | Fetched by clap-wrapper (`CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES=ON`) | VST3 wrapper, `validator` |
| AudioUnitSDK | `AudioUnitSDK-1.1.0` (wrapper's pin; Apple has 1.4.0) | Apache-2.0 (one-way compatible with GPLv3) | Fetched by clap-wrapper | AUv2 wrapper (macOS only) |
| RtAudio / RtMidi | 6.0.1 / 6.0.0 | MIT-like | Fetched by clap-wrapper | Linux standalone audio and MIDI |
| WIL | v1.0.240803.1 | MIT | Fetched by clap-wrapper | Windows standalone |
| pugl | `a008cb5a53f9d89af02f8899ad76cb9d4635869d` (2026-11-30, meson version 0.7.1) | ISC | Vendored in `third_party/pugl/`, own `CMakeLists.txt` | Window, GL context, input |
| Dear ImGui | v1.92.9b, `f1cc2ae15e53a861a874c3034aae6798fde194ab` | MIT | Vendored in `third_party/imgui/` | UI |
| imgui-node-editor | v0.9.4, `1e0e494f1a86885eb332ca518543108ccd88d13e` | MIT | Vendored in `third_party/imgui-node-editor/` | Patch Bay |
| stb_image_write | stb commit `21866938dc8288aec83f31bb02e655a0d3847cd7` | MIT or public domain (dual) | Vendored single header | PNG output for screenshots |
| clap-validator | 0.4.1 | MIT | Prebuilt zip, SHA-256 checked (section 5) | CLAP conformance |
| Steinberg `validator` | built from the VST3 SDK above | MIT (SDK 3.8) | `cmake --build --target vst3_validator` | VST3 conformance |
| `auval` | ships with macOS (`/usr/bin/auval`) | n/a (tool) | none | AU conformance |
| pluginval (optional) | v1.0.4 (latest stable; v2.0.0-beta3 is a pre-release) | GPL-3.0 (tool only, never linked) | Release zip | Second opinion on VST3 and AU |
| Dear ImGui Test Engine | **not adopted** | custom, see 3.3 | n/a | n/a |

Pin rules for implementers:

- Vendored code keeps its licence headers and gets a line in `THIRD_PARTY.md` (workflow standing rule).
- The vendor commit goes in a `third_party/<name>/VENDORED.txt` file next to the sources.
- Everything fetched is pinned by commit SHA or tag, and the CMake file asserts the version it expects.

## 1. pugl + OpenGL 3 + Dear ImGui inside a CLAP window

### 1.1 State of pugl and the ADR-0011 check

- Canonical repo is `https://gitlab.com/lv2/pugl`, mirrored at `https://github.com/lv2/pugl`. HEAD on both is `a008cb5a53f9d89af02f8899ad76cb9d4635869d`, dated 2026-11-30, and `meson.build` says version 0.7.1. The tags on both remotes stop at v0.3.0 (checked with `git ls-remote`), so **pin the commit, not a tag**.
- Licence: ISC (`pugl/COPYING`, `pugl/LICENSES/`).
- The author states the design goals in `pugl/README.md`: support for embedding in native windows (plugins), no static data so several instances can coexist, and suitability for vendoring.
- There is an embedding demo to copy from: `pugl/examples/pugl_embed_gl_demo.c`.
- pugl is built with meson only. The documented way to use it without meson is "Vendoring Manually" (`pugl/doc/deployment.rst`). The sources we need are:
  - all platforms: `src/common.c`, `src/internal.c`;
  - macOS: `src/mac.m`, `src/mac_gl.m`;
  - Windows: `src/win.c`, `src/win_gl.c`;
  - X11: `src/x11.c`, `src/x11_gl.c`.

  Include path is `include/`. Define `PUGL_STATIC`, and `GL_SILENCE_DEPRECATION` for the macOS files (`meson.build` does the same).
- Link libraries:
  - macOS: Cocoa, OpenGL;
  - Windows: dwmapi, gdi32, shell32, shlwapi, user32, opengl32;
  - Linux: X11, Xext, Xrandr, Xcursor, GL/GLX.

  The Linux dev packages on Debian and Ubuntu are `libx11-dev libxext-dev libxrandr-dev libxcursor-dev libgl-dev`. The package names are my inference from the library names, so **unverified**.
- There is no Wayland backend. On Linux, CLAP hosts offer the `x11` window API, so this matches how hosts work. Behaviour under XWayland is **unverified**.

### 1.2 State of OpenGL on current macOS (the decisive check)

Evidence from this machine (macOS 27.2.1, Apple M4 Pro, SDK `MacOSX27.2.sdk`):

- `/System/Library/Frameworks/OpenGL.framework` exists, and the SDK ships `OpenGL.framework/Headers` (CGL, `gl3.h`). The headers mark the API deprecated with the message "Define GL_SILENCE_DEPRECATION to silence these warnings" (`OpenGLAvailability.h`). This is a warning only.
- My probe (`glprobe/probe.m`, compiled with `clang -fobjc-arc ... -framework Cocoa -framework OpenGL`) created an `NSOpenGLContext` with `NSOpenGLProfileVersion3_2Core` and no window. It printed:
  - `VERSION 4.1 Metal - 91.7`
  - `RENDERER Apple M4 Pro`
  - `GLSL 4.10`
  - `FBO status 0x8cd5` (framebuffer complete)
  - a read-back pixel of `255 0 0 255` after a clear to red.

  So OpenGL 4.1 core works on macOS 27.2, runs on top of Metal, and renders offscreen into an FBO.
- Apple's macOS 27 release notes (https://developer.apple.com/documentation/macos-release-notes/macos-27-release-notes) contain no entry on OpenGL, OpenCL, CGL or NSOpenGL. I grepped the full text, and the same grep finds "Rosetta" at lines 613-628. The notes say Intel-based software will stop running in macOS 28, which concerns binary architecture, not OpenGL.
- Apple has made no announcement of OpenGL removal. The only statement I found is a forum answer, from a user rather than an Apple employee, saying no removal was announced (https://developer.apple.com/forums/thread/796543). Treat this as weak evidence.

**Verdict:** a deprecation warning only, not a blocker. ADR-0011's condition for reopening Metal ("only if macOS forces it") is not met. Keep the GL code behind one small renderer seam (`imgui_impl_opengl3`), because Dear ImGui also ships `imgui_impl_metal` and `imgui_impl_metal4` in `imgui/backends/`. Switching later would not touch UI code.

Two cautions that are not blockers:

- Intel x86_64 binaries stop running in macOS 28. Build release binaries universal (`arm64;x86_64`) for now.
- Apple could remove OpenGL in a future release without notice. The seam above is the mitigation.

The counter-example in prior art is `free-audio/clap-imgui-support` (commit `bf84437d90e022a9e857d9e11876225e4deb1004`, 2026-08-18, MIT). It uses Metal on macOS and DirectX 12 on Windows and has no Linux path, so it cannot serve a Linux-first project (`README.md`: "MacOS with Metal, Windows with DirectX 12").

### 1.3 Prior art that proves the combination

- **DPF** (commit `4238e1c7f0351bbe488d79f0899c540543ac7583`) vendors pugl in `dgl/src/pugl-upstream` and builds CLAP, VST3, VST2, LV2 UIs on it with OpenGL. `DISTRHO/DPF-Widgets`, `opengl/DearImGui.cpp` (commit `730da6397904da66d99667c1cb30fc77fc3d794a`) is a working pugl-to-ImGui bridge:
  - it calls `io.AddKeyEvent`, `AddInputCharacter`, `AddMouseButtonEvent`, `AddMousePosEvent` and `AddMouseWheelEvent`;
  - it renders with `ImGui_ImplOpenGL3_NewFrame` and `RenderDrawData`.

  `DISTRHO/dear-plugins` (commit `3d43b4935e051a7abd72d1a449789d2b8e98cc9f`) ships the ImGui demo as a plugin.
- **schwaaa/clap-imgui** (commit `d614a6b85738d03a2f6e0f3d38ab3c8e0211e186`, 2022, unmaintained) is a CLAP plus ImGui example with the GUI, params and timer extensions only. Its README warns that on Linux the UI does not appear if the host lacks `clap.timer-support`.
- **free-audio/clap-imgui-support** is the Metal and DirectX 12 example above. Its macOS file drives drawing from a `CFRunLoopTimer`.

I found no existing project that uses pugl, OpenGL 3, ImGui and CLAP together on all three platforms. The pieces are proven separately, so the shell wave must include a spike that loads in a real host on each OS (**unverified until then**).

### 1.4 Recipe

**Per-instance objects.** Each plugin instance owns its own `PuglWorld` (type `PUGL_MODULE`), `PuglView`, `ImGuiContext` and node editor context. pugl's README says it uses "Explicit context and no static data, so that several instances can be used within a single program". Never share an ImGui atlas or GL objects between instances. On every entry from the host (timer, event, destroy) call `ImGui::SetCurrentContext(ctx)` and `ed::SetCurrentEditor(editor)` first, because both libraries use a global "current" pointer.

**GUI lifecycle (CLAP `gui` extension, `clap/ext/gui.h`).**

- `is_api_supported`: answer yes for `cocoa`, `win32` and `x11` (floating windows: no).
- `create`: make the world and view. Set `PUGL_CONTEXT_VERSION_MAJOR=3`, `MINOR=2`, `PUGL_CONTEXT_PROFILE=PUGL_OPENGL_CORE_PROFILE`, `PUGL_DOUBLE_BUFFER=1`, `PUGL_RESIZABLE`, and **`PUGL_SWAP_INTERVAL=0`**. (pugl defaults to 1 on macOS via `ensureHint` in `mac_gl.m`; a vsync-blocking swap on the host's main thread stalls it, especially with several instances.) On macOS pugl maps major 3 to a 3.2 core profile (`NSOpenGLProfileVersion3_2Core`), which on this Mac gave a 4.1 context.
- `set_parent`: call `puglSetParent(view, parent)` and then `puglRealize`. Parent must be set before realize and reparenting is not supported (`pugl.h`). The `clap_window_t` holds an `NSView*`, `HWND` or X11 `Window`.
- `show`: `puglShow`. `hide`: `puglHide`. `destroy`: call `puglEnterContext`, then `ImGui_ImplOpenGL3_Shutdown`, `puglLeaveContext`, then free the view and world.
- `get_size` and `set_size`: use logical size. CLAP says `cocoa` and (per the header comment) uses logical size and the host must not call `set_scale` on it. On `win32` and `x11` the host may call `set_scale` (1.0 = 100%): store it and use it as the DPI scale.
- Report resize with `host->gui->request_resize`.

**Redraw and timers.**

- `pugl/doc/event-loop.rst`: "Modules or plugins should call it [`puglUpdate`] in a callback driven by the host, with a `timeout` of 0".
- Register a 16 ms timer through the host `clap.timer-support` extension. In `on_timer`: `puglUpdate(world, 0)`, then `puglPostRedisplay(view)` only if ImGui has something to show (input arrived, an animation or meter is active, `io.WantCaptureMouse` interaction). Drawing happens in the `PUGL_EXPOSE` event handler. pugl makes the GL context current for that event and swaps buffers when it ends.
- On Linux (X11) all events are dispatched only inside `puglUpdate`, so the timer is mandatory. Require `clap.timer-support` there. If a host lacks it, fall back to `clap.posix-fd-support` on the X connection (`puglGetNativeWorld`). The fallback is **unverified**.
- On macOS pugl uses `NSTimer` and `setNeedsDisplay` itself (`mac.m`), so the host's run loop drives it. Posting a redisplay does not wake a blocked `puglUpdate`, which does not matter here because we call it with timeout 0.
- On macOS and Windows the event loop stalls during a live window resize. pugl sends `PUGL_LOOP_ENTER` and `PUGL_LOOP_LEAVE`. Start a pugl timer on enter, post redisplays from it, and stop it on leave, as the doc describes.
- Use `puglEnterContext` and `puglLeaveContext` only outside expose (loading textures, shutdown). The header says never to draw with them.

**Input to ImGui.** Write `pmo_imgui_pugl.cpp` modelled on DPF-Widgets' `DearImGui.cpp`:

- pugl events map to `AddMousePosEvent`, `AddMouseButtonEvent`, `AddMouseWheelEvent`, `AddKeyEvent` (translate pugl keys to `ImGuiKey_*`, and modifiers to `ImGuiMod_*`), `AddInputCharactersUTF8` (pugl's text event), and `AddFocusEvent` on focus in and out.
- Set `io.DeltaTime` from a monotonic clock each frame, and `io.IniFilename = nullptr` (state lives in the Patch JSON, ADR-0011).
- Clipboard: `puglSetClipboard` and `puglGetClipboard` bridge to `io.GetPlatformIO().Platform_SetClipboardTextFn` (the 1.92 field names are an inference from the headers, check when implementing).
- Request the `ImGuiBackendFlags_RendererHasTextures` flag. `imgui_impl_opengl3` sets it itself.

**Keyboard focus (hard part, partly unverified).**

- pugl X11 uses `XSetInputFocus` when asked to grab focus (`x11.c` line 1664) and does not implement XEmbed. pugl macOS calls `makeFirstResponder` on its wrapper view (`mac.m` lines 1615-1814).
- Many DAWs intercept keys before an embedded view sees them. Policy: call `puglGrabFocus` when the user clicks into a text field, and release it when `io.WantTextInput` goes false, so Patch Bay typing works but the host keeps its shortcuts the rest of the time. How each host behaves needs real-host tests with Bitwig, Reaper and a Linux CLAP host: **unverified**.
- The Dear ImGui backend flag `io.WantCaptureKeyboard` tells you whether ImGui consumed a key. Only forward that decision to the host if the host supports it, which CLAP `gui` does not.

**Scaling.** With ImGui 1.92 fonts are dynamic, so scale instead of rebuilding the atlas:

- Retina or HiDPI: set `io.DisplaySize` to the logical window size and `io.DisplayFramebufferScale` to the pugl scale factor (`puglGetScaleFactor`). pugl on macOS enables best-resolution GL (`mac_gl.m` line 89).
- UI zoom and `set_scale`: set `ImGui::GetStyle().FontScaleDpi` (`imgui.h`, "Additional global scale factor from viewport/monitor contents scale") and scale layout metrics ourselves.
- Do not call `set_scale` handling on `cocoa`.

**Several instances (traps).**

- *Objective-C class collisions on macOS.* pugl defines fixed class names (`PuglWrapperView`, `PuglWindow`, `PuglOpenGLView`, `PuglApplicationDelegate`, `PuglWindowDelegate`). If two different plugins embed pugl and load into one host, the runtime can pick one class for both. DPF renames them with a macro that includes a compile timestamp (`DPF/dgl/src/pugl.mm` lines 156-162). Do the same: add `-DPuglWrapperView=PMO_<build id>_PuglWrapperView` and so on for all five names on the pugl `.m` files.
- *Windows class names.* `PUGL_CLASS_NAME` sets the Win32 window class (`win.c` lines 463 and 1784). Set it to a name unique to the plugin (for example `PMOrchestra` plus the module's address), because pugl unregisters the class when the world is freed.
- *Symbol visibility.* Build everything we vendor (pugl, ImGui, node editor) with `-fvisibility=hidden` (and `CXX_VISIBILITY_PRESET hidden`), so ImGui in one plugin does not interpose on ImGui in another. Export only `clap_entry`.
- *GL contexts.* Each pugl view has its own context. `ImGui_ImplOpenGL3_*` keeps its state in the ImGui context, so per-instance init and shutdown inside the right GL context is enough.

## 2. imgui-node-editor with the current Dear ImGui

Evidence:

- Repo `thedmd/imgui-node-editor`, MIT (`LICENSE`). `master` HEAD is `1e0e494f1a86885eb332ca518543108ccd88d13e` (2026-10-14), which is the tag **v0.9.4**. The repository's last push was 2026-10-26, and `develop` has later commits (2026-10-21) toward 0.10.
- The v0.9.4 release notes (https://github.com/thedmd/imgui-node-editor/releases/tag/v0.9.4) say it "builds with every Dear ImGui from 1.80 to 1.93 WIP", including the docking branch, and name `IMGUI_DISABLE_OBSOLETE_FUNCTIONS` builds from 1.89. It adds a headless test suite in `tests/` and a CI job.
- The CI workflow `.github/workflows/build.yml` runs its tests against these Dear ImGui tags: v1.80 up to v1.92.9b, plus `v1.92.9b-docking`, and strict builds for v1.89 and v1.92.9b. The latest `master` run (commit `1e0e494f`, 2026-10-14) concluded **success** (`gh run list`).
- The source has guards for ImGui 1.92 internals, for example `IMGUI_VERSION_NUM >= 19298` in `imgui_node_editor.cpp` and `< 19268` in `imgui_extra_math.h`.
- Dear ImGui v1.93.0 and v1.93.1 exist, but the CI matrix names no 1.93 release (only "1.93 WIP" in the notes). This is why I pin **v1.92.9b**, the newest release that appears in the node editor's matrix. Moving to v1.93.1 is a later, separately tested step.
- Maintenance state: active but single-maintainer. 0.9.x is the stable line, 0.10 needs ImGui 1.89 or newer and changes the API (release notes). The README previously stated a floor of 1.72 and now says 1.80. Open items to know:
  - issue #323 "Docking" is open;
  - the notes list a known issue: Ctrl+C, V, X, D and Space typed into a text field inside a Module box also trigger the editor's shortcuts (fixed in 0.10). **Mitigation:** call `ed::EnableShortcuts(false)` (`imgui_node_editor.h` line 398) while `io.WantTextInput` is true.
- How to bring it in: vendor only `imgui_node_editor.cpp`, `imgui_node_editor_api.cpp`, `imgui_canvas.cpp`, `crude_json.cpp` and their headers and `.inl` files. Its own `examples/` fetch a fork of ImGui (`thedmd/imgui`, `feature/layout-external`); do not copy that, we use upstream ImGui. It compiles as C++14 and works with our C++20.
- I did not compile it (ticket rule). The evidence is the maintainer's CI result and the version guards above, not a build of my own. The first implementation ticket must include a smoke build.

Pin: **v0.9.4 / `1e0e494f1a86885eb332ca518543108ccd88d13e` with Dear ImGui v1.92.9b.**

Fallbacks, in order:

1. Same node editor with Dear ImGui v1.91.5 (also in the CI matrix), if 1.92's dynamic fonts cause trouble.
2. node editor `develop` (0.10 line, needs ImGui 1.89+, API changes). Do not use unless a bug forces it.
3. `Nelarius/imnodes`, MIT, pushed 2026-10-17 (`gh api`). Smaller feature set. It would mean rewriting the Patch Bay code against another API, so keep all node editor calls behind a thin `patchbay_canvas` interface from day one.

## 3. Rendering and driving Dear ImGui without a human

### 3.1 Recommended screenshot path (CPU rasterizer)

- Build a small `tools/ui_shot` library: an `ImGuiContext` with no platform backend, and a software renderer for `ImDrawData`, saved with `stb_image_write` (`stbi_write_png`).
- Setup per run: `io.DisplaySize = {W, H}`, `io.DeltaTime = 1/60` fixed, `io.IniFilename = nullptr`, `io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures`. Use the built-in default font (stb_truetype), not FreeType, so glyphs are the same everywhere.
- Renderer: for each `ImDrawList`, for each `ImDrawCmd`: clip to `ClipRect`, rasterize triangles from `VtxBuffer` and `IdxBuffer` with vertex colour times texture sample, using blend `SRC_ALPHA, ONE_MINUS_SRC_ALPHA` as the GL backend does. Handle the 1.92 texture protocol from `imgui/docs/BACKENDS.md` (lines 226-230): for every `ImTextureData` in `draw_data->Textures` whose `Status` is not OK, copy pixels (`WantCreate` and `WantUpdates`) and set the status to OK. Axis-aligned UI quads sample at 1:1, so nearest-neighbour sampling is enough.
- Compile that file with `-ffp-contract=off` and compare against golden PNGs with a small per-channel tolerance (suggest 2 of 255), so arm64 and x86_64 agree. The tolerance value is a suggestion, **unverified**.
- Why not an existing renderer: `emilk/imgui_software_renderer` was last pushed 2022-12-07 and has no licence file (`gh api`), and it predates the 1.92 texture protocol. Dear ImGui's own `imgui_impl_null` renders nothing (`imgui_impl_null.h`).
- Why not the GL backend headless as the primary path:
  - macOS works (my probe renders into an FBO with no window);
  - Linux needs Mesa llvmpipe through EGL surfaceless or Xvfb, **unverified**;
  - Windows runners expose only the Microsoft GL 1.1 software driver, which cannot run a 3.2 core context, so it would need a Mesa download. This GL-version limit of the Windows runners is from general knowledge, **unverified**.
- Keep a second, optional path for parity: render the same frame through `imgui_impl_opengl3` into an FBO using a hidden pugl view on macOS (and Xvfb plus llvmpipe on Linux), and compare it with the CPU image. This catches shell bugs (scissor, DPI scale) that the CPU path cannot. Do it in a later ticket, not wave 1.

### 3.2 Driving the UI without a human

Inject events through ImGui's own queue before each frame, which is exactly what the pugl backend does:

- `io.AddMousePosEvent(x, y)`, `AddMouseButtonEvent(0, true/false)`, `AddMouseWheelEvent`, `AddKeyEvent`, `AddInputCharactersUTF8`.
- By default ImGui spreads queued input over several frames (`ConfigInputTrickleEventQueue`), so after each action run 2 to 3 frames before reading state or taking a screenshot. Name this as a helper, `ui.settle()`.
- Finding where to click: the UI code (compiled with `PMO_UI_TESTING`) records the screen rectangle of key widgets by name with `ImGui::GetItemRectMin()` and `GetItemRectMax()` into a map. Tests read it to click a slider, a Module box or an Inlet. For Patch Bay Modules use the editor's own query functions (`ed::GetNodePosition`, `ed::CanvasToScreen`; verify names against the pinned header when implementing).
- Tests assert on the model (for example, "a Cable exists from Outlet A to Inlet B") and also write a PNG to `evidence/<ticket-number>/` for the auditor. The ticket example "screenshot of the Patch Bay shows 3 Modules and 2 Cables" is then checked twice: by model state and by image.
- The same event path serves as the end-to-end smoke test of the real shell on Linux under `xvfb-run` with `xdotool` or `puglSendEvent`. **Unverified**, later ticket.

### 3.3 Dear ImGui Test Engine: licence check

- Repo `ocornut/imgui_test_engine`, commit `fbc87a2541e4e076689b275242fb8646d0a0e741` (2026-12-11), tag `v1.93.1` exists. Licence file: `imgui_test_engine/imgui_test_engine/LICENSE.txt`, "Dear ImGui Test Engine License (v1.04)", licensor DISCO HELLO.
- Article 1.1 grants a free licence if you meet any of: natural person, not-for-profit, education, "using this Software to create Derivative Software released publicly and under an Open Source license, as defined by the Open Source Initiative", or turnover under 2 million USD. This project would qualify as a public, OSI-licensed release.
- But it is **not an OSI or FSF-approved licence**: it is a custom proprietary licence whose free tier depends on who you are, and it requires its notice in all copies. GPL-3.0 section 10 forbids adding further restrictions to what we distribute. Whether linking it into a GPL binary is permitted is a legal question I cannot settle (not legal advice). The ticket requires a licence compatible with GPL-3.0-or-later, and this one is not clearly so.
- **Decision:** do not vendor it and do not link it into anything we distribute. Event injection (3.2) gives the agents what they need. If the owner later wants its higher-level scripting, it could be used only in a separate, never-distributed developer test tool, after a deliberate decision recorded in an ADR.

## 4. One CMake target set for CLAP, VST3, AU and standalone

Use clap-wrapper v0.18.0 (`c3a2531a5e66572b4246fc64271e2103d0de37bb`, MIT, last push 2026-12-10, CI green on `main`). Its "clap-first" helper `make_clapfirst_plugins()` (`cmake/make_clapfirst.cmake`) works from two things we provide:

1. `pmo_shell_impl`, a static library exporting `clap_init`, `clap_deinit` and `clap_get_factory` (all our shell and `core/` code lives here);
2. one small `.cpp` (`pmo_clap_entry.cpp`) defining the exported `clap_entry` struct. The example is `tests/clap-first-example/distortion_clap_entry.cpp`.

Skeleton, modelled on `tests/clap-first-example/CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(pm_orchestra VERSION 0.1.0 LANGUAGES C CXX)       # add OBJC OBJCXX on APPLE
set(CMAKE_CXX_STANDARD 20)                                # wrapper defaults to 17
set(CLAP_WRAPPER_CXX_STANDARD 20 CACHE STRING "")
set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES ON CACHE BOOL "")  # wrapper pins VST3 SDK, AudioUnitSDK, RtAudio, RtMidi, WIL
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "")     # set before project()
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")   # release builds; dev builds may leave unset
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)                     # CMake 4.x rejects old dependency minimums
include(FetchContent)
FetchContent_Declare(clap GIT_REPOSITORY https://github.com/free-audio/clap.git
                     GIT_TAG 195b42a004144fab0b3cf95e9c067187d15365b7)   # 1.2.10
FetchContent_Declare(clap_wrapper GIT_REPOSITORY https://github.com/free-audio/clap-wrapper.git
                     GIT_TAG c3a2531a5e66572b4246fc64271e2103d0de37bb)   # v0.18.0
FetchContent_MakeAvailable(clap clap_wrapper)             # wrapper reuses the existing `clap` target
add_library(pmo_shell_impl STATIC shell/plugin.cpp ...)
target_link_libraries(pmo_shell_impl PUBLIC clap clap-wrapper-extensions pmo_core pmo_ui)
make_clapfirst_plugins(
  TARGET_NAME pm_orchestra  IMPL_TARGET pmo_shell_impl  OUTPUT_NAME "PM Orchestra"
  ENTRY_SOURCE shell/pmo_clap_entry.cpp
  BUNDLE_IDENTIFIER "org.example.pm-orchestra"  BUNDLE_VERSION ${PROJECT_VERSION}
  PLUGIN_FORMATS CLAP VST3 AUV2
  WINDOWS_FOLDER_VST3 ON                                   # Steinberg validator on Windows needs it
  AUV2_MANUFACTURER_NAME "..." AUV2_MANUFACTURER_CODE "...." AUV2_SUBTYPE_CODE "...." AUV2_INSTRUMENT_TYPE "aumu"
  STANDALONE_CONFIGURATIONS standalone "PM Orchestra" "<clap id>"
  ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/pm_orchestra_assets)
```

The macro-style names (`clap-wrapper-extensions`, `TARGET_NAME`, `PLUGIN_FORMATS`, `STANDALONE_CONFIGURATIONS`, `AUV2_*`) are taken from the example and `make_clapfirst.cmake`; the exact `STANDALONE_CONFIGURATIONS` argument form is as in the example's comment. The skeleton itself was not run, so treat it as **unverified** until wave 1 configures it. The wrapper creates `_clap`, `_vst3` and `_all` targets (`TARGET_NAME` postfixes, per the comment in `make_clapfirst.cmake`).

What each format needs:

| Format | Needs | Notes |
|---|---|---|
| CLAP | nothing extra | Our `clap_entry` export. Install to `~/.clap` (Linux), `~/Library/Audio/Plug-Ins/CLAP` (macOS), `%COMMONPROGRAMFILES%\CLAP` (Windows). |
| VST3 | VST3 SDK 3.8 (MIT) | Fetched by the wrapper. macOS and Linux produce a bundle. Windows is a single file by default, but the Steinberg validator on Windows needs the folder form: set `WINDOWS_FOLDER_VST3 ON` (comment in the example CMake). |
| AUv2 (`.component`) | AudioUnitSDK 1.1.0 (Apache-2.0), macOS only | Needs `AUV2_*` manufacturer and subtype codes and an instrument type (`aumu` for a synth). Uses CLAP `cocoa` GUI (`wrapasauv2.cpp`). Should build with Ninja and Command Line Tools (unverified). Apple Silicon requires a valid (ad-hoc) signature: the linker signs the binary, but sign the bundle too (`codesign --force --deep -s -`). **Unverified** here. |
| AUv3 | Xcode generator, full Xcode, signing | **Skip.** The wrapper says AUv3 "requires the Xcode generator", and the owner has no Xcode. The example CMake only adds AUv3 when `CMAKE_GENERATOR STREQUAL "Xcode"`. |
| Standalone | macOS: CoreAudio, CoreMIDI. Windows: WASAPI, WinMM, WIL. Linux: RtAudio, RtMidi, X11 | On Linux install `libasound2-dev` (the wrapper's CI also installs `libjack-jackd2-dev libpipewire-0.3-dev libgtk-3-dev`, from `.github/workflows/pullreq.yml`). ASIO is GPL3-or-proprietary; leave `RTAUDIO_API_ASIO` off. |

Other facts and traps:

- The wrapper sets the static MSVC runtime (`CMAKE_MSVC_RUNTIME_LIBRARY = MultiThreaded`) when you do not define it. Define it yourself before `project()` and use the same setting for every target.
- The wrapper's default macOS deployment target is 10.13 and its default is C++17. Override both as shown.
- CMake 4.x drops compatibility with `cmake_minimum_required` below 3.5. The wrapper's `vst3_validator` target already passes `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`. Set the same variable for the main configure as a precaution.
- The wrapper downloads at configure time through CPM when `CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES=ON`. Set `CPM_SOURCE_CACHE` in CI so it is cached. Offline use: give `VST3_SDK_ROOT`, `AUDIOUNIT_SDK_ROOT` and so on instead.
- CLAP GUI maps to each wrapper: VST3 and AUv2 on macOS give our `set_parent` an `NSView*` (`cocoa`), VST3 on Windows an `HWND`, VST3 on Linux an X11 window through the VST3 run loop. The standalone on Linux hosts our window with its own X11 code (`src/detail/standalone/linux/x11_gui.cpp`). The wrapper supports `clap.timer-support` and `clap.posix-fd-support` (`clap_proxy.cpp`, `wrapasvst3.cpp`).
- Pitfall for macOS bundles: the wrapper picks `cocoa` GUI for AUv2 and VST3, so the Objective-C class renaming described in section 1 (several instances) matters most there, since DAWs load many plugins in one process.

## 5. Validators on each OS

**CLAP: `clap-validator` 0.4.1** (MIT, `Cargo.toml` `license = "MIT"`; repo commit `1ca4c22f3214089d8c422a8df096d977adfe7ce7` is later than the 0.4.1 tag). Release assets at https://github.com/free-audio/clap-validator/releases/tag/0.4.1, with SHA-256 from the GitHub API:

| OS | Asset | SHA-256 |
|---|---|---|
| macOS arm64 | `clap-validator-0.4.1-127-g152b982-macos-15-aarch64.zip` | `719a0248ea431718bb7c92c8a0b9a78afa0bb23d692cf452e80973fe8b89282d` |
| macOS universal | `clap-validator-0.4.1-127-g152b982-macos-universal.zip` | `bbec8cd7d18274e549d5d8c12ece3cec54be966129388dd2e742b9957f2ba9f1` |
| Linux | `clap-validator-0.4.1-127-g152b982-ubuntu-22.04.zip` | `49edadcfb407ea0dd946ce418300e853fbd2660fa4b0d00e4f19ff8eef24ad90` |
| Windows | `clap-validator-0.4.1-127-g152b982-windows.zip` | `d935c3af0a45c3911ea2e900f4aa5d6709dac82bb485f0c4ce28648ab2cd0c10` |

- Fetch with `gh release download 0.4.1 --repo free-audio/clap-validator --pattern '<asset>'` or `curl -L`, verify with `shasum -a 256`, and unzip into `tools/bin/` (git-ignored). **No cargo needed.** Building from source would need Rust 1.95 or newer (`rust-version = "1.95.0"`), which we avoid.
- macOS: the binaries are unsigned. The README says to remove the quarantine bit if Gatekeeper complains. A download through `gh` or `curl` is not quarantined (my understanding, **unverified**); otherwise `xattr -d com.apple.quarantine clap-validator`.
- Run: `clap-validator validate path/to/PM\ Orchestra.clap` (add `--only-failed` for terse output). It runs each test in its own process, so a crash counts as a failure. It also offers `clap-validator fuzz`, marked experimental.
- I found no GUI tests in its test sources (`src/tests/`), so no display should be needed in CI. **Unverified.**
- The version header: 0.4.1 uses CLAP 1.2.10 (`CHANGELOG.md`, Unreleased), which matches our pin.

**VST3: Steinberg `validator`.** Build with clap-wrapper's own target: `cmake --build build --target vst3_validator` (defined in `cmake/base_sdks.cmake` lines 191-213). It configures a separate Ninja build of the SDK in `build/validator-build` (hosting samples and VSTGUI off) and produces `validator-build/bin/Debug/validator` on Linux and macOS, `bin/validator` on Windows (paths from the wrapper's CI). Run `validator "<path>.vst3"`. The wrapper's CI runs this on Linux, macOS and Windows.

**AU: `auval`.** Ships with macOS (`/usr/bin/auval`). The wrapper's CI does:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/Components/
cp -R "<name>.component" ~/Library/Audio/Plug-Ins/Components/
killall -9 AudioComponentRegistrar || true
auval -strict -v aumu <subtype> <manufacturer>
```

(The CI uses type `aufx` for its effect; ours is `aumu`.) `~/Library/Audio/Plug-Ins/Components` already exists on this Mac.

**Optional second opinion: pluginval.** Tracktion `pluginval` v1.0.4 (2024-12-04, GPL-3.0, release zips for Linux, macOS and Windows) validates VST3 and AU. Its docs list `--strictness-level` and `--skip-gui-tests` (for headless CI) in the v2 documentation. Whether `--skip-gui-tests` exists in v1.0.4 is **unverified**. It does not validate CLAP in v1.0.4 (README lists VST/AU/VST3 only). Not required.

## 6. GitHub Actions matrix and cost for a private repo

### Runner labels (from https://docs.github.com/en/actions/reference/runners/github-hosted-runners)

- Linux: `ubuntu-24.04` (also `ubuntu-latest`), `ubuntu-24.04-arm`; private repos get 2 vCPU and 8 GB.
- Windows: `windows-2025` (also `windows-latest`); private repos get 2 vCPU and 8 GB.
- macOS arm64: `macos-15` and `macos-26` (3 vCPU, 7 GB). `macos-latest` currently points at macOS 26. Intel: `macos-15-intel`, `macos-26-intel`. The page lists these labels as available to private repositories.

### Cost (from https://docs.github.com/en/billing/reference/actions-minute-multipliers and https://docs.github.com/en/billing/concepts/product-billing/github-actions)

- Public repos: standard hosted runners are free.
- Private repos on GitHub Free get **12 USD of included compute per month** (Pro and Team: 18 USD). Rates per minute: Linux 2-core 0.006 USD, Windows 2-core 0.010 USD, macOS 0.062 USD. So the included amount is roughly **2000 Linux minutes, 1200 Windows minutes or 193 macOS minutes** (the page gives dollars; the minute figures are the page's derived approximation). Each job is rounded up to a whole minute, and artifact storage on Free is 500 MB, shared with Packages.
- Therefore a macOS minute costs the same as about 10 Linux minutes, and a Windows minute about 1.7.
- My run-time estimates below are guesses (**unverified**): Linux about 8 minutes cold and 4 with ccache, macOS about 12, Windows about 12.

### Recommended matrix

| Job | Runner | Trigger | Steps | Rough cost per run |
|---|---|---|---|---|
| `linux` | `ubuntu-24.04`, Release (gcc) and Debug with ASan and UBSan (clang) | every push and pull request | `apt-get install` X11 and ALSA dev packages, configure with Ninja, build `pm_orchestra_all`, `ctest`, UI screenshots, clap-validator, `vst3_validator` | about 0.05 USD each (8 min) |
| `macos` | `macos-15` (arm64) | push to `main`, nightly, and pull requests labelled `ci-mac` | build CLAP, VST3, AUv2 and standalone, `ctest`, screenshots, clap-validator, `vst3_validator`, `auval -strict` | about 0.75 USD (12 min) |
| `windows` | `windows-2025`, MSVC | push to `main`, nightly | build CLAP, VST3 (folder form), standalone, `ctest`, clap-validator, `vst3_validator` | about 0.12 USD (12 min) |

Illustration: 60 Linux runs (0.05 USD) plus 20 macOS runs (0.75 USD) plus 20 Windows runs (0.12 USD) per month is about 3 + 15 + 2.4 = 20.4 USD, which is above the 12 USD Free allowance. Without the macOS job it is about 5.4 USD. Options, in order of preference:

1. **Make the repository public.** The project is GPL-3.0-or-later and meant to be open source (ADR-0003). All standard runners then cost nothing, and this removes the budget question completely. The owner decides when.
2. Keep it private and run macOS only nightly and on demand (about 30 runs per month is 22 USD, still over the Free tier, so use about 10 runs per month or a paid plan).
3. Agents run the macOS checks locally on the dev Mac (it is the audit platform per the ticket) and CI macOS covers only `main`.

Practical settings: `concurrency` groups with `cancel-in-progress: true`, `actions/cache` for the CPM cache (`CPM_SOURCE_CACHE`) and ccache, `timeout-minutes` on every job, and upload `evidence/` PNGs and logs as artifacts (keep them small because of the 500 MB storage cap). `cmake` and `ninja` are expected to be on the runners already; assert the version in the first step. This is **unverified** for the runner images, and the wrapper's CI installs Ninja on macOS through `seanmiddleditch/gha-setup-ninja`, which suggests it may be missing there.

## 7. Tools the owner must install on the Mac

Current state, checked on this machine: git, gh, python3, node, Apple clang 21, `/usr/bin/auval`, the macOS 27.2 SDK with OpenGL, and `MacOSX26.5.sdk` all exist. `xcodebuild` reports that Xcode is not installed (only Command Line Tools), and cmake, ninja and cargo are missing.

Install exactly:

```sh
brew install cmake ninja
```

Homebrew currently offers cmake 4.5.1 and ninja 1.13.2 (`brew info`). That is all that is needed for CLAP, VST3, AUv2, the standalone, the validators (prebuilt `clap-validator`) and the GUI screenshots.

Not needed: Xcode (only for AUv3, which we skip), cargo or Rust (use the prebuilt clap-validator), Mesa, X11 or XQuartz (nothing here uses them on macOS), a separate OpenGL package (the system framework is used).

Tools that agents fetch themselves into a git-ignored folder: `clap-validator` 0.4.1 zip, and optionally pluginval v1.0.4. Neither needs installation.

## 8. Unverified list

- Nothing was built from the clones. Specifically unverified: the CMake skeleton in section 4; imgui-node-editor compiling with ImGui v1.92.9b in our configuration (the maintainer's CI says yes); the vendored pugl CMake file; and the Linux dev package names.
- The whole shell on Linux X11 and Windows (I only ran a macOS GL probe). Keyboard focus in real DAWs, `posix-fd-support` fallback, and XWayland behaviour.
- That pugl's two-instance and ObjC renaming trick works for a build with `-D` renames; it follows DPF's practice but I did not run it.
- That `clap-validator` needs no display, that `--skip-gui-tests` exists in pluginval 1.0.4, and the quarantine behaviour of downloaded binaries.
- Linux llvmpipe or EGL-surfaceless headless GL, and the claim that Windows runners only expose OpenGL 1.1.
- The signing steps for AUv2 on Apple Silicon.
- CI run-time estimates and the preinstalled cmake and ninja versions on runner images.
- Whether Dear ImGui Test Engine's licence is acceptable inside GPL software: left to a legal decision, and not adopted.
- Apple's long-term OpenGL plans: no announcement found, nothing guaranteed.

## 9. Sources

Repositories (shallow clones, commit at time of research):

- pugl, `a008cb5a53f9d89af02f8899ad76cb9d4635869d`: https://gitlab.com/lv2/pugl and https://github.com/lv2/pugl. Files used: `README.md`, `meson.build`, `doc/deployment.rst`, `doc/event-loop.rst`, `include/pugl/pugl.h`, `include/pugl/gl.h`, `src/mac.m`, `src/mac_gl.m`, `src/x11.c`, `src/win.c`, `src/internal.c`, `examples/pugl_embed_gl_demo.c`.
- Dear ImGui, clone at `f81df82ba56d69b58adf881525f1f0ca980c3677` (1.93.2 WIP), pin tag v1.92.9b: https://github.com/ocornut/imgui. Files used: `imgui.h`, `docs/BACKENDS.md`, `backends/imgui_impl_opengl3.cpp`, `backends/imgui_impl_null.h`.
- imgui-node-editor, `1e0e494f1a86885eb332ca518543108ccd88d13e` (v0.9.4): https://github.com/thedmd/imgui-node-editor, release notes https://github.com/thedmd/imgui-node-editor/releases/tag/v0.9.4, `.github/workflows/build.yml`, `imgui_node_editor.h`, `imgui_node_editor.cpp`.
- clap-wrapper, `c3a2531a5e66572b4246fc64271e2103d0de37bb` (v0.18.0): https://github.com/free-audio/clap-wrapper. Files: `CMakeLists.txt`, `README.md`, `cmake/make_clapfirst.cmake`, `cmake/base_sdks.cmake`, `tests/clap-first-example/`, `.github/workflows/pullreq.yml`, `src/clap_proxy.cpp`.
- CLAP, `e0657772aac32bb40ab383d9bc2e342ee77aab6a` (1.2.11 head; pin 1.2.10): https://github.com/free-audio/clap. Files: `include/clap/ext/gui.h`, `include/clap/ext/timer-support.h`.
- clap-validator, `1ca4c22f3214089d8c422a8df096d977adfe7ce7`, release 0.4.1: https://github.com/free-audio/clap-validator, https://github.com/free-audio/clap-validator/releases/tag/0.4.1.
- Dear ImGui Test Engine, `fbc87a2541e4e076689b275242fb8646d0a0e741`: https://github.com/ocornut/imgui_test_engine (`imgui_test_engine/imgui_test_engine/LICENSE.txt`).
- DPF `4238e1c7f0351bbe488d79f0899c540543ac7583`: https://github.com/DISTRHO/DPF. DPF-Widgets `730da6397904da66d99667c1cb30fc77fc3d794a`: https://github.com/DISTRHO/DPF-Widgets. dear-plugins `3d43b4935e051a7abd72d1a449789d2b8e98cc9f`: https://github.com/DISTRHO/dear-plugins.
- clap-imgui-support `bf84437d90e022a9e857d9e11876225e4deb1004`: https://github.com/free-audio/clap-imgui-support. schwaaa/clap-imgui `d614a6b85738d03a2f6e0f3d38ab3c8e0211e186`: https://github.com/schwaaa/clap-imgui.
- pluginval `7d33e91b38e0b55e1e58fcd558e809870473663b` (v1.0.4 is latest stable): https://github.com/Tracktion/pluginval.
- stb `21866938dc8288aec83f31bb02e655a0d3847cd7`: https://github.com/nothings/stb.
- VST3 SDK: https://github.com/steinbergmedia/vst3sdk (tag `v3.8.0_build_66`, MIT `LICENSE.txt`). AudioUnitSDK: https://github.com/apple/AudioUnitSDK.
- imnodes (fallback): https://github.com/Nelarius/imnodes.

Documents and pages:

- macOS 27 release notes: https://developer.apple.com/documentation/macos-release-notes/macos-27-release-notes
- Apple developer forum, OpenGL removal question: https://developer.apple.com/forums/thread/796543
- Eclectic Light, deprecations and removals in macOS 27: https://eclecticlight.co/2026/06/25/deprecations-and-removals-from-golden-gate/
- GitHub-hosted runners: https://docs.github.com/en/actions/reference/runners/github-hosted-runners
- Actions billing, included compute: https://docs.github.com/en/billing/concepts/product-billing/github-actions
- Actions per-minute rates: https://docs.github.com/en/billing/reference/actions-minute-multipliers
- Local evidence: the temporary OpenGL probe source described in section 1, not kept in this repository; SDK headers under `/Library/Developer/CommandLineTools/SDKs/MacOSX27.sdk/System/Library/Frameworks/OpenGL.framework/Headers/`.
