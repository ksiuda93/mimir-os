# Local voice reactions

The BOX-3 opens the ES7210 input and ES8311 output at 16 kHz, stereo, signed 16-bit. A FreeRTOS task mixes the two mic channels to mono, runs ESP-SR low-cost acoustic echo cancellation with the generated speaker samples as reference, and collects the result into 10 ms frames. Noise suppression precedes VAD mode 2. A single atomic integer sends status and loudness to LVGL. No PCM crosses into UI code or gets logged.

The detector requires eight consecutive positive frames above 65 RMS. A gap of 45 negative frames ends the turn. At least 22 positive frames are required for an acknowledgement. These are thresholds after VAD, so detector latency and DMA buffering add to the observed times. One 200 ms swept tone plays with a 500 ms detection guard. AEC effectiveness depends on real speaker delay and room acoustics. A clean self-trigger test alone cannot establish AEC performance.

GPIO1 is sampled as active low. When muted the worker stops reading audio, cancels pending feedback and disables the amplifier and requests codec mute. On unmute it discards a third of a second of input. Visual sleep leaves detection active. The microphone can wake the display. Switch off the device to stop it completely.

## Physical acceptance checks

1. Cold boot with mute off: expect one 200 ms chirp before VAD is enabled, check the amber dot and verify touch responsiveness during a quiet minute.
2. Speak at arm's length. Check eye movement, a smile and one chirp after a pause. Repeat more quietly and watch the eye height.
3. Try a short tap on the desk, a fan and 30 seconds of silence after a chirp. Note false positives and any repeated tones.
4. Engage mute while speaking. Check for the red slash and no further feedback. Restart muted and check again, then unmute and repeat step 2.
5. After two minutes away, test wake by voice without triggering the radar. Verify the previous brightness returns.
6. If a red X appears, collect the boot log and the board revision. Do not attach private recordings.

Host tests exercise the post-VAD gate, chirp envelope, indicator pixels and simulated loudness. They do not measure analog gain, echo attenuation or speech recognition accuracy.

## USB turn cancellation checks

Only an intentional release after a valid push-to-talk capture submits audio. A lost touch, physical mute, or hold longer than 12 seconds discards the capture and requires a fresh hold. USB exchange deadlines are bounded; reply IDs must match the current turn, so a late reply after timeout or mute must never play.

On a physical BOX-3, test each case with the offline echo gateway before opting into AI:

1. Complete a normal turn and verify the echoed audio plays.
2. Cause touch loss during capture; confirm there is no echo. Start a new hold and verify the next turn works.
3. Engage physical mute during capture, while waiting for the bridge, and during playback. Confirm capture/playback stops, no late reply plays, and a fresh turn works after unmuting.
4. Hold beyond 12 seconds; confirm it is discarded. Release and perform a fresh turn.
5. Start without the gateway, then test unplugging USB during transfer and restarting the gateway after an error. Confirm local touch, radar and voice reactions remain available and a later PTT turn recovers without reboot.

Host tests cover the capture state machine, overlong/short turns, cancellation, reply timeout and ID validation, and recovery with a new turn ID. Physical timing, touch-loss event delivery, mute races, unplug behavior, and late replies on the BOX-3 remain unverified until these checks are recorded. The optional AI path requires separate explicit opt-in; its audio is sent to OpenAI.

## v0.3.1 diagnostic build

The previous hardware boot log initialized both codecs and then reported an IDLE1 task watchdog timeout while the voice task was running. The worker now yields one RTOS tick even if both DMA operations return immediately; the configured CPU frequency is 240 MHz. The louder but tapered 200 ms tone (PCM peak bounded to 10000 of 32767, codec volume 65%) uses the same I2S path at startup and after VAD. Startup playback is skipped when physically muted. The amplifier is explicitly set low during mute and enabled after codec configuration; GPIO46 readback and ES8311 DAC register diagnostics are logged.

Monitor the serial console at 115200 baud. Expected log sequence:

- `PA GPIO46 requested=1 readback=1` — amplifier enable pin is high.
- `ES8311 DAC reg31=... reg32=...` — register reads should have rc=0; mute=0 and volume=65.
- `I2S TX boot self-test tone scheduled` then `I2S TX boot self-test complete` — PCM submitted to the driver, not proof of audible output.
- `VAD speech started`, then `VAD speech ended: ... ack=1` followed by `I2S TX VAD ack complete`.

If the boot tone is audible but the VAD tone is not, inspect the VAD transition logs. If both are silent despite successful TX and PA readback, inspect the codec DAC/amp/speaker signal path on hardware. Check that no watchdog warning returns during at least one minute of speech and silence. No raw microphone samples are logged.
