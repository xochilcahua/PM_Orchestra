# T2a 200-widget frame check

Fixture: `draw_stress_200` draws 200 dot-ring knobs (size 32 logical px, 20 columns x 10 rows) in a 1344x756 window. The test asserts all 200 named rectangles are inside the window.

Measurement: `bench_200_widgets_ms` in `tests/ui/T2a/test_value_widgets.cpp` creates a clean ImGui context with the T1 fonts and theme, warms up 6 frames, then times 9 single frames of `ImGui::NewFrame` + `draw_stress_200` + `ImGui::Render` and takes the median. This is the CPU UI frame cost; it excludes the test harness software rasterizer and GPU upload.

Result: Release median 0.5417 ms (budget <= 4.0 ms); ASan+UBSan -O1 median 1.5306 ms (budget <= 40.0 ms); Linux x86 pc-check median 1.0231 ms (budget <= 4.0 ms). `frame_200.txt` holds the local Release run.
