/*
 * SVF2.h
 *
 * A State Variable Filter implementation.
 * Higher quality but less efficient than SVF.h.
 * Provides LPF, HPF, BPF, Notch and Allpass outputs.
 *
 * by Andrew R. Brown 2024
 *
 * Based on the Resonant Filter by Paul Kellett with SVF mods by Peter Schofhauzer from:
 * https://www.musicdsp.org/en/latest/Filters/29-resonant-filter.html
 *
 * This file is part of the M16 audio library.
 *
 * M16 is licensed under a Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International License.
 */

#ifndef SVF2_H_
#define SVF2_H_

#include <math.h>

#if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
#include <atomic>
#endif

// ESP8266 warning: SVF2 uses 64-bit math which is slow without hardware support
#if IS_ESP8266()
  #warning "SVF2.h uses 64-bit math and will be slow on ESP8266. Consider using SVF.h instead."
#endif

class SVF2 {

public:
  uint32_t coefficientReadFallbackCount() const {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    return _coefficientReadFallbacks.load(std::memory_order_relaxed);
    #else
    return 0;
    #endif
  }

  /** Constructor */
  SVF2() {
    reset();
    setRes(0.2);
  }

  /** Reset all filter state to zero */
  void reset() {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    _resetPending.store(true, std::memory_order_release);
    #else
    clearState();
    #endif
  }

  /** Set filter resonance
   * @param resonance 0.01 to 1.0
   */
  inline void setRes(float resonance) {
    float qFloat = min(0.96f, pow(max(0.0f, min(1.0f, resonance)), 0.3f));
    int32_t newQInt = (int32_t)(qFloat * 32768.0f);
    // Resonance-dependent gain compensation to prevent clipping at high Q
    // At res=0: gainComp=1.0, at res=1: gainComp≈0.6 (gentler curve)
    float gainCompF = 1.0f / (1.0f + qFloat * 0.7f);
    int32_t newGainCompInt = (int32_t)(gainCompF * 32768.0f);
    publishCoefficients(loadF(), newQInt,
                        feedbackForFrequency(newQInt, loadF()),
                        newGainCompInt);
  }

  /** @return Current resonance value */
  inline float getRes() {
    return loadQ() * (1.0f / 32768.0f);
  }

  /** Keyboard tracking: 0 disables tracking; +/-1 follows/inverts octaves.
   * MIDI note 69 (440 Hz) leaves the base cutoff unchanged. Pass an integer
   * MIDI note or a floating-point frequency in Hz. Call on the control thread.
   */
  void setPitchTrackingAmount(float amount) { if (setTrackingAmount(amount)) applyPitchTracking(); }
  void setPitchTracking(int pitch) { if (setTrackingPitch(pitch)) applyPitchTracking(); }
  void setPitchTracking(float frequency) { if (setTrackingFrequency(frequency)) applyPitchTracking(); }
  void setPitchTracking(double frequency) { setPitchTracking((float)frequency); }
  float getPitchTrackingAmount() const { return _trackingAmount; }
  float getPitchTrackingMultiplier() const { return _trackingMultiplier; }
  float getPitchTrackedFrequency() const { return trackedFrequency(); }
  // Advanced modulation graphs can consume the tracked value without changing
  // coefficients here. Re-enable automatic application for ordinary use.
  void setPitchTrackingAutoApply(bool enabled) { _pitchTrackingAutoApply = enabled; if (enabled) applyPitchTracking(); }
  void setPitchTrackingBaseFrequency(float frequency) {
    if (!isfinite(frequency) || frequency < 0.0f) return;
    setTrackingBase(frequency);
    _pitchTrackingUsesNormalised = false;
    applyPitchTracking();
  }

  /** Set cutoff frequency in Hz
   * @param freq_val 0 to ~10kHz
   */
  static inline int32_t coefficientForFrequency(int hz) {
    hz = max(0, min((int)(SAMPLE_RATE * 0.195f), hz));
    float f = min(0.96f, 2.0f * sin(3.1415927f * hz * SAMPLE_RATE_INV));
    return (int32_t)(f * 32768.0f);
  }

  // Apply precomputed Hz coefficients without changing to the normalized
  // cutoff API's different resonance mapping. Calculation may run in loop().
  inline void setFrequencyCoefficient(int hz, int32_t coefficient) {
    int32_t newFreq = max(0, min((int)(SAMPLE_RATE * 0.195f), hz));
    int32_t f = max((int32_t)0, min((int32_t)31457, coefficient));
    int32_t coefficientDelta = f - loadF();
    if (coefficientDelta > -8 && coefficientDelta < 8) return;
    freq = newFreq;
    int32_t q = loadQ();
    publishCoefficients(f, q, feedbackForFrequency(q, f), loadGainComp());
  }

  inline void setFreq(int freq_val) {
    if (!_pitchTrackingApplying) {
      _pitchTrackingUsesNormalised = false;
      setTrackingBase((float)max(0, min((int)(SAMPLE_RATE * 0.195f), freq_val)));
      if (_pitchTrackingAutoApply) freq_val = (int)fminf((float)(SAMPLE_RATE * 0.195f), trackedFrequency());
    }
    setFrequencyCoefficient(freq_val, coefficientForFrequency(freq_val));
  }

  /** @return Current cutoff frequency in Hz */
  inline int32_t getFreq() {
    return freq;
  }

  /** @return Internal f coefficient */
  inline float getF() {
    return loadF() * (1.0f / 32768.0f);
  }

  /** Set cutoff as normalized value with non-linear mapping
   * @param cutoff_val 0.0-1.0 maps to 0-10kHz
   * Use setFreq() for absolute Hz values.
   */
  inline void setNormalisedCutoff(float cutoff_val) {
    _normalisedCutoff = max(0.0f, min(1.0f, cutoff_val));
    const int32_t baseCoefficient = coefficientForNormalisedCutoff(_normalisedCutoff);
    if (!_pitchTrackingApplying) {
      _pitchTrackingUsesNormalised = true;
      setTrackingBase(maxFreq * (baseCoefficient * (1.0f / 32768.0f)));
    }
    const float multiplier = _pitchTrackingAutoApply ? _trackingMultiplier : 1.0f;
    setNormalisedCutoffCoefficient((int32_t)fminf(31457.0f, baseCoefficient * multiplier));
  }

  /** Precompute the fixed-point coefficient used by setNormalisedCutoff().
   * Useful for control lookup tables that avoid pow() while audio is running.
   */
  static inline int32_t coefficientForNormalisedCutoff(float cutoff_val) {
    float cutoff = max(0.0f, min(1.0f, cutoff_val));
    float fFloat = max(0.001f, min(0.96f, pow(cutoff, 2.2f)));
    return (int32_t)(fFloat * 32768.0f);
  }

  /** Apply a coefficient returned by coefficientForNormalisedCutoff().
   * This is the inexpensive runtime half of the lookup-table API.
   */
  inline void setNormalisedCutoffCoefficient(int32_t coefficient) {
    int32_t newFInt = coefficient;
    if (newFInt < 32) newFInt = 32;
    else if (newFInt > 31457) newFInt = 31457;
    int32_t coefficientDelta = newFInt - loadF();
    if (coefficientDelta > -8 && coefficientDelta < 8) return;
    freq = (int32_t)(maxFreq * (newFInt * (1.0f / 32768.0f)));
    int32_t currentQ = loadQ();
    // fb = q + q * (1.0 + f)  ->  fbInt = qInt + (qInt * (32768 + fInt)) >> 15
    int32_t newFeedback = currentQ +
        ((int64_t)currentQ * (32768 + newFInt) >> 15);
    publishCoefficients(newFInt, currentQ, newFeedback, loadGainComp());
  }

  /** Update cutoff with the same exclusive audio owner as nextLPFExclusive()
   * and nextFiltMixExclusive(). All coefficient access must use that owner.
   */
  inline void setNormalisedCutoffCoefficientExclusive(int32_t coefficient) {
    int32_t newFInt = coefficient;
    if (newFInt < 32) newFInt = 32;
    else if (newFInt > 31457) newFInt = 31457;
    int32_t delta = newFInt - fInt;
    if (delta > -8 && delta < 8) return;
    freq = (int32_t)(maxFreq * (newFInt * (1.0f / 32768.0f)));
    fInt = newFInt;
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    _renderSequence = UINT32_MAX;
    #endif
    const int32_t currentQ = qInt;
    fbInt = currentQ + ((int64_t)currentQ * (32768 + newFInt) >> 15);
  }

  /** Alias for setNormalisedCutoff for backwards compatibility */
  inline void setCutoff(float cutoff_val) { setNormalisedCutoff(cutoff_val); }

  /** @return Current normalised cutoff frequency (0.0-1.0) */
  inline float getNormalisedCutoff() {
    return _normalisedCutoff;
  }

  /** Alias for getNormalisedCutoff for backwards compatibility */
  inline float getCutoff() { return getNormalisedCutoff(); }

  /** Calculate next lowpass sample
   * @param input Audio sample, clipped to allow overdriven input
   * @return Filtered sample
   */
  inline int16_t nextLPF(int32_t input) {
    return nextLPFUnlocked(input);
  }

  /** Calculate next filter sample (alias for nextLPF)
   * @param input Audio sample
   * @return Filtered sample
   */
  inline int16_t next(int32_t input) {
    return nextLPF(input);
  }

  /** @return Current lowpass output without advancing filter */
  inline int16_t currentLPF() {
    applyPendingReset();
    return clip16(low);
  }

  /** Calculate the next lowpass sample with single-owner state progression.
   * Use only when exactly one audio core owns this filter instance. */
  inline int16_t nextLPFUnlocked(int32_t input) {
    input = clip16(input);
    calcFilter(input);
    prevOutput_ = clip16(low);
    return prevOutput_;
  }

  /** Lowpass for an instance owned entirely by one audio task.
   *  Both coefficient setters and filter state must have the same owner.
   *  Avoids the lock and inter-core coefficient snapshot on every sample.
   */
  inline int16_t nextLPFExclusive(int32_t input) {
    calcFilterWithCoefficients(clip16(input), fInt, fbInt, gainCompInt);
    prevOutput_ = clip16(low);
    return prevOutput_;
  }

  /** Calculate next highpass sample
   * @param input Audio sample
   * @return Filtered sample
   */
  inline int16_t nextHPF(int32_t input) {
    return nextHPFUnlocked(input);
  }

  /** @return Current highpass output without advancing filter */
  inline int16_t currentHPF() {
    applyPendingReset();
    return clip16(high);
  }

  /** Calculate the next highpass sample with single-owner state progression.
   * Use only when exactly one audio core owns this filter instance. */
  inline int16_t nextHPFUnlocked(int32_t input) {
    input = clip16(input);
    calcFilter(input);
    prevOutput_ = clip16(high);
    return prevOutput_;
  }

  /** Calculate next bandpass sample
   * @param input Audio sample
   * @return Filtered sample
   */
  inline int16_t nextBPF(int32_t input) {
    return nextBPFUnlocked(input);
  }

  /** Calculate the next bandpass sample with single-owner state progression.
   * Use only when one audio core exclusively owns this filter instance, such
   * as an even/odd voice partition. Parameter coefficients are still loaded
   * atomically, so control-rate setFreq()/setRes() updates remain visible.
   * @param input Audio sample
   * @return Filtered sample
   */
  inline int16_t nextBPFUnlocked(int32_t input) {
    input = clip16(input);
    calcFilter(input);
    prevOutput_ = clip16(band);
    return prevOutput_;
  }

  /** @return Current bandpass output without advancing filter */
  inline int16_t nextBPF() {
    applyPendingReset();
    return clip16(band);
  }

  /** Calculate next sample with crossfade between LPF, BPF, HPF
   * @param input Audio sample
   * @param mix 0.0=LPF, 0.5=BPF, 1.0=HPF
   * @return Filtered sample
   */
  inline int16_t nextFiltMix(int32_t input, float mix) {
    return nextFiltMixUnlocked(input, mix);
  }

  /** Filter mix without a state lock. Only one audio core may advance or
   * inspect this filter's state; coefficient setters can run on another core.
   * The lowpass, bandpass and highpass endpoints avoid crossfade math.
   */
  inline int16_t nextFiltMixUnlocked(int32_t input, float mix) {
    calcFilter(clip16(input));
    prevOutput_ = mixFilterOutput(mix);
    return prevOutput_;
  }

  /** Filter mix for one audio task that owns all coefficient and state access. */
  inline int16_t nextFiltMixExclusive(int32_t input, float mix) {
    calcFilterWithCoefficients(clip16(input), fInt, fbInt, gainCompInt);
    prevOutput_ = mixFilterOutput(mix);
    return prevOutput_;
  }

  /** True when the state used by the low/band/high filter is exactly silent.
   * Call only from the exclusive owner of this filter's audio state.
   */
  inline bool isSilentUnlocked() const {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    if (_resetPending.load(std::memory_order_acquire)) return true;
    #endif
    return buf0 == 0 && buf1 == 0;
  }

  /** Drain an unused filter with zero input, without calculating a mix. If
   * fixed-point rounding leaves the state stationary, clear that residual so
   * subsequent calls can bypass the filter. Exclusive audio owner only. */
  inline void drainUnusedUnlocked() {
    if (isSilentUnlocked()) return;
    const int32_t previous0 = buf0, previous1 = buf1;
    calcFilter(0);
    if (buf0 == previous0 && buf1 == previous1) {
      clearState();
      prevOutput_ = 0;
    }
  }

  /** Calculate next allpass sample with DC blocking
   * @param input Audio sample
   * @return Filtered sample
   */
  inline int16_t nextAllpass(int32_t input) {
    applyPendingReset();
    input = clip16(input);
    int32_t output = input + allpassPrevIn - allpassPrevOut;
    allpassPrevIn = input;
    allpassPrevOut = output;

    // DC blocking filter (integer version)
    // dcOut = output - dcPrev + 0.995 * dcOut
    // Using 15-bit fixed-point: 0.995 * 32768 = 32604
    dcOut = output - dcPrev + ((dcOut * 32604) >> 15);
    dcPrev = output;

    // Clamp output
    if (dcOut > MAX_16) return MAX_16;
    if (dcOut < -MAX_16) return -MAX_16;
    return (int16_t)dcOut;
  }

  /** Calculate next notch filter sample
   * @param input Audio sample
   * @return Filtered sample
   */
  inline int16_t nextNotch(int32_t input) {
    calcFilter(clip16(input));
    prevOutput_ = max(-MAX_16, (int)min((int32_t)MAX_16, (int32_t)notch));
    return prevOutput_;
  }

private:
  void clearState() {
    buf0 = 0;
    buf1 = 0;
    low = 0;
    band = 0;
    high = 0;
    notch = 0;
    allpassPrevIn = 0;
    allpassPrevOut = 0;
    simplePrev = 0;
    dcPrev = 0;
    dcOut = 0;
  }

  inline void applyPendingReset() {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    if (_resetPending.load(std::memory_order_relaxed) &&
        _resetPending.exchange(false, std::memory_order_acquire)) {
      clearState();
      prevOutput_ = 0;
    }
    #endif
  }

  inline int16_t mixFilterOutput(float mix) const {
    int32_t sum;
    if (mix == 0.0f) sum = low;
    else if (mix == 0.5f) sum = band;
    else if (mix == 1.0f) sum = high;
    else if (mix < 0.5f) {
      const float bpfMix = mix * 2.0f;
      sum = (int32_t)(low * (1.0f - bpfMix)) + (int32_t)(band * bpfMix);
    } else {
      const float hpfMix = (mix - 0.5f) * 2.0f;
      sum = (int32_t)(band * (1.0f - hpfMix)) + (int32_t)(high * hpfMix);
    }
    if (sum > MAX_16) return MAX_16;
    if (sum < -MAX_16) return -MAX_16;
    return (int16_t)sum;
  }

  // Pitch tracking is control-thread state, local to this filter.
  float _trackingBase = 0.0f;
  float _trackingAmount = 0.0f;
  float _trackingMidiPitch = 69.0f;
  float _trackingMultiplier = 1.0f;
  void setTrackingBase(float hz) {
    if (isfinite(hz) && hz >= 0.0f) _trackingBase = hz;
  }
  bool setTrackingAmount(float value) {
    if (!isfinite(value)) return false;
    if (value < -1.0f) value = -1.0f;
    if (value > 1.0f) value = 1.0f;
    if (_trackingAmount == value) return false;
    _trackingAmount = value;
    updateTrackingMultiplier();
    return true;
  }
  bool setTrackingPitch(int pitch) {
    if (pitch < 0) pitch = 0;
    if (pitch > 127) pitch = 127;
    if (_trackingMidiPitch == (float)pitch) return false;
    _trackingMidiPitch = (float)pitch;
    updateTrackingMultiplier();
    return true;
  }
  bool setTrackingFrequency(float hz) {
    if (!isfinite(hz) || hz <= 0.0f) return false;
    float pitch = 69.0f + 12.0f * (log2f(hz) - log2f(440.0f));
    if (_trackingMidiPitch == pitch) return false;
    _trackingMidiPitch = pitch;
    updateTrackingMultiplier();
    return true;
  }
  float trackedFrequency() const {
    float result = _trackingBase * _trackingMultiplier;
    return isfinite(result) ? result : 3.402823466e38f;
  }
  void updateTrackingMultiplier() {
    float exponent = (_trackingMidiPitch - 69.0f) * _trackingAmount * (1.0f / 12.0f);
    if (exponent > 100.0f) exponent = 100.0f;
    if (exponent < -100.0f) exponent = -100.0f;
    _trackingMultiplier = _trackingAmount == 0.0f ? 1.0f : exp2f(exponent);
  }
  bool _pitchTrackingAutoApply = true;
  bool _pitchTrackingApplying = false;
  bool _pitchTrackingUsesNormalised = false;
  void applyPitchTracking() {
    if (!_pitchTrackingAutoApply) return;
    _pitchTrackingApplying = true;
    if (_pitchTrackingUsesNormalised) setNormalisedCutoff(_normalisedCutoff);
    else setFreq((int)fminf((float)(SAMPLE_RATE * 0.195f), trackedFrequency()));
    _pitchTrackingApplying = false;
  }

  #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
  std::atomic<bool> _resetPending{false};
  uint32_t _renderSequence = UINT32_MAX;
  std::atomic<uint32_t> _coefficientSequence{0};
  std::atomic<uint32_t> _coefficientReadFallbacks{0};
  int32_t _renderF = 0, _renderFeedback = 0, _renderGain = 32768;
  #endif
  int16_t prevOutput_ = 0;  // Last output for lock-miss fallback

  // Sample state is owned by the audio renderer.
  volatile int32_t low = 0;
  volatile int32_t band = 0;
  volatile int32_t high = 0;
  volatile int32_t notch = 0;
  int32_t allpassPrevIn = 0;
  int32_t allpassPrevOut = 0;
  int32_t simplePrev = 0;
  int32_t maxFreq = SAMPLE_RATE * 0.195f;
  int32_t freq = 0;
  float _normalisedCutoff = 0.0f;  // Stored normalized cutoff (0.0-1.0)

  // Fixed-point coefficients (15-bit, 32768 = 1.0)
  int32_t fInt = 32768;
  int32_t qInt = 0;
  int32_t fbInt = 0;
  int32_t gainCompInt = 32768;  // Resonance-dependent gain compensation

  // Filter state as 15-bit fixed-point (scaled by 32768)
  // Sample state is owned by the audio renderer.
  volatile int32_t buf0 = 0;
  volatile int32_t buf1 = 0;

  // DC blocker state (15-bit fixed-point)
  int32_t dcPrev = 0;
  int32_t dcOut = 0;


  static inline int32_t feedbackForFrequency(int32_t q, int32_t f) {
    return q + ((int64_t)q * (32768 - f) >> 15);
  }

  inline int32_t loadF() const {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    return __atomic_load_n(&fInt, __ATOMIC_RELAXED);
    #else
    return fInt;
    #endif
  }

  inline int32_t loadQ() const {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    return __atomic_load_n(&qInt, __ATOMIC_RELAXED);
    #else
    return qInt;
    #endif
  }

  inline int32_t loadGainComp() const {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    return __atomic_load_n(&gainCompInt, __ATOMIC_RELAXED);
    #else
    return gainCompInt;
    #endif
  }

  inline void publishCoefficients(int32_t f, int32_t q, int32_t feedback,
                                  int32_t gainComp) {
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    _coefficientSequence.fetch_add(1, std::memory_order_acq_rel);
    __atomic_store_n(&fInt, f, __ATOMIC_RELAXED);
    __atomic_store_n(&qInt, q, __ATOMIC_RELAXED);
    __atomic_store_n(&fbInt, feedback, __ATOMIC_RELAXED);
    __atomic_store_n(&gainCompInt, gainComp, __ATOMIC_RELAXED);
    _coefficientSequence.fetch_add(1, std::memory_order_release);
    #else
    fInt = f;
    qInt = q;
    fbInt = feedback;
    gainCompInt = gainComp;
    #endif
  }

  /** Integer-only core filter calculation
   *  All arithmetic in 15-bit fixed-point (32768 = 1.0)
   *  Input expected in range -32767 to 32767, treated as -1.0 to 1.0
   */
  #if defined(IRAM_ATTR)
  __attribute__((always_inline))
  #endif
  inline void calcFilter(int32_t input) {
    // Cache coefficients atomically to prevent race conditions with setFreq()/setRes()
    // This ensures we use a consistent set of coefficients for the entire sample
    int32_t cached_fInt, cached_fbInt, cached_gainCompInt;
    #if defined(ESP32) || defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_RP2040)
    // Only the audio renderer owns the cached coefficients and filter state.
    // The unchanged fast path needs just one acquire load.
    const uint32_t sequence = _coefficientSequence.load(std::memory_order_relaxed);
    if (sequence != _renderSequence || (sequence & 1U)) {
      bool accepted = false;
      for (uint8_t attempt = 0; attempt < 2; ++attempt) {
        uint32_t before = _coefficientSequence.load(std::memory_order_acquire);
        if (before & 1U) continue;
        int32_t f = __atomic_load_n(&fInt, __ATOMIC_RELAXED);
        int32_t feedback = __atomic_load_n(&fbInt, __ATOMIC_RELAXED);
        int32_t gain = __atomic_load_n(&gainCompInt, __ATOMIC_RELAXED);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (before == _coefficientSequence.load(std::memory_order_acquire)) {
          _renderF = f;
          _renderFeedback = feedback;
          _renderGain = gain;
          _renderSequence = before;
          accepted = true;
          break;
        }
      }
      if (!accepted) _coefficientReadFallbacks.fetch_add(1, std::memory_order_relaxed);
    }
    cached_fInt = _renderF;
    cached_fbInt = _renderFeedback;
    cached_gainCompInt = _renderGain;
    #else
    cached_fInt = fInt;
    cached_fbInt = fbInt;
    cached_gainCompInt = gainCompInt;
    #endif

    calcFilterWithCoefficients(input, cached_fInt, cached_fbInt, cached_gainCompInt);
  }

  inline void calcFilterWithCoefficients(int32_t input, int32_t cached_fInt,
                                         int32_t cached_fbInt, int32_t cached_gainCompInt) {
    applyPendingReset();
    int32_t in;
    if (cached_fbInt == 0 && cached_gainCompInt == 32768 &&
        cached_fInt >= 0 && cached_fInt <= 32768 &&
        buf0 >= -32768 && buf0 <= 32767 && buf1 >= -32768 && buf1 <= 32767) {
      // With zero resonance this is two cascaded one-pole lowpasses. They
      // stay within the signed input range, so 32-bit products are safe.
      in = input;
      buf0 += (cached_fInt * (in - buf0)) >> 15;
      buf1 += (cached_fInt * (buf0 - buf1)) >> 15;
    } else {
      // Resonant or previously resonant state needs the wider products.
      in = ((int64_t)input * cached_gainCompInt) >> 15;
      const int32_t diff01 = buf0 - buf1;
      const int32_t fbTerm = ((int64_t)cached_fbInt * diff01) >> 15;
      const int32_t innerSum = in - buf0 + fbTerm;
      buf0 += ((int64_t)cached_fInt * innerSum) >> 15;
      buf1 += ((int64_t)cached_fInt * (buf0 - buf1)) >> 15;

      // Retain headroom for resonance peaks while preventing overflow.
      const int32_t LIMIT = 32767 * 8;
      if (buf0 > LIMIT) buf0 = LIMIT;
      else if (buf0 < -LIMIT) buf0 = -LIMIT;
      if (buf1 > LIMIT) buf1 = LIMIT;
      else if (buf1 < -LIMIT) buf1 = -LIMIT;
    }

    // Calculate outputs (already in audio range)
    low = buf1;
    high = in - buf0;
    band = buf0 - buf1;
    notch = in - buf0 + buf1;
  }
};

#endif /* SVF2_H_ */
