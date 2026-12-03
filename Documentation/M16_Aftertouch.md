# MIDI16 standard aftertouch

Added 13 September 2026. `MIDI16::Aftertouch` is an optional, portable C++11 helper inside `MIDI16.h`. No additional include or template is needed. It stores 16 channel-pressure bytes; the application supplies one polyphonic-pressure byte per voice. Voice allocation and held/released state remain application responsibilities.

All channels are zero-based (0 means MIDI channel1). Channel Pressure (`0xD0`) has pressure in data1. Polyphonic Key Pressure (`0xA0`) has note in data1 and pressure in data2.

```cpp
MIDI16::Aftertouch aftertouch;
uint8_t polyPressure = 0; // One per voice; clear at EVERY new Note On/reuse.

// For each received event, on the control thread:
aftertouch.process(status, ch, d1, d2);
// Then, for each held standard MIDI voice only:
if (aftertouch.updateNote(polyPressure, voiceChannel, voiceNote,
                          status, ch, d1, d2)) {
  float targetGain = aftertouch.gain(voiceChannel, polyPressure); // 1.0–1.3
  // Publish targetGain to the audio owner; smooth it there.
}
```

- `process()` retains Channel Pressure, including messages before Note On. CC121 resets that channel to zero. It returns true when it handles channel pressure/reset.
- `updateNote()` matches channel and (for polyphonic pressure) note. It updates the caller's poly-pressure byte for a matching polyphonic message or resets it on matching CC121. It returns true for matching channel-pressure events too, so the voice can recompute its gain. Call `process()` first.
- `pressure(channel, polyPressure=0)` returns the higher of channel and polyphonic pressure. They do not add together.
- `gain(channel, polyPressure=0, maxBoost=0.3f)` returns `1 + pressure/127 * maxBoost`. Thus pressure0 means unity gain, pressure127 means 1.3 by default. Use a different maximum boost for other projects.
- `reset()` clears all retained channel pressure. Clear application-owned poly-pressure bytes separately when resetting or reusing voices.

At Note On, clear that voice's poly-pressure byte and initialize gain from the retained channel pressure. At Note Off, stop calling `updateNote()` for the voice and preserve its last gain through release. On local/touch takeover restore unity. Do not call the tracker from audio and control concurrently; it is control-owned, not internally synchronized.

## Generic voice-integration guidance

The helper tracks pressure; the application owns voice allocation, note identity,
gain smoothing, display behavior, and audio-target handoff. For each received
event, call `process()`, then update only held voices whose channel/note matches.
Clear each application-owned poly-pressure value when a voice is allocated or
reused. On Note Off, decide whether the release tail keeps its final pressure
gain or returns to the unmodulated level. Reset application-owned poly pressure
when clearing voices or handling a controller reset.

Publish resulting gain targets to the audio owner using an appropriate
cross-context handoff. Smooth the gain in the audio callback and apply it at a
consistent point in the voice signal path. Keep display updates and serial
diagnostics out of the audio callback; throttle them in the control loop if the
application renders pressure feedback on screen.
