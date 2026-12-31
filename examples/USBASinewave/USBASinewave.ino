// Sinewave through I2S and USB Audio output at the same time.
// ESP32-S3/P4 core 4.0: USB Mode USB-OTG, CDC On Boot disabled. Boot mode may be reqired to re-flash.
// Teensy 4: USB Type Audio or Serial+MIDI+Audio. See DOCS/USBA.md.
#include "USBA.h"
#include "Osc.h"
#include "Gain.h"

USBA usbAudio;
Osc oscillator;
Gain outputGain(500);
unsigned long pitchTime = 0;

void setup() {
    Serial.begin(115200);
#if defined(__IMXRT1062__)
    setSampleRate(44100);
#else
    setSampleRate(48000);
#endif
    oscillator.sinGen();
    oscillator.setPitch(69);
    usbAudio.setInput(false);
    usbAudio.setOutputFollow(true); // Final mix, after any shared post-processing.
    if (!usbAudio.begin()) Serial.println("USB Audio configuration failed");
    audioStart();
}

void loop() {
    usbAudio.update();
    static unsigned long diagnosticTime = 0;
    if (millis() - diagnosticTime >= 5000) {
        diagnosticTime = millis();
        Serial.print("USB capture active: "); Serial.print(usbAudio.outputActive());
        Serial.print(" underruns: "); Serial.print(usbAudio.getOutputUnderruns());
        Serial.print(" overruns: "); Serial.println(usbAudio.getOutputOverruns());
    }
    if (millis() - pitchTime >= 1000) {
        pitchTime = millis();
        oscillator.setPitch(36 + random(48));
    }
    audioLoop(); // for audio processing on Pico-family boards only
}

void audioUpdate() {
    const int32_t sample = outputGain.next(oscillator.next());
    audioBlockWrite(sample, sample);
}
