# Working on MimirOS

- Use English in source, docs and issues. Keep credentials, recordings, local paths and device identifiers out of git.
- Keep the face model independent of ESP-IDF and Tk. Pass elapsed milliseconds and input events explicitly. Use wrap-safe durations.
- Keep LVGL calls on the LVGL task or under the BSP lock. Avoid heap allocations and blocking work in frame callbacks.
- Run `make test` before submitting changes. Check the ESP32-S3 build for firmware changes. Exercise display, touch and radar on hardware before marking a release ready.
- Update the simulator and transition tests with every new expression. Distinguish preview modes from implemented device behavior.
