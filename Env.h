/*
 * Env.h
 *
 * An envelope class
 *
 * by Andrew R. Brown 2021
 *
 * Based on the Mozzi audio library by Tim Barrass 2012
 *
 * This file is part of the M16 audio library. Include M16.h
 *
 * M16 is licensed under a Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International License.
 */

/*
 * Timing model (added 2026): the envelope is a function of the global audio-frame
 * clock (audioFrameCount() in M16.h), NOT of micros() wall-clock time and NOT
 * of how often next() is called.
 *
 * Why: A per-next()-callcounter only keeps correct time if next() is called 
 * once per audio frame, which can be computationally expensive. The audio-frame c
 * lock advances once per output frame on every platform, so it is smooth at audio rate 
 * AND correctly timed no matter how the envelope is driven.
 *
 * Both next() and getValue() evaluate the envelope at the current frame clock —
 * they are equivalent. The whole pre-release contour (attack/hold/decay/sustain
 * and the deterministic AD/AR releases when sustain == 0) is a pure function of
 * frames-since-start. The audio renderer owns progression and interpolation,
 * and the control task publishes note commands and parameter changes.
 *
 * Durations are stored in milliseconds and converted to samples (using the live
 * SAMPLE_RATE) in start()/startRelease(), so setSampleRate() in setup() is
 * respected.
 * Optional setUpdateInterval() adds a frame-clock-driven interpolation cache.
 * Both full-rate and interpolated evaluation use the same single renderer.
 */

#ifndef ENV_H_
#define ENV_H_

#include <math.h>
#include <stdint.h>

#if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
#include <atomic>
#endif

class Env {

  public:
    /** Constructor. */
    Env() {}

    /** Evaluate the curve every milliseconds and interpolate between levels.
     * Zero (default) keeps full audio-rate evaluation. Call next()/getValue()
     * once per audio frame for smooth output; repeated reads in a frame agree.
     * Fractional ms are supported (e.g. 0.25 ms = 12 samples at 48 kHz).
     * Positive intervals round to the nearest sample, with a one-sample minimum.
     * Sparse reads catch up using the audio clock, without replaying missed ticks.
     * Offset is in milliseconds, wraps within the interval, and staggers work
     * on the shared audio-frame grid. Negative/nonfinite arguments are ignored.
     * Configure after setSampleRate(); start() also refreshes sample conversion.
     * Interpolation adds up to about one interval of contour lag. Choose an
     * interval shorter than the envelope's fastest segment. Modulation through
     * the scaled-value methods is also sampled at this interval.
     *
     * Voice staggering example (put in setup(), before audio starts):
     *   for (int i = 0; i < voiceCount; ++i)
     *       voices[i].env.setUpdateInterval(1.0f, i * (1.0f / voiceCount));
     * Five voices would then use offsets 0, 0.2, 0.4, 0.6 and 0.8 ms.
     * In audioUpdate() each voice still calls env.next() every sample.
     *
     * Call next()/getValue() from one renderer. start()/startRelease() and
     * parameter setters may be called by the control task.
     * Gain application remains separate from envelope evaluation.
     */
    void setUpdateInterval(float milliseconds, float offsetMilliseconds = 0.0f) {
      if (!isfinite(milliseconds) || !isfinite(offsetMilliseconds) ||
          milliseconds < 0.0f || offsetMilliseconds < 0.0f) return;
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      intervalSequence.fetch_add(1, std::memory_order_acq_rel);
      requestedIntervalMs.store(milliseconds, std::memory_order_relaxed);
      requestedOffsetMs.store(offsetMilliseconds, std::memory_order_relaxed);
      intervalSequence.fetch_add(1, std::memory_order_release);
      #else
      updateIntervalMs = milliseconds;
      updateOffsetMs = offsetMilliseconds;
      updateSampleRate = -1;
      configureUpdateFrames();
      updateInitialized = false;
      #endif
    }

    /** Set envAttack time in ms. */
    void setAttack(float val) {
      if (val >= 0) envAttack = val; // ms
    }

    /** Get attack time in ms. */
    float getAttack() {
      return envAttack;
    }

    /** Set attack curvature from linear to quadratic ease-out.
     *  0.0 = linear, 0.5 = gentle ease-out (default), 1.0 = the original
     *  quadratic ease-out. Uses an inexpensive polynomial at audio rate.
     */
    void setAttackCurve(float curve) {
      attackCurve = fmaxf(0.0f, fminf(1.0f, curve));
    }

    /** Return attack curvature in the range 0.0-1.0. */
    float getAttackCurve() {
      return attackCurve;
    }

    /** Set envHold time in ms. */
    void setHold(float val) {
      if (val >= 0) envHold = val;
    }

    /** Set envDecay time in ms.
     * Set to 0 to skip decay phase (useful for AR envelopes with sustain=0)
     */
    void setDecay(float val) {
      if (val >= 0) envDecay = val;
    }

    /** Set the number of times to repeat the decay segment.
    * Useful for clap sounds or guiro scrapes. Applies when sustain == 0.
    */
    void setDecayRepeats(int val) {
      if (val >= 0) {
        decayRepeats = val;
      }
    }

    /** Get decay time in ms. */
    int getDecay() {
      return (int)envDecay;
    }

    /** Set envSustain level as a value from 0.0 - 1.0 */
    void setSustain(float val) {
      if (val >= 0 && val <= 1) {
        envSustain = val;
        sustainLevel = val * MAX_ENV_LEVEL;
      }
    }

    /** Get sustain time, 0.0 to 1.0. */
    float getSustain() {
      return envSustain;
    }

    /** Set releaseState time in ms. */
    void setRelease(float val) {
      if (val >= 0) {
        envRelease = fmaxf(1.0f, val); // ms, min 10ms
      }
    }

    /** Get release time in ms. */
    float getRelease() {
      return envRelease;
    }

    /** Begin the current envelope */
    inline
    void start() {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      PreparedNote note = prepareNote();
      beginEvent();
      publishPreparedNote(note);
      attackScaleQ12Value.store(4096, std::memory_order_relaxed);
      requestedState.store(1, std::memory_order_relaxed);
      eventType.store(EventStart, std::memory_order_relaxed);
      endEvent();
      #else
      if (updateIntervalMs > 0.0f) {
        configureUpdateFrames();
        updateInitialized = false;
      }
      // Snapshot the current level. Normal retriggers attack from here. A hard
      // reset starts from zero; an optional reset transition first glides this
      // level to zero and then begins the zero-based attack.
      uint16_t currentLevel;
      currentLevel = envVal;
      resetStartLevel = currentLevel;
      attackStartLevel = resetOnStart ? 0 : currentLevel;

      // Jittered peak level and release time, mirroring historical behaviour.
      JIT_MAX_ENV_LEVEL = MAX_ENV_LEVEL - (audioRand(MAX_ENV_LEVEL * 0.05));

      // Convert ms durations to samples using the live sample rate.
      const float samplesPerMs = SAMPLE_RATE * 0.001f;
      resetTransitionSamples =
          (resetOnStart && currentLevel > 0) ? resetTransitionMs * samplesPerMs : 0.0f;
      invResetTransitionSamples = (resetTransitionSamples > 0.0f)
          ? (1.0f / resetTransitionSamples) : 0.0f;
      if (resetOnStart && resetTransitionSamples <= 0.0f) {
        envVal = 0;
      }
      attackSamples = envAttack * samplesPerMs;
      invAttackSamples = (attackSamples > 0.0f) ? (1.0f / attackSamples) : 0.0f;
      setAttackScaleQ12(4096);
      holdSamples = envHold * samplesPerMs;
      decaySamples = envDecay * samplesPerMs;
      invDecaySamples = (decaySamples > 0.0f) ? (1.0f / decaySamples) : 0.0f;
      float jitReleaseMs = envRelease + audioRand((int)(envRelease * 0.05f));
      releaseSamples = jitReleaseMs * samplesPerMs;
      invReleaseSamples = (releaseSamples > 0.0f) ? (1.0f / releaseSamples) : 0.0f;

      // Publish a pending start after all note parameters are ready. The first
      // evaluator anchors startFrame to its own audio frame, guaranteeing that
      // the first evaluated attack sample begins at the exact starting level.
      releaseTriggered = false;
      envState = 1; // attack
      startPending = true;
      #endif
    }

    // Lightweight retrigger for audio-rate cycle sources. Timing values are
    // already prepared by start()/retriggerRelease(); this avoids random
    // jitter and millisecond-to-sample conversions in the audio callback.
    inline void triggerFromAudio(uint16_t attackScaleQ12 = 4096) {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      consumeEvents();
      if (updateIntervalFrames > 0) updateInitialized = false;
      if (attackScaleQ12 == 0) attackScaleQ12 = 1;
      const uint16_t currentLevel = envVal.load(std::memory_order_relaxed);
      attackScaleQ12Value.store(attackScaleQ12, std::memory_order_relaxed);
      resetStartLevel = currentLevel;
      attackStartLevel = resetOnStart.load(std::memory_order_relaxed) ? 0 : currentLevel;
      releaseTriggered = false;
      renderState = 1;
      startPending = true;
      envState.store(1, std::memory_order_relaxed);
      #else
      if (updateIntervalFrames > 0) updateInitialized = false;
      if (attackScaleQ12 == 0) attackScaleQ12 = 1;
      uint16_t currentLevel;
      currentLevel = envVal;
      attackScaleQ12Value = attackScaleQ12;
      releaseTriggered = false;
      envState = 1;
      startPending = true;
      resetStartLevel = currentLevel;
      attackStartLevel = resetOnStart ? 0 : currentLevel;
      #endif
    }

    inline void setAttackScaleQ12(uint16_t scale) {
      if (scale == 0) scale = 1;
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      attackScaleQ12Value.store(scale, std::memory_order_relaxed);
      #else
      attackScaleQ12Value = scale;
      #endif
    }

    /** Enable/disable resetting envelope value to 0 on start()
     * Useful for drum sounds where consistent attack transients are important
     * @param enable true to reset to 0, false (default) to allow retrigger from current level
     */
    void setResetOnStart(bool enable) {
      resetOnStart = enable;
    }

    /** Get resetOnStart setting */
    bool getResetOnStart() {
      return resetOnStart;
    }

    /** Set the click-avoidance transition used by resetOnStart.
     * When resetOnStart is true and the envelope is above zero, start() glides
     * from the current level to zero over this duration, then begins attack.
     * A value of 0 (default) preserves the immediate-reset behaviour.
     * @param milliseconds transition duration in ms, clamped to >= 0
     */
    void setResetTransition(float milliseconds) {
      resetTransitionMs = fmaxf(0.0f, milliseconds);
    }

    /** Get the reset transition duration in milliseconds. */
    float getResetTransition() {
      return resetTransitionMs;
    }

    /** Return the audio frame at which the current note started. */
    inline
    unsigned long getStartTime() {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      return __atomic_load_n(&startFrame, __ATOMIC_RELAXED);
      #else
      return startFrame;
      #endif
    }

    /** Move to the releaseState phase
    * Only required when envSustain is > 0.
    */
    inline
    void startRelease() {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      const int state = getEnvState();
      if (state > 0 && state < 5) {
        beginEvent();
        publishRelease();
        endEvent();
      }
      #else
      if (envState > 0 && envState < 5 && !releaseTriggered) {
        releaseStartLevel = envVal;
        releaseStartFrame = audioFrameCount();
        freezeUpdateRamp(releaseStartLevel, releaseStartFrame);
        releaseTriggered = true;
        envState = 5;
      }
      #endif
    }

    /** Re-enter the release phase from the current level, using the latest
     *  attack/release/hold/decay parameters. Works even when already releasing
     *  (startRelease() ignores calls in state 5). Snapshots the current output
     *  level so the new release interpolates smoothly from here.
     */
    inline
    void retriggerRelease() {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      PreparedNote note = prepareNote(true);
      beginEvent();
      publishPreparedNote(note);
      publishRelease();
      endEvent();
      #else
      // Recompute per-note durations from current parameter values.
      const float samplesPerMs = SAMPLE_RATE * 0.001f;
      attackSamples  = envAttack  * samplesPerMs;
      invAttackSamples = (attackSamples > 0.0f) ? (1.0f / attackSamples) : 0.0f;
      holdSamples    = envHold    * samplesPerMs;
      decaySamples   = envDecay   * samplesPerMs;
      invDecaySamples = (decaySamples > 0.0f) ? (1.0f / decaySamples) : 0.0f;
      float jitReleaseMs = envRelease + audioRand((int)(envRelease * 0.05f));
      releaseSamples = jitReleaseMs * samplesPerMs;
      invReleaseSamples = (releaseSamples > 0.0f) ? (1.0f / releaseSamples) : 0.0001f;
      JIT_MAX_ENV_LEVEL = MAX_ENV_LEVEL - (audioRand(MAX_ENV_LEVEL * 0.05));
      sustainLevel = envSustain * MAX_ENV_LEVEL;

      // Snapshot current level and start release from here.
      releaseStartLevel = envVal;
      releaseStartFrame = audioFrameCount();
      freezeUpdateRamp(releaseStartLevel, releaseStartFrame);
      releaseTriggered = true;
      envState = 5;
      #endif
    }

    /** Set the envelope's status
     * newState 0 = complete, 1 = attack, 2 = hold, 3 = decay, 4 = sustain, 5 = release
    */
    inline
    void setEnvState(int newState) {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      beginEvent();
      requestedState.store(newState, std::memory_order_relaxed);
      eventType.store(EventState, std::memory_order_relaxed);
      endEvent();
      #else
      if (updateIntervalFrames > 0) updateInitialized = false;
      envState = newState;
      #endif
    }

    /** Return the envelope's AHDSR status */
    inline
    int getEnvState() {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      const uint32_t sequence = eventSequence.load(std::memory_order_acquire);
      if (sequence != consumedEvent.load(std::memory_order_acquire))
        return requestedState.load(std::memory_order_relaxed);
      return envState.load(std::memory_order_relaxed);
      #else
      return envState;
      #endif
    }

    int prevEnvState = 0;

    /** Compute and return the next envelope value.
     * Equivalent to getValue(): both evaluate the envelope at the current audio
     * frame, with optional setUpdateInterval() interpolation. Enabled
     * interpolation is owned by the audio renderer.
     */
    inline
    #if defined(IRAM_ATTR)
    __attribute__((always_inline))
    #endif
    uint16_t next() {
      return evaluate();
    }

    /** Set the cached envelope value, from 0 to the configured maximum.
     * This is a transient override: next()/getValue() return the timed curve
     * or the optional interpolation cache rather than holding this value.
     */
    void setValue(uint16_t val) {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      envVal.store(val, std::memory_order_relaxed);
      #else
      envVal = val;
      #endif
    }

    /** Return the current envelope value, from 0 to the configured maximum.
     * Default full scale is MAX_16 * 2 - 1. Equivalent to next(), including
     * optional setUpdateInterval() interpolation and its single-owner contract.
     */
    inline
    #if defined(IRAM_ATTR)
    __attribute__((always_inline))
    #endif
    uint16_t getValue() {
      return evaluate();
    }

    /** Return the current value with a per-call sustain-level multiplier.
     * The multiplier is clamped at the envelope's current maximum level and
     * does not change the stored sustain setting.
     */
    inline
    uint16_t getValueWithSustainScale(float scale) {
      return evaluate(scale, 1.0f, 1.0f);
    }

    /** Return the current value with per-call sustain, decay, and release
     * multipliers. Time scaling changes the active contour without changing
     * the stored dial values. Scales below 1 shorten a time; scales above 1
     * lengthen it.
     */
    inline
    uint16_t getValueWithTimeScales(float sustainScale, float decayScale,
                                    float releaseScale) {
      const float safeDecayScale = fmaxf(0.001f, decayScale);
      const float safeReleaseScale = fmaxf(0.001f, releaseScale);
      return evaluate(sustainScale, 1.0f / safeDecayScale,
                      1.0f / safeReleaseScale);
    }

    /** Return the current value with duration-rate multipliers.
     * A rate of 0.1 lengthens a segment by 10x; a rate of 10 shortens it to
     * one tenth. This form avoids divisions in audio-rate modulation paths.
     */
    inline
    uint16_t getValueWithTimeRateScales(float sustainScale, float decayRate,
                                        float releaseRate) {
      return evaluate(sustainScale, decayRate, releaseRate);
    }

    /** Advance the release at a variable rate while keeping its level falling.
     * Use on every envelope read. A rate of 1 gives the base release speed.
     * With setUpdateInterval(), the rate is sampled at each curve update.
     */
    inline
    uint16_t nextWithReleaseRate(float rate) {
      return evaluate(1.0f, 1.0f, rate, true);
    }

    /** Set the maximum envelope value
    * @param level from 0.0 - 1.0
    * Can work as a gain control
    */
    inline
    void setMaxLevel(float level) {
      MAX_ENV_LEVEL = (MAX_16 * 2 - 1) * fmaxf(0.0f,level);
      sustainLevel = envSustain * MAX_ENV_LEVEL;
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      maxLevelRevision.fetch_add(1, std::memory_order_release);
      #else
      JIT_MAX_ENV_LEVEL = MAX_ENV_LEVEL;
      #endif
    }

    /** Return the current maximum envelope value
    * level from 0.0 - 1.0
    */
    inline
    float getMaxLevel() {
      return MAX_ENV_LEVEL * 0.5 * (float)MAX_16_INV;
    }

  private:
    float updateIntervalMs = 0.0f, updateOffsetMs = 0.0f;
    int updateSampleRate = -1;
    uint32_t updateIntervalFrames = 0, updateOffsetFrames = 0;
    uint32_t updateLastFrame = 0, updateNextFrame = 0, updateRemaining = 0;
    int32_t updateCurrentQ8 = 0, updateTargetQ8 = 0, updateStepQ8 = 0;
    bool updateInitialized = false;

    void configureUpdateFrames() {
      if (updateSampleRate == SAMPLE_RATE) return;
      updateSampleRate = SAMPLE_RATE;
      updateIntervalFrames = updateOffsetFrames = 0;
      if (updateIntervalMs <= 0.0f || SAMPLE_RATE <= 0) return;
      const float samples = updateIntervalMs * (SAMPLE_RATE * 0.001f);
      // Bound intervals below half the uint32 frame-clock period for wrap-safe timing.
      updateIntervalFrames = samples >= 1073741824.0f ? 1073741824U
          : samples < 1.0f ? 1U : (uint32_t)(samples + 0.5f);
      const float offset = fmodf(updateOffsetMs, updateIntervalMs) * (SAMPLE_RATE * 0.001f);
      if (isfinite(offset) && offset < 1073741824.0f)
        updateOffsetFrames = (uint32_t)(offset + 0.5f) % updateIntervalFrames;
    }

    void scheduleUpdate(uint32_t frame) {
      const uint32_t phase = frame % updateIntervalFrames;
      uint32_t gap = updateOffsetFrames >= phase ? updateOffsetFrames - phase
          : updateIntervalFrames - (phase - updateOffsetFrames);
      if (gap == 0) gap = updateIntervalFrames;
      updateNextFrame = frame + gap;
    }

    void freezeUpdateRamp(uint16_t level, uint32_t frame) {
      if (updateIntervalFrames == 0 || !updateInitialized) return;
      // Note-off interrupts any upward ramp immediately, using the audible level.
      updateCurrentQ8 = updateTargetQ8 = (int32_t)level << 8;
      updateStepQ8 = 0;
      updateRemaining = 0;
      updateLastFrame = frame;
      // A sketch may cache full sustain without reading this Env for seconds.
      // Resume on the next staggered tick, never replay those missed deadlines.
      if ((int32_t)(frame - updateNextFrame) >= 0) scheduleUpdate(frame);
    }

    inline float releaseProgress(uint32_t anchor, uint32_t elapsed, float rate) {
      if (releaseRateAnchor != anchor || elapsed < releaseRateLastElapsed) {
        releaseRateAnchor = anchor;
        releaseRateLastElapsed = 0;
        releaseRateElapsed = 0.0f;
      }
      releaseRateElapsed += (elapsed - releaseRateLastElapsed) * fmaxf(0.0f, rate);
      releaseRateLastElapsed = elapsed;
      return releaseRateElapsed * invReleaseSamples;
    }

    #if defined(IRAM_ATTR)
    __attribute__((always_inline))
    #endif
    inline uint16_t evaluate(float sustainScale = 1.0f, float decayRate = 1.0f,
                            float releaseRate = 1.0f, bool trackReleaseRate = false) {
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      if (eventSequence.load(std::memory_order_relaxed) != renderEventSequence)
        consumeEvents();
      if (intervalSequence.load(std::memory_order_relaxed) != renderIntervalSequence)
        consumeInterval();
      // A finished envelope with no remaining interpolated tail need not
      // read the audio clock or evaluate its curve on every sample.
      if (renderState == 0 && (updateIntervalFrames == 0 ||
          (updateCurrentQ8 == 0 && updateTargetQ8 == 0))) {
        // Clear a transient setValue() override without rewriting idle voices.
        if (envVal.load(std::memory_order_relaxed) != 0)
          envVal.store(0, std::memory_order_relaxed);
        return 0;
      }
      #endif
      const uint32_t frame = audioFrameCount();
      if (updateIntervalFrames == 0)
        return evaluateAt(frame, sustainScale, decayRate, releaseRate, trackReleaseRate);

      const uint32_t elapsed = frame - updateLastFrame;
      if (!updateInitialized || elapsed >= updateIntervalFrames) {
        // Anchor starts immediately; sparse callers receive the current curve,
        // rather than an old held target. No unbounded catch-up loop is needed.
        const uint16_t level = evaluateAt(frame, sustainScale, decayRate, releaseRate, trackReleaseRate);
        updateCurrentQ8 = updateTargetQ8 = (int32_t)level << 8;
        updateStepQ8 = 0;
        updateRemaining = 0;
        updateLastFrame = frame;
        updateInitialized = true;
        scheduleUpdate(frame);
        return level;
      }
      if (elapsed > 0) {
        if (elapsed >= updateRemaining) {
          updateCurrentQ8 = updateTargetQ8;
          updateRemaining = 0;
        } else {
          updateCurrentQ8 += updateStepQ8 * (int32_t)elapsed;
          updateRemaining -= elapsed;
        }
        updateLastFrame = frame;
      }
      if ((int32_t)(frame - updateNextFrame) >= 0) {
        // Only publish the interpolated level, never the future target.
        const uint16_t target = evaluateAt(frame, sustainScale, decayRate, releaseRate, trackReleaseRate, false);
        updateTargetQ8 = (int32_t)target << 8;
        updateRemaining = updateIntervalFrames;
        updateStepQ8 = (updateTargetQ8 - updateCurrentQ8) / (int32_t)updateRemaining;
        updateNextFrame += updateIntervalFrames;
      }
      const uint16_t level = (uint16_t)(updateCurrentQ8 >> 8);
      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      envVal.store(level, std::memory_order_relaxed);
      #else
      envVal = level;
      #endif
      return level;
    }

    /** Evaluate the envelope at the current audio frame, cache state/value, and
     * return the value. Note commands are consumed before evaluation.
     */
    inline
    #if defined(IRAM_ATTR)
    __attribute__((noinline))
    #endif
    uint16_t evaluateAt(uint32_t frameNow, float sustainScale = 1.0f,
                       float decayRate = 1.0f, float releaseRate = 1.0f, bool trackReleaseRate = false,
                       bool publishLevel = true) {
      uint32_t envelopeStartFrame;

      // Begin the note on the first frame that actually evaluates it, rather
      // than allowing loop/audio scheduling latency to skip the attack onset.
      if (startPending) {
        #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
        __atomic_store_n(&startFrame, frameNow, __ATOMIC_RELAXED);
        #else
        startFrame = frameNow;
        #endif
        startPending = false;
      }
      envelopeStartFrame = startFrame;

      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      int currState = renderState;
      bool released = releaseTriggered;
      const uint32_t peakRevision = maxLevelRevision.load(std::memory_order_acquire);
      if (peakRevision != renderMaxLevelRevision) {
        JIT_MAX_ENV_LEVEL = MAX_ENV_LEVEL.load(std::memory_order_relaxed);
        renderMaxLevelRevision = peakRevision;
      }
      #else
      int currState = envState;
      bool released = releaseTriggered;
      #endif

      const uint16_t peak = JIT_MAX_ENV_LEVEL;
      const float evaluatedInvReleaseSamples = invReleaseSamples * releaseRate;
      uint16_t currVal;

      if (currState == 0) {
        // env complete
        currVal = 0;
      }
      else if (released) {
        // Asynchronous note-off release (sustaining envelopes).
        uint32_t relElapsed = frameNow - releaseStartFrame;
        float progress = trackReleaseRate
            ? releaseProgress(releaseStartFrame, relElapsed, releaseRate)
            : relElapsed * evaluatedInvReleaseSamples;
        float rPercent = 1.0f - progress;
        if (rPercent > 0.0f && releaseStartLevel > 10) {
          rPercent = rPercent * rPercent * rPercent; // fast exp
          currVal = (uint16_t)(releaseStartLevel * rPercent);
          currState = 5;
        } else {
          currVal = 0;
          currState = 0;
        }
      }
      else {
        // Deterministic pre-release contour, a pure function of frames-since-start.
        uint32_t elapsed = frameNow - envelopeStartFrame;

        if (resetTransitionSamples > 0.0f &&
            elapsed < (uint32_t)resetTransitionSamples) {
          // Linear current-level -> zero transition before a reset attack.
          float t = elapsed * invResetTransitionSamples;
          currVal = (uint16_t)(resetStartLevel * (1.0f - t));
          currState = 1;
        }
        else {
          // Attack timing begins after the optional reset transition.
          if (resetTransitionSamples > 0.0f) {
            elapsed -= (uint32_t)resetTransitionSamples;
          }

        uint16_t attackScaleQ12;
        #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
        attackScaleQ12 = attackScaleQ12Value.load(std::memory_order_relaxed);
        #else
        attackScaleQ12 = attackScaleQ12Value;
        #endif
        const float evaluatedAttackSamples = attackScaleQ12 == 4096
            ? attackSamples : attackSamples * (attackScaleQ12 * (1.0f / 4096.0f));
        const float evaluatedInvAttackSamples = attackScaleQ12 == 4096
            ? invAttackSamples : invAttackSamples * (4096.0f / attackScaleQ12);
        if (evaluatedAttackSamples > 0.0f && elapsed < (uint32_t)evaluatedAttackSamples) {
          // Attack interpolated from attackStartLevel for click-free retrigger.
          // attackCurve blends linear (0) with quadratic ease-out (1).
          float t = elapsed * evaluatedInvAttackSamples;
          t = t + attackCurve * t * (1.0f - t);
          currVal = (uint16_t)(attackStartLevel + (peak - attackStartLevel) * t);
          currState = 1;
        }
        else if (elapsed < (uint32_t)(evaluatedAttackSamples + holdSamples)) {
          // hold: maintain peak
          currVal = peak;
          currState = 2;
        }
        else {
          uint32_t decayElapsed = elapsed - (uint32_t)(evaluatedAttackSamples + holdSamples);
          const uint16_t currentSustain = sustainLevel;
          const uint16_t evaluatedSustainLevel = sustainScale == 1.0f
              ? currentSustain
              : static_cast<uint16_t>(fminf(JIT_MAX_ENV_LEVEL,
                                            currentSustain * fmaxf(0.0f, sustainScale)));
          const float evaluatedInvDecaySamples = invDecaySamples * decayRate;
          if (evaluatedSustainLevel > 0) {
            // AHDSR: decay peak -> sustain, then hold sustain until note-off.
            if (decaySamples > 0.0f) {
              float t = decayElapsed * evaluatedInvDecaySamples;
              if (t < 1.0f) {
                float dp = 1.0f - t;
                dp = dp * dp * dp * dp; // fast exp
                float v = peak * dp;
                if (v <= (float)evaluatedSustainLevel) { currVal = evaluatedSustainLevel; currState = 4; }
                else { currVal = (uint16_t)v; currState = 3; }
              } else { currVal = evaluatedSustainLevel; currState = 4; }
            } else { currVal = evaluatedSustainLevel; currState = 4; }
          }
          else if (decaySamples > 0.0f) {
            // AD (sustain 0), with optional decay repeats: peak -> 0, then complete.
            float totalSegs = (float)(decayRepeats + 1);
            float seg = decayElapsed * evaluatedInvDecaySamples; // segments elapsed
            if (seg < totalSegs) {
              float local = seg - (float)((uint32_t)seg); // fractional position in segment
              float dp = 1.0f - local;
              dp = dp * dp * dp * dp; // fast exp
              currVal = (uint16_t)(peak * dp);
              currState = 3;
            } else { currVal = 0; currState = 0; }
          }
          else {
            // AR (sustain 0, no decay): deterministic release peak -> 0.
            float t = trackReleaseRate
                ? releaseProgress(frameNow - decayElapsed, decayElapsed, releaseRate)
                : decayElapsed * evaluatedInvReleaseSamples;
            if (t < 1.0f) {
              float rp = 1.0f - t;
              rp = rp * rp * rp; // fast exp
              currVal = (uint16_t)(peak * rp);
              currState = 5;
            } else { currVal = 0; currState = 0; }
          }
        }
        }
      }

      if (currState > 0 && currState != prevEnvState) {
        prevEnvState = currState;
      }

      #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
      if (currState != renderState) {
        renderState = currState;
        envState.store(currState, std::memory_order_relaxed);
      }
      if (publishLevel) envVal.store(currVal, std::memory_order_relaxed);
      #else
      envState = currState;
      if (publishLevel) envVal = currVal;
      #endif
      return currVal;
    }

    // Envelope level values (0 to MAX_16 * 2 - 1 = 65534)
    uint16_t JIT_MAX_ENV_LEVEL = MAX_16 * 2 - 1;
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    std::atomic<uint16_t> MAX_ENV_LEVEL{MAX_16 * 2 - 1}, sustainLevel{0}, envVal{0};
    std::atomic<uint32_t> maxLevelRevision{0};
    uint32_t renderMaxLevelRevision = 0;
    #else
    uint16_t MAX_ENV_LEVEL = MAX_16 * 2 - 1;
    uint16_t sustainLevel = 0, envVal = 0;
    #endif
    uint16_t attackStartLevel = 0;
    uint16_t resetStartLevel = 0;
    uint16_t releaseStartLevel = 0;
    // Durations in milliseconds (converted to samples in start()).
    float envAttack = 0.0f, envHold = 0.0f, envDecay = 0.0f;
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    std::atomic<float> attackCurve{0.5f};
    #else
    float attackCurve = 0.5f;
    #endif
    float envRelease = 600.0f; // ms
    // Per-note durations in samples (computed in start()).
    float attackSamples = 0.0f, holdSamples = 0.0f, decaySamples = 0.0f, releaseSamples = 0.0f;
    float invAttackSamples = 0.0f, invDecaySamples = 0.0f, invReleaseSamples = 0.0001f;
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    std::atomic<uint16_t> attackScaleQ12Value{4096};
    #else
    uint16_t attackScaleQ12Value = 4096;
    #endif
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    std::atomic<float> resetTransitionMs{0.0f};
    #else
    float resetTransitionMs = 0.0f;
    #endif
    float resetTransitionSamples = 0.0f, invResetTransitionSamples = 0.0f;
    // Audio-frame anchors (see audioFrameCount() in M16.h).
    uint32_t startFrame = 0;
    uint32_t releaseStartFrame = 0;
    uint32_t releaseRateAnchor = 0;
    uint32_t releaseRateLastElapsed = 0;
    float releaseRateElapsed = 0.0f;
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    std::atomic<float> envSustain{0.0f};
    #else
    float envSustain = 0.0f;
    #endif
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    std::atomic<int> decayRepeats{0};
    #else
    int decayRepeats = 0;
    #endif

    bool releaseTriggered = false;
    bool startPending = false;
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    std::atomic<int> envState{0};
    int renderState = 0;
    std::atomic<bool> resetOnStart{false};

    // One event publisher (normally loop()) and one renderer. The sequence
    // protects the atomic payload; an interrupted publisher never stalls audio.
    enum EventType { EventStart, EventRelease, EventState };
    struct PreparedNote {
      float attack, hold, decay, release, resetTransition;
      uint16_t peak, startLevel, resetLevel;
      uint32_t peakRevision;
    };
    std::atomic<uint32_t> eventSequence{0}, consumedEvent{0}, preparedNoteId{0};
    std::atomic<int> eventType{EventState}, requestedState{0};
    std::atomic<float> preparedAttack{0}, preparedHold{0}, preparedDecay{0},
        preparedRelease{0}, preparedResetTransition{0};
    std::atomic<uint16_t> preparedPeak{0}, preparedStartLevel{0}, preparedResetLevel{0};
    std::atomic<uint32_t> preparedPeakRevision{0}, requestedReleaseFrame{0};
    std::atomic<uint16_t> requestedReleaseLevel{0};
    uint32_t renderNoteId = 0;
    std::atomic<uint32_t> intervalSequence{0};
    uint32_t renderIntervalSequence = 0;
    std::atomic<float> requestedIntervalMs{0}, requestedOffsetMs{0};

    PreparedNote prepareNote(bool releasing = false) {
      const float samplesPerMs = SAMPLE_RATE * 0.001f;
      const uint16_t level = envVal.load(std::memory_order_relaxed);
      const uint16_t maximum = MAX_ENV_LEVEL.load(std::memory_order_relaxed);
      const bool reset = resetOnStart.load(std::memory_order_relaxed);
      PreparedNote note;
      note.attack = envAttack * samplesPerMs;
      note.hold = envHold * samplesPerMs;
      note.decay = envDecay * samplesPerMs;
      if (!releasing) note.peak = maximum - audioRand(maximum * 0.05);
      note.release = (envRelease + audioRand((int)(envRelease * 0.05f))) * samplesPerMs;
      note.resetTransition = reset && level ? resetTransitionMs.load(std::memory_order_relaxed) * samplesPerMs : 0.0f;
      if (releasing) note.peak = maximum - audioRand(maximum * 0.05);
      note.startLevel = reset ? 0 : level;
      note.resetLevel = level;
      note.peakRevision = maxLevelRevision.load(std::memory_order_acquire);
      return note;
    }

    void beginEvent() { eventSequence.fetch_add(1, std::memory_order_acq_rel); }
    void endEvent() { eventSequence.fetch_add(1, std::memory_order_release); }

    void publishPreparedNote(const PreparedNote& note) {
      preparedAttack.store(note.attack, std::memory_order_relaxed);
      preparedHold.store(note.hold, std::memory_order_relaxed);
      preparedDecay.store(note.decay, std::memory_order_relaxed);
      preparedRelease.store(note.release, std::memory_order_relaxed);
      preparedResetTransition.store(note.resetTransition, std::memory_order_relaxed);
      preparedPeak.store(note.peak, std::memory_order_relaxed);
      preparedStartLevel.store(note.startLevel, std::memory_order_relaxed);
      preparedResetLevel.store(note.resetLevel, std::memory_order_relaxed);
      preparedPeakRevision.store(note.peakRevision, std::memory_order_relaxed);
      preparedNoteId.fetch_add(1, std::memory_order_relaxed);
    }

    void publishRelease() {
      requestedReleaseFrame.store(audioFrameCount(), std::memory_order_relaxed);
      uint16_t level = envVal.load(std::memory_order_relaxed);
      if (eventType.load(std::memory_order_relaxed) == EventStart &&
          eventSequence.load(std::memory_order_relaxed) - 1 != consumedEvent.load(std::memory_order_acquire) &&
          resetOnStart.load(std::memory_order_relaxed) &&
          preparedResetTransition.load(std::memory_order_relaxed) <= 0.0f) {
        level = 0;
      }
      requestedReleaseLevel.store(level, std::memory_order_relaxed);
      requestedState.store(5, std::memory_order_relaxed);
      eventType.store(EventRelease, std::memory_order_relaxed);
    }

    #if defined(IRAM_ATTR)
    __attribute__((noinline))
    #endif
    void consumeEvents() {
      const uint32_t sequence = eventSequence.load(std::memory_order_acquire);
      if ((sequence & 1U) || sequence == renderEventSequence) return;
      const uint32_t noteId = preparedNoteId.load(std::memory_order_relaxed);
      const int type = eventType.load(std::memory_order_relaxed);
      const int state = requestedState.load(std::memory_order_relaxed);
      const uint32_t releaseFrame = requestedReleaseFrame.load(std::memory_order_relaxed);
      const uint16_t releaseLevel = requestedReleaseLevel.load(std::memory_order_relaxed);
      PreparedNote note;
      if (noteId != renderNoteId) {
        note.attack = preparedAttack.load(std::memory_order_relaxed);
        note.hold = preparedHold.load(std::memory_order_relaxed);
        note.decay = preparedDecay.load(std::memory_order_relaxed);
        note.release = preparedRelease.load(std::memory_order_relaxed);
        note.resetTransition = preparedResetTransition.load(std::memory_order_relaxed);
        note.peak = preparedPeak.load(std::memory_order_relaxed);
        note.startLevel = preparedStartLevel.load(std::memory_order_relaxed);
        note.resetLevel = preparedResetLevel.load(std::memory_order_relaxed);
        note.peakRevision = preparedPeakRevision.load(std::memory_order_relaxed);
      }
      std::atomic_thread_fence(std::memory_order_acquire);
      if (sequence != eventSequence.load(std::memory_order_acquire)) return;
      if (noteId != renderNoteId) {
        attackSamples = note.attack;
        holdSamples = note.hold;
        decaySamples = note.decay;
        releaseSamples = note.release;
        invAttackSamples = attackSamples > 0 ? 1.0f / attackSamples : 0.0f;
        invDecaySamples = decaySamples > 0 ? 1.0f / decaySamples : 0.0f;
        invReleaseSamples = releaseSamples > 0 ? 1.0f / releaseSamples : 0.0001f;
        resetTransitionSamples = note.resetTransition;
        invResetTransitionSamples = resetTransitionSamples > 0 ? 1.0f / resetTransitionSamples : 0.0f;
        attackStartLevel = note.startLevel;
        resetStartLevel = note.resetLevel;
        JIT_MAX_ENV_LEVEL = note.peak;
        renderMaxLevelRevision = note.peakRevision;
        configureUpdateFrames();
        renderNoteId = noteId;
      }
      if (type == EventStart) {
        releaseTriggered = false;
        startPending = true;
        updateInitialized = false;
      } else if (type == EventRelease) {
        releaseStartLevel = releaseLevel;
        releaseStartFrame = releaseFrame;
        releaseTriggered = true;
        startPending = false;
        freezeUpdateRamp(releaseLevel, releaseFrame);
      } else {
        updateInitialized = false;
        if (state == 0) { startPending = false; releaseTriggered = false; }
      }
      renderState = state;
      envState.store(state, std::memory_order_relaxed);
      renderEventSequence = sequence;
      consumedEvent.store(sequence, std::memory_order_release);
    }
    uint32_t renderEventSequence = 0;

    #if defined(IRAM_ATTR)
    __attribute__((noinline))
    #endif
    void consumeInterval() {
      const uint32_t sequence = intervalSequence.load(std::memory_order_acquire);
      if ((sequence & 1U) || sequence == renderIntervalSequence) return;
      const float interval = requestedIntervalMs.load(std::memory_order_relaxed);
      const float offset = requestedOffsetMs.load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      if (sequence != intervalSequence.load(std::memory_order_acquire)) return;
      updateIntervalMs = interval;
      updateOffsetMs = offset;
      updateSampleRate = -1;
      configureUpdateFrames();
      updateInitialized = false;
      renderIntervalSequence = sequence;
    }
    #else
    int envState = 0;
    bool resetOnStart = false;
    #endif

};

#endif /* ENV_H_ */
