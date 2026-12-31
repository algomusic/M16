// Computer USB playback -> M16 -> I2S DAC, stereo 16-bit.
// Select M16 as the computer's playback device. See DOCS/USBA.md.
// For ESP32 devices Arduino API should have USB Mode set to USB-OTG and USB CDC On Boot set to Disabled.
// ESP32 device may need to be in Boot mode to reflash. 

#include "USBA.h"
USBA usbAudio;

void setup() {
    Serial.begin(115200);
#if defined(__IMXRT1062__)
    setSampleRate(44100);
#else
    setSampleRate(48000);
#endif
    usbAudio.setOutput(false);
    if (!usbAudio.begin()) Serial.println("USB Audio configuration failed.");
    audioStart();
}

void loop() {
    usbAudio.update();
    audioLoop(); // for audio processing on Pico-family boards only
    static unsigned long diagnosticTime = 0;
    if (millis() - diagnosticTime >= 5000) {
        diagnosticTime = millis();
        Serial.print("USB playback active: "); Serial.print(usbAudio.inputActive());
        Serial.print(" underruns: "); Serial.print(usbAudio.getInputUnderruns());
        Serial.print(" overruns: "); Serial.println(usbAudio.getInputOverruns());
    }
}

void audioUpdate() {
    int32_t left, right;
    usbAudio.next(left, right);
    audioBlockWrite(left, right);
}
