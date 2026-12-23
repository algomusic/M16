// M16 Audio Sync example. Use a board-appropriate analog input and a
// Sync Out driver suited to the receiving device. Bias Sync In low when idle.
#include "M16.h"
#include "Sync.h"
#include "Osc.h"
#include "Env.h"

Sync audioSync(17, 48); // Example GPIOs. For sProject v4 use 17 and 48.
Osc aOsc1;
Env ampEnv;

void playNote() {
  int pitch = random(24) + 58;
  aOsc1.setPitch(pitch);
  ampEnv.start();
}

void setup() {
  Serial.begin(115200);
  audioSync.setInputPullDown(); // Optional internal bias for supported ADC pins.
  audioSync.setOutBpm(120);
  audioSync.setPPQN(2);
  audioSync.setPulseWidth(15);
  audioSync.setFollowInput(true);
  aOsc1.sinGen(); // fill the wavetable with a sinewave
  aOsc1.setPitch(69);
  // seti2sPins(38, 39, 40, -1); // bck, ws, data_out, data_in // change defaults
  // useInternalDAC();
  audioStart();
  Serial.println("Output BPM = " + String(audioSync.getOutBpm()));
}

void loop() {
  static uint32_t lastSyncPoll = 0;
  const uint32_t now = millis();
  if (now - lastSyncPoll < 1) return;
  lastSyncPoll = now;

  if (audioSync.receivePulse(now)) playNote();
  if (audioSync.pulseOffTime(now)) audioSync.endPulse();
  if (audioSync.pulseOnTime(now)) audioSync.startPulse();
}

/* The audioUpdate function is required in all M16 programs
* to specify the audio sample values to be played.
* Always finish with audioBlockWrite()
* Read the envelope per audio sample with getValue() for smooth, click-free slopes.
*/
void audioUpdate() {
  int16_t signal = (aOsc1.next() * ampEnv.getValue())>>16;
  audioBlockWrite(signal, signal);
}
