// Six-mode vibraphone-like instrument: Using Objekt's "Metal Bars 1" template.
// CSV ratios, linear levels and decay scales are reproduced below. A 3000 ms
// base T60 is our choice: the CSV does not specify Objekt's global decay time
// or its decay-scale transfer function. This is a voicing, not an Objekt clone.
//
// ESP32-S3 / sProject: 3.3 V I2S logic, BCLK 38, WS 39, DOUT 40, no input.
// Pico/Pico 2: BCLK 16, WS 17, DOUT 18. Teensy/ESP8266 use fixed M16 pins.
// External I2S DAC required; no PSRAM, codec, controls or extra libraries needed.
// Set board-appropriate pins below for other ESP32 variants.

#include "M16.h"
#include "Modal.h"
#include "Arp.h"
#include "Gain.h"
#include "EMA.h"

constexpr int modeCount = 6;
constexpr int voiceCount = 6; // 1 - ~10 as CPU allows
constexpr int fadeSamples = 128; // Short fade before reusing a ringing voice.
const float modeRatio[modeCount] = {1.0f, 3.0f, 4.0f, 8.53f, 12.0f, 16.02f};
const float modeLevel[modeCount] = {1.0f, 0.5f, 0.95f, 0.7f, 0.2f, 0.5f};
const float decayScale[modeCount] = {0.95f, 0.7f, 0.9f, 0.7f, 0.7f, 0.7f};
const float baseDecayMs = 3000.0f;
const int strikePeak = 12000; // Excitation sample level before the per-note volume.

Gain outputGain(750); // 0 - 1024
int arpPitches[] = {36, 40, 43}; // Initial C-major selection; Arp adds three octave bands.
Arp arp1(arpPitches, 3, 4, ARP_UP_DOWN);
unsigned long chordTime, stepTime, stepDelta;
float malletCutoff = 1.0f; // 0..1: lower is softer, 1 is unfiltered.

// Copies contain coefficients and zero state. Only the audio owner ever touches
// sounding modes. Queue publication is bounded; keep a pending strike on full.
struct Strike {
    Modal modes[modeCount];
    float strikeLevel = 1.0f; // 0..1, chosen once per note.
    float malletCutoff = 1.0f; // Normalized excitation filter cutoff.
};
constexpr int strikeQueueCapacity = 4; // power of 2
Strike strikeStorage[strikeQueueCapacity];
AudioSnapshotQueue strikes(strikeStorage, sizeof(Strike), strikeQueueCapacity);
Strike nextStrike;
Strike receivedStrike; // Construct before audio starts, not on the first callback.
bool strikePending = false;

struct Voice {
    Modal modes[modeCount];
    Strike pending;
    EMA exciterFilter;
    int fadeRemaining = 0;
    bool sounding = false;
};
Voice voices[voiceCount];

void chooseChord() {
    // Select three distinct notes from C major using a partial shuffle.
    // Arp sorts the selection and supplies the three-octave pattern.
    int scale[] = {36, 38, 40, 41, 43, 45, 47};
    for (int i = 0; i < 3; ++i) {
        const int index = i + random(7 - i);
        const int note = scale[index];
        scale[index] = scale[i];
        scale[i] = note;
        arpPitches[i] = note;
    }
    arp1.setValues(arpPitches, 3);
    arp1.start();
    // One mallet character per pitch set: normalized cutoff 0.125..1.0.
    // Lower cutoff spreads the contact and excites fewer high modes (softer).
    malletCutoff = random(64, 1025) / 1024.0f;
    Serial.print("Pitch set (MIDI): ");
    for (int i = 0; i < 3; ++i) {
        if (i > 0) Serial.print(", ");
        Serial.print(arpPitches[i]);
    }
    Serial.print(" | Mallet cutoff: ");
    Serial.print(malletCutoff, 3);
    Serial.println(" (lower = softer, 1 = unfiltered)");
}

void setup() {
    Serial.begin(115200);    
    setSampleRate(48000); // Before preparing Modal coefficients.
    setIsDualCore(false); // One owner for all resonator states.
    #if IS_ESP32()
    seti2sPins(38, 39, 40, -1);
    #elif IS_RP2040()
    seti2sPins(16, 17, 18, -1);
    #endif
    randomSeed(micros());
    chooseChord();
    stepDelta = (unsigned long)arp1.calcStepDelta(110.0f, 2);
    chordTime = millis();
    stepTime = chordTime - stepDelta; // Start immediately.
    audioStart();
    Serial.println("ModalVibes M16 example");
}

void loop() {
    const unsigned long msNow = millis();
    if (msNow - chordTime >= 10000) {
        chordTime = msNow;
        chooseChord();
    }
    if (!strikePending && msNow - stepTime >= stepDelta) {
        stepTime = msNow; // Do not burst through missed notes after a stall.
        const float frequency = mtof(arp1.next());
        nextStrike.strikeLevel = random(6000, 12001) / 12000.0f; // 50–100% per note.
        nextStrike.malletCutoff = malletCutoff;
        for (int mode = 0; mode < modeCount; ++mode) {
            nextStrike.modes[mode].reset();
            nextStrike.modes[mode].setDecay(baseDecayMs * decayScale[mode]);
            nextStrike.modes[mode].setFreq(frequency * modeRatio[mode]);
        }
        strikePending = true;
    }
    if (strikePending && strikes.publish(&nextStrike)) strikePending = false;
}

void audioUpdate() {
    static int nextVoice = 0;
    if (strikes.consumeLatest(&receivedStrike)) {
        voices[nextVoice].pending = receivedStrike;
        voices[nextVoice].fadeRemaining = fadeSamples;
        nextVoice = (nextVoice + 1) % voiceCount;
    }
    int32_t mix = 0;
    for (int voice = 0; voice < voiceCount; ++voice) {
        Voice& current = voices[voice];
        bool strike = false;
        if (current.fadeRemaining == 1) {
            for (int mode = 0; mode < modeCount; ++mode)
                current.modes[mode] = current.pending.modes[mode];
            current.exciterFilter.reset();
            // Convert cutoff only once when starting a note, not every sample.
            current.exciterFilter.setCutoff(current.pending.malletCutoff);
            current.fadeRemaining = 0;
            current.sounding = true;
            strike = true;
        }
        if (!current.sounding) {
            if (current.fadeRemaining > 0) --current.fadeRemaining;
            continue;
        }
        int32_t voiceMix = 0;
        const int32_t strikeSample = current.exciterFilter.nextLPF(
            strike ? (int32_t)(strikePeak * current.pending.strikeLevel) : 0);
        for (int mode = 0; mode < modeCount; ++mode) {
            // Filter the impulse before the bank to simulate mallet softness.
            // Each mode's level scales incoming energy;
            // the resonator supplies its own free decay with no output envelope.
            const int32_t excitation = (int32_t)(strikeSample * modeLevel[mode]);
            voiceMix += current.modes[mode].next(excitation);
        }
        if (current.fadeRemaining > 0) {
            voiceMix = (voiceMix * current.fadeRemaining) / fadeSamples;
            --current.fadeRemaining;
        }
        mix += voiceMix;
    }
    const int32_t sample = clip16(outputGain.next(mix));
    audioBlockWrite(sample, sample);
}
