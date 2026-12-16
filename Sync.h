/*
 * by Andrew R. Brown 2025
 *
 * Simple audio sync send and receive functionality for M16
 * Use GPIO pins for audio sync clock
 * 3.5mm jack tip is the audio pulse from Korg Volca and Teenage Engineering, and similar.
 * Jack sleeve needs to be grounded to microcontroller
 * For sync input, connect audio pulse signal to an analog GPIO pin
 * For sync output, use a voltage divider or output driver suited to the receiver.
 *  A 10k/5k divider produces approximately 1.1 V from a 3.3 V output.
 * This sync class defaults to 2 PPQN (TE and Korg standard) 
 *  and allows for others such as 4 PPQN (every 16th, used by modular).
 * Bias unused sync inputs low on the board to prevent false clock detection.
 *
 * This file is part of the M16 audio library.
 * M16 is inspired by the 8-bit Mozzi audio library by Tim Barrass 2012
 *
 * M16 is licensed under a Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International License.
 */

#ifndef SYNC_H_
#define SYNC_H_

#include <Arduino.h>
#include <math.h>
#include <stdint.h>

// Poll receivePulse(), pulseOffTime() and pulseOnTime() from one owner,
// ideally every millisecond. Configure input bias for your board before polling.
class Sync {
public:
  Sync() : Sync(17, 48) {}  // sProject board v4
  Sync(int inPin, int outPin) : transmitPin(outPin), receivePin(inPin) {
    pinMode(receivePin, INPUT);
    pinMode(transmitPin, OUTPUT);
    digitalWrite(transmitPin, LOW);
  }

  /** Set the shared input and output pulses per quarter note (1..255). */
  void setPPQN(int val) {
    if (val > 0 && val <= 255 && val != ppqn) {
      ppqn = val;
      clearInputLock();
    }
  }

  int getPPQN() { return ppqn; }

  /** Set the internal output tempo, also used when external sync is lost. */
  void setOutBpm(float bpm) {
    if (isfinite(bpm) && bpm > 0.0f) outBpm = bpm;
  }

  /** Return the effective output BPM. */
  float getOutBpm() {
    return followInput && isLocked() ? getInBpm() : outBpm;
  }

  /** Enable external tempo and phase following for the output clock. */
  void setFollowInput(bool enabled) { followInput = enabled; }

  /** Set output pulse width in milliseconds. Default is 5 ms. */
  void setPulseWidth(unsigned int ms) {
    if (ms > 0) pulseWidthMs = ms;
  }

  /** Set the valid input tempo range. Defaults to 40..300 BPM. */
  void setInputTempoRange(float minBpm, float maxBpm) {
    if (!isfinite(minBpm) || !isfinite(maxBpm) || minBpm <= 0.0f ||
        maxBpm < minBpm) return;
    minimumBpm = minBpm;
    maximumBpm = maxBpm;
    clearInputLock();
  }

  /** Check the output deadline. Start the pulse with startPulse(). */
  bool pulseOnTime(unsigned long currMs) {
    const uint32_t now = currMs;
    if (!haveDeadline) {
      nextOutput = now;
      haveDeadline = true;
    }
    return !pulseOutIsOn && (int32_t)(now - nextOutput) >= 0;
  }

  /** Check whether the output pulse can be ended. */
  bool pulseOffTime(unsigned long currMs) {
    return pulseOutIsOn && (uint32_t)(currMs - lastOutput) >= activePulseWidth;
  }

  /** Start a pulse and advance the deadline without accumulating poll delays. */
  void startPulse() {
    const uint32_t now = millis();
    const uint32_t period = outputPeriodMs();
    if (haveDeadline && (int32_t)(now - nextOutput) >= 0)
      nextOutput += ((now - nextOutput) / period + 1) * period;
    else
      nextOutput = now + period;
    haveDeadline = true;
    haveOutput = pulseOutIsOn = true;
    lastOutput = now;
    activePulseWidth = pulseWidthMs < period ? pulseWidthMs : period - 1;
    digitalWrite(transmitPin, HIGH);
  }

  void endPulse() {
    pulseOutIsOn = false;
    digitalWrite(transmitPin, LOW);
  }

  /** Poll the input. Returns true on every PPQNth accepted pulse after lock. */
  bool receivePulse(unsigned long currMs) {
    const uint32_t now = currMs;
    if (isLocked() && now - lastAccepted > 4.5f * inputPeriod)
      clearInputLock();

    const int sample = analogRead(receivePin);
    const bool low = sample <= threshold / 2;
    if (low) inputArmed = true;
    if (inputArmed && !inputHigh && sample > threshold) {
      inputHigh = true;
      riseTime = now;
      rejectPulse = haveOutput && now - lastOutput <= activePulseWidth + 2;
      return false;
    }
    if (!inputHigh || !low) return false;
    inputHigh = false;
    const uint32_t width = now - riseTime;
    if (rejectPulse || width < 1 || width > 30) return false;

    int beats = acceptInput();
    if (beats == 0) return false;
    if (followInput) steerOutput(now);
    const bool quarterNote = beats >= ppqn - inputPulseCount;
    inputPulseCount = (inputPulseCount + beats) % ppqn;
    return quarterNote;
  }

  /** True while valid input pulses continue to arrive. Updated by receivePulse(). */
  bool isLocked() const { return inputPeriod > 0.0f; }

  /** Return the measured quarter note in milliseconds, or zero without lock. */
  float getInBeatMs() const { return inputPeriod * ppqn; }

  /** Return the measured input BPM, or the internal tempo before lock. */
  float getInBpm() { return isLocked() ? 60000.0f / getInBeatMs() : outBpm; }

  /** Set the ADC rising threshold. The falling threshold is half this value. */
  void setThreshold(int val) {
    if (val >= 0) threshold = val;
  }

private:
  int transmitPin, receivePin;
  int ppqn = 2, threshold = 800, inputPulseCount = 0;
  float outBpm = 120.0f, minimumBpm = 40.0f, maximumBpm = 300.0f;
  float inputPeriod = 0.0f, candidatePeriod = 0.0f;
  uint32_t pulseWidthMs = 5, activePulseWidth = 5;
  uint32_t lastOutput = 0, nextOutput = 0;
  uint32_t riseTime = 0, lastInput = 0, lastAccepted = 0;
  bool pulseOutIsOn = false, haveOutput = false, haveDeadline = false;
  bool inputHigh = false, inputArmed = false, haveInput = false;
  bool rejectPulse = false, followInput = false;

  void clearInputLock() {
    inputPeriod = candidatePeriod = 0.0f;
    inputPulseCount = 0;
    haveInput = false;
  }

  uint32_t outputPeriodMs() {
    const float period = followInput && isLocked()
        ? inputPeriod : 60000.0f / outBpm / ppqn;
    return (uint32_t)(fminf(536870912.0f, fmaxf(2.0f, period)) + 0.5f);
  }

  int acceptInput() {
    const uint32_t gap = riseTime - lastInput;
    const float minimumGap = fmaxf(1.0f, 60000.0f / maximumBpm / ppqn);
    const float maximumGap = fmaxf(minimumGap, 60000.0f / minimumBpm / ppqn);
    const bool validGap = haveInput && gap >= minimumGap - 2 && gap <= maximumGap + 2;
    lastInput = riseTime;
    haveInput = true;

    if (isLocked()) {
      const float periods = (riseTime - lastAccepted) / inputPeriod;
      const int count = (int)(periods + 0.5f);
      // A missed pulse can rejoin the grid without changing the tempo ratio.
      if (gap >= minimumGap * 0.5f && count >= 1 && count <= 4 && fabsf(periods - count) <= 0.30f) {
        const float measured = (float)(riseTime - lastAccepted) / count;
        const float bounded = fminf(maximumGap, fmaxf(minimumGap, measured));
        inputPeriod += (bounded - inputPeriod) * 0.2f;
        lastAccepted = riseTime;
        candidatePeriod = 0.0f;
        return count;
      }
    }
    if (!validGap) {
      candidatePeriod = 0.0f;
    } else if (candidatePeriod > 0.0f && fabsf(gap - candidatePeriod) <= 0.15f * candidatePeriod) {
      inputPeriod = fminf(maximumGap, fmaxf(minimumGap, (candidatePeriod + gap) * 0.5f));
      lastAccepted = riseTime;
      candidatePeriod = 0.0f;
      inputPulseCount = 0;
      return 1;
    } else {
      candidatePeriod = gap;
    }
    return 0;
  }

  void steerOutput(uint32_t now) {
    if (!haveDeadline || (int32_t)(nextOutput - now) <= 0) return;
    const int32_t period = outputPeriodMs();
    // Lag keeps outgoing pulses clear of incoming edges on shared hardware.
    const uint32_t lag = pulseWidthMs + 1 < (uint32_t)period / 2 ? pulseWidthMs + 1 : (uint32_t)period / 2;
    int32_t correction = (int32_t)(lastAccepted + lag - nextOutput) % period;
    if (correction < -period / 2) correction += period;
    else if (correction > period / 2) correction -= period;
    const int32_t maxCorrection = period / 8;
    int32_t step = correction < -maxCorrection ? -maxCorrection :
        correction > maxCorrection ? maxCorrection : correction;
    // Avoid scheduling an outgoing high pulse across the expected input edge.
    int32_t phase = (int32_t)(nextOutput + step - lastAccepted) % period;
    if (phase < -period / 2) phase += period;
    else if (phase > period / 2) phase -= period;
    if (phase <= 0 && phase >= -(int32_t)(activePulseWidth + 2))
      step += (int32_t)lag - phase;
    nextOutput += step;
  }
};

#endif /* SYNC_H_ */
