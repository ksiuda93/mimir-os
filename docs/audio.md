# Local voice reactions

The BOX-3 opens the ES7210 input and ES8311 output at 16 kHz, stereo, signed 16-bit. A FreeRTOS task mixes the two mic channels to mono, runs ESP-SR low-cost acoustic echo cancellation with the generated speaker samples as reference, and collects the result into 10 ms frames. Noise suppression precedes VAD mode 2. A single atomic integer sends status and loudness to LVGL. No PCM crosses into UI code or gets logged.

The detector requires eight consecutive positive frames above 65 RMS. A gap of 45 negative frames ends the turn. At least 22 positive frames are required for an acknowledgement. These are thresholds after VAD, so detector latency and DMA buffering add to the observed times. One 100 ms swept tone plays with a 500 ms detection guard. AEC effectiveness depends on real speaker delay and room acoustics. A clean self-trigger test alone cannot establish AEC performance.

GPIO1 is sampled as active low. When muted the worker stops reading audio, cancels pending feedback and requests codec mute. On unmute it discards a third of a second of input. Visual sleep leaves detection active. The microphone can wake the display. Switch off the device to stop it completely.

## Physical acceptance checks

1. Cold boot, check the amber dot and verify touch responsiveness during a quiet minute.
2. Speak at arm's length. Check eye movement, a smile and one chirp after a pause. Repeat more quietly and watch the eye height.
3. Try a short tap on the desk, a fan and 30 seconds of silence after a chirp. Note false positives and any repeated tones.
4. Engage mute while speaking. Check for the red slash and no further feedback. Restart muted and check again, then unmute and repeat step 2.
5. After two minutes away, test wake by voice without triggering the radar. Verify the previous brightness returns.
6. If a red X appears, collect the boot log and the board revision. Do not attach private recordings.

Host tests exercise the post-VAD gate, chirp envelope, indicator pixels and simulated loudness. They do not measure analog gain, echo attenuation or speech recognition accuracy.
