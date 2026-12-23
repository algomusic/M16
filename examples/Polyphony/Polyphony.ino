// M16 Example - polyphony
#include "M16.h"
#include "Osc.h"
#include "Env.h"
#include "SVF.h"
#include "FX.h"

WaveTable wavetable; // one wavetable shared by every voice
const int poly = 4; // change polyphony as desired, each MCU type will handle particular amounts
Osc osc[poly]; // an array of oscillators
Env env[poly];
SVF filter[poly];
FX effect1;

const unsigned long noteDelta = 250; // milliseconds between note groups
const int pitchCount = 42;
int scale[] = {0, 2, 4, 7, 9};
uint8_t quantizedPitch[pitchCount];
uint32_t noteTime;

#if IS_CAPABLE()
#if IS_ESP32()
IRAM_ATTR
#endif
void audioPostProcess(int32_t &left, int32_t &right) {
  int32_t outL, outR;
  // audioPostProcess() has one permanent finalizer-core owner.
  effect1.reverbStereoInterp(left, right, outL, outR);
  left = outL;
  right = outR;
}
#endif

void setup() {
  Serial.begin(115200);
  // tone
  wavetable.sawGen(); // allocate and fill the shared wavetable
  for (int i=0; i<poly; i++) {
    osc[i].setTable(wavetable); // use the same wavetable for each osc to save memory
    osc[i].setPitch(60);
    env[i].setAttack(30);
    env[i].setUpdateInterval(1.0f, i * (1.0f / poly)); // spread out envelope updates
    filter[i].setRes(0);
    filter[i].setFreq(3000);
  }
  // reverb setup
  #if IS_CAPABLE() //ESP8266 can't manage reverb as well
    effect1.setReverbSize(4); // quality, decay and memory >= 1
    effect1.setReverbLength(0.6); // 0-1 feedback level
    effect1.setReverbMix(0.5); // 0-1 balance between dry and wet signals
    effect1.initReverbSafe();
  #endif
  #if IS_CAPABLE()
    // Run reverb after M16 combines the per-core voice partitions.
    setAudioPostProcessCallback(audioPostProcess);
  #endif
  // seti2sPins(38,39,40,41);
  // useInternalDAC(); // enable internal DAC output, call before audioStart()
  #if IS_CAPABLE()
    setIsDualCore(true);  // ESP32 and RP2040 partition independent voices.
  #else
    setIsDualCore(false);
  #endif
  // Precompute the scale choices to keep note generation brief.
  for (int i = 0; i < pitchCount; i++) {
    quantizedPitch[i] = pitchQuantize(i + 36, scale, 0, sizeof(scale) / sizeof(scale[0]));
  }
  #if IS_ESP32()
    // The Core 1 audio producer can otherwise starve the low-priority
    // Arduino loop at high polyphony. Give this brief, periodic control
    // task priority over the renderer, and block it between note groups.
    if (ESP.getChipCores() > 1 && xPortGetCoreID() == 1)
      vTaskPrioritySet(NULL, configMAX_PRIORITIES - 1);
  #endif
  noteTime = millis();
  audioStart();
}

void loop() {
  #if IS_RP2040()
    audioLoop(); // Pico worker service; a harmless no-op on Pico 2's auto worker.
  #endif

  const uint32_t elapsed = (uint32_t)millis() - noteTime;
  if (elapsed < noteDelta) {
    #if IS_ESP32()
      delay(noteDelta - elapsed); // Sleep until the next beat; audio runs meanwhile.
    #endif
    return;
  }

  // Keep the original rhythmic grid even if a beat was missed.
  // Generate just one group on a late wake, rather than a burst of old notes.
  noteTime += (elapsed / noteDelta) * noteDelta;
  for (int i = 0; i < poly; i++) {
    if (random(10) < 5) {
      int pitch = quantizedPitch[random(pitchCount)];
      osc[i].setPitch(pitch);
      filter[i].setFreq(min(3000.0f, mtof(pitch + 24)));
      env[i].start();
    }
  }
}

// Note: use audioPartitionOffset/Stride/audioBlockWrite whenever audioUpdate()
// loops over arrays of per-voice stateful objects (Osc[], SVF[], Env[], etc.).
// Both cores run the full loop otherwise, advancing every voice state twice per
// sample — causing doubled frequency and filter corruption.
// On dual-core ESP32 and Pico-family partitioned block mode, both cores render.
// audioPartitionOffset() / audioPartitionStride() split the voice array so
// Core 0 owns even voices (0, 2, …) and Core 1 owns odd voices (1, 3, …),
// preventing both cores from advancing the same filter/oscillator state.
// Each core submits its partial mix through audioBlockWrite(). M16
// combines both partitions and then invokes audioPostProcess() on the full mix,
// so every voice feeds the shared reverb.
// Core 1 safely renders both partitions when the Core-0 worker misses a job.
#if IS_ESP32()
IRAM_ATTR
#endif
void audioUpdate() {
  int32_t mix = 0;
  const int offset = audioPartitionOffset();
  const int stride = audioPartitionStride();
  for (int i = offset; i < poly; i += stride) {
    // Envelopes are derived from M16's audio-frame clock, so they must still be
    // evaluated while silent to notice the next attack. Avoid advancing the
    // oscillator or filter until the envelope actually contributes a sample.
    uint16_t envLevel = env[i].getValue();
    if (envLevel == 0) continue;
    // The partition loop gives each oscillator one permanent audio-core owner.
    int32_t voice = filter[i].nextLPF((osc[i].next() * envLevel) >> 16);
    voice = (voice * 3) / 5; // compensate for poly mix
    mix += voice;
  }
  audioBlockWrite(mix, mix);
}
