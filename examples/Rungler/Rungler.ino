// Two triangle oscillators drive a Rungler that changes a sine oscillator's pitch.
// The rungler output is feed back to dynamically update the oscillators frequency.
// ESP32-S3: I2S BCLK 38, WS 39, DOUT 40. Change pins for other ESP32 boards.
// Pico/Pico 2: BCLK 16, WS 17, DOUT 18. Teensy/ESP8266 use M16's fixed pins.
// Requires an external I2S DAC. 

#include "M16.h"
#include "Osc.h"
#include "FX.h"
#include "Gain.h"

WaveTable triangleTable; // Share the waveform; each oscillator has its own phase.
Osc dataOsc, clockOsc, sineOsc;
FX effects;
Gain outputGain(512); // Half volume; 1024 is full level.
const float dataFrequency = 200.0f;
const float clockFrequency = 5.0f;
float dataFeedback = 1.0f; // 0..1 = 0..4 octaves
float clockFeedback = 0.1f; // 0..1 = 0..4 octaves
float dataFrequencies[8], clockFrequencies[8];
uint8_t previousRungler = 255; // The 0xEB starting register has maximum DAC output.

void updateInputFrequencies(uint8_t value) {
    // Recover the exact 0..7 DAC code from the rounded 0..255 output.
    const int level = (value * 7 + 127) / 255;
    dataOsc.setFreq(dataFrequencies[level]);
    clockOsc.setFreq(clockFrequencies[level]);
}

void setup() {
    setSampleRate(48000);
    setIsDualCore(false); // All three oscillators and the Rungler have one owner.
    #if IS_ESP32()
    seti2sPins(38, 39, 40, -1);
    #elif IS_RP2040()
    seti2sPins(16, 17, 18, -1);
    #endif

    triangleTable.triGen();
    dataOsc.setTable(triangleTable);
    clockOsc.setTable(triangleTable);
    // Feeedback mapping: base Hz * 2^(4 * feedback * CV), CV = DAC code / 7.
    // Prepare tables once; edit the feedback amounts above before uploading.
    dataFeedback = constrain(dataFeedback, 0.0f, 1.0f);
    clockFeedback = constrain(clockFeedback, 0.0f, 1.0f);
    for (int level = 0; level < 8; ++level) {
        const float cv = level / 7.0f;
        dataFrequencies[level] = fminf(SAMPLE_RATE * 0.45f, dataFrequency * powf(2.0f, 4.0f * dataFeedback * cv));
        clockFrequencies[level] = fminf(SAMPLE_RATE * 0.45f, clockFrequency * powf(2.0f, 4.0f * clockFeedback * cv));
    }
    effects.resetRungler(0xEB); // Web lab's startup pattern for its default seed 1.
    updateInputFrequencies(previousRungler);
    sineOsc.sinGen();
    sineOsc.setFreq(400);
    audioStart();
}

void loop() {}

void audioUpdate() {
    const uint8_t value = effects.rungler(dataOsc.next(), clockOsc.next());
    if (value != previousRungler) {
        updateInputFrequencies(value); // New settings affect the next audio sample.
        // Linearly map the eight held levels: 0 -> 200 Hz, 255 -> 400 Hz.
        sineOsc.setFreq(200.0f + value * (200.0f / 255.0f));
        previousRungler = value;
    }
    const int32_t sample = outputGain.next(sineOsc.next());
    audioBlockWrite(sample, sample);
}
