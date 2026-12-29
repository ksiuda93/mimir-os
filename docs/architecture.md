# From sensor to pixels

The BOX-3 adapter owns an LVGL canvas and a single face model. The BSP starts the display and touch controller. LVGL callbacks record press, motion and release. Every 33 ms the timer classifies held touches, samples the radar and advances the model. Both callbacks run on the LVGL task.

The model eases two eye shapes toward target width, height, position, tilt and curvature. It writes one RGB565 frame into 153,600 bytes of PSRAM. LVGL handles panel transfers. The full redraw makes the first implementation easy to inspect. Measure transfer time on hardware before optimizing it.

The simulator passes the same events through a C ABI to the same C++ renderer. It expands RGB565 to RGB888 and scales each channel to approximate the hardware backlight. The preview selector can override the automatic state.

## Automatic transitions

| Event | Response |
| --- | --- |
| Power on | Open eyes for 650 ms, then blink and look around |
| Tap | Smile for 1.35 s and reset the inactivity timer |
| Drag at least 32 px | Lock dominant axis until release. Horizontal strokes trigger Purr. Vertical strokes change brightness by 1% per 2 px. |
| Hold for 700 ms before dragging | Wink until release, minimum 850 ms |
| Present and idle | First spontaneous expression after 18 s, then roughly every 24–50 s |
| No motion, touch or speech for 117.6 s | Begin a 2.4 s yawn |
| Radar high | Refresh the last presence timestamp |
| No activity for 120 s | Show closed eyes at 8% backlight |
| Radar high during sleep or yawning | Show surprise for 650 ms, then return to idle |

Sleep is a visual state. The display, processor and touch input stay on.
GPIO21 is sampled as active high with a pull-up, following the [Espressif SENSOR implementation](https://github.com/espressif/esp-box/blob/aae1b7a6d193d968cf53e42f291a60c4ca1c622c/components/bsp/src/boards/esp32_bsp_sensor.c). An unconnected input should keep the device awake. This prototype assumes the default radar configuration and does not probe the dock over I²C. Validate the signal on a cold boot.

## Roadmap

- [v0.1.0 · It's Alive](https://github.com/ksiuda93/mimir-os/milestone/1) — validate both docks and frame timing.
- v0.2 — gestures, animated expressions and temporary backlight control.
- v0.3 — [local speech detection](audio.md), a short confirmation sound, physical mute and a microphone activity indicator.
- v0.4 — opt-in push-to-talk conversations in Polish via a separate gateway. Keep provider credentials on the server.
- Later — wake word, user-controlled memory, tool integrations and signed OTA updates.
