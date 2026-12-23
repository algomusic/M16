/*
 * FX.h
 *
 * A class of various DSP effects
 *
 * by Andrew R. Brown 2021
 *
 * This file is part of the M16 audio library 
 * Inspired by the Mozzi audio library by Tim Barrass 2012
 *
 * M16 is licensed under a Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International License.
 */

#ifndef FX_H_
#define FX_H_

#include <stdint.h>
#include "Del.h"
#include "Osc.h"
#include "All.h"
#include "SVF.h"
#include "EMA.h"

#if IS_RP2040()
  #include "pico/mutex.h"
#endif

class FX {

  private:
    uint8_t runglerRegister = 0;
    uint8_t runglerOutput = 0;
    bool runglerClockHigh = false;

    static inline uint8_t runglerDac(uint8_t pattern) {
      const uint8_t level = ((pattern >> 3) & 4)
                          | ((pattern >> 5) & 2)
                          | (pattern >> 7);
      static const uint8_t levels[8] = {0, 36, 73, 109, 146, 182, 219, 255};
      return levels[level];
    }

    // Positive half of 38000 * atan(input * MAX_16_INV), sampled every 64.
    // The output reaches 16-bit full scale at input 38272.
    static const uint16_t* softClipAtanTable() {
      static const uint16_t table[599] = {
      0, 74, 148, 222, 296, 371, 445, 519, 593, 667, 742, 816, 890, 964, 1038, 1113,
      1187, 1261, 1335, 1409, 1483, 1557, 1631, 1706, 1780, 1854, 1928, 2002, 2076, 2150, 2224, 2298,
      2372, 2446, 2519, 2593, 2667, 2741, 2815, 2889, 2962, 3036, 3110, 3184, 3257, 3331, 3405, 3478,
      3552, 3625, 3699, 3773, 3846, 3919, 3993, 4066, 4140, 4213, 4286, 4360, 4433, 4506, 4579, 4652,
      4725, 4798, 4871, 4944, 5017, 5090, 5163, 5236, 5309, 5382, 5454, 5527, 5600, 5672, 5745, 5817,
      5890, 5962, 6035, 6107, 6179, 6252, 6324, 6396, 6468, 6540, 6612, 6684, 6756, 6828, 6900, 6972,
      7043, 7115, 7187, 7258, 7330, 7401, 7473, 7544, 7615, 7686, 7758, 7829, 7900, 7971, 8042, 8113,
      8184, 8255, 8325, 8396, 8467, 8537, 8608, 8678, 8749, 8819, 8889, 8959, 9029, 9100, 9170, 9240,
      9309, 9379, 9449, 9519, 9588, 9658, 9727, 9797, 9866, 9935, 10005, 10074, 10143, 10212, 10281, 10350,
      10419, 10487, 10556, 10625, 10693, 10762, 10830, 10898, 10967, 11035, 11103, 11171, 11239, 11307, 11375, 11442,
      11510, 11578, 11645, 11713, 11780, 11847, 11914, 11981, 12049, 12115, 12182, 12249, 12316, 12383, 12449, 12516,
      12582, 12648, 12715, 12781, 12847, 12913, 12979, 13045, 13111, 13176, 13242, 13307, 13373, 13438, 13503, 13569,
      13634, 13699, 13764, 13829, 13893, 13958, 14023, 14087, 14152, 14216, 14280, 14344, 14409, 14473, 14537, 14600,
      14664, 14728, 14791, 14855, 14918, 14982, 15045, 15108, 15171, 15234, 15297, 15360, 15422, 15485, 15547, 15610,
      15672, 15734, 15797, 15859, 15921, 15983, 16044, 16106, 16168, 16229, 16291, 16352, 16413, 16474, 16536, 16597,
      16657, 16718, 16779, 16840, 16900, 16961, 17021, 17081, 17141, 17201, 17261, 17321, 17381, 17441, 17500, 17560,
      17619, 17679, 17738, 17797, 17856, 17915, 17974, 18033, 18091, 18150, 18208, 18267, 18325, 18383, 18441, 18500,
      18557, 18615, 18673, 18731, 18788, 18846, 18903, 18960, 19018, 19075, 19132, 19189, 19245, 19302, 19359, 19415,
      19472, 19528, 19584, 19640, 19696, 19752, 19808, 19864, 19920, 19975, 20031, 20086, 20141, 20197, 20252, 20307,
      20362, 20416, 20471, 20526, 20580, 20635, 20689, 20743, 20798, 20852, 20906, 20960, 21013, 21067, 21121, 21174,
      21228, 21281, 21334, 21387, 21440, 21493, 21546, 21599, 21652, 21704, 21757, 21809, 21861, 21914, 21966, 22018,
      22070, 22121, 22173, 22225, 22276, 22328, 22379, 22431, 22482, 22533, 22584, 22635, 22685, 22736, 22787, 22837,
      22888, 22938, 22988, 23039, 23089, 23139, 23189, 23238, 23288, 23338, 23387, 23437, 23486, 23535, 23584, 23634,
      23683, 23731, 23780, 23829, 23878, 23926, 23975, 24023, 24071, 24119, 24167, 24215, 24263, 24311, 24359, 24406,
      24454, 24501, 24549, 24596, 24643, 24690, 24737, 24784, 24831, 24878, 24925, 24971, 25018, 25064, 25110, 25157,
      25203, 25249, 25295, 25341, 25386, 25432, 25478, 25523, 25569, 25614, 25659, 25704, 25749, 25794, 25839, 25884,
      25929, 25974, 26018, 26063, 26107, 26151, 26196, 26240, 26284, 26328, 26372, 26416, 26459, 26503, 26547, 26590,
      26633, 26677, 26720, 26763, 26806, 26849, 26892, 26935, 26978, 27020, 27063, 27105, 27148, 27190, 27232, 27274,
      27317, 27359, 27400, 27442, 27484, 27526, 27567, 27609, 27650, 27692, 27733, 27774, 27815, 27856, 27897, 27938,
      27979, 28019, 28060, 28101, 28141, 28182, 28222, 28262, 28302, 28342, 28382, 28422, 28462, 28502, 28542, 28581,
      28621, 28660, 28700, 28739, 28778, 28817, 28856, 28895, 28934, 28973, 29012, 29051, 29089, 29128, 29166, 29205,
      29243, 29281, 29319, 29358, 29396, 29434, 29471, 29509, 29547, 29585, 29622, 29660, 29697, 29734, 29772, 29809,
      29846, 29883, 29920, 29957, 29994, 30031, 30067, 30104, 30141, 30177, 30214, 30250, 30286, 30322, 30359, 30395,
      30431, 30467, 30503, 30538, 30574, 30610, 30645, 30681, 30716, 30752, 30787, 30822, 30857, 30892, 30927, 30962,
      30997, 31032, 31067, 31102, 31136, 31171, 31205, 31240, 31274, 31308, 31343, 31377, 31411, 31445, 31479, 31513,
      31546, 31580, 31614, 31648, 31681, 31715, 31748, 31781, 31815, 31848, 31881, 31914, 31947, 31980, 32013, 32046,
      32079, 32112, 32144, 32177, 32209, 32242, 32274, 32307, 32339, 32371, 32403, 32435, 32467, 32499, 32531, 32563,
      32595, 32627, 32658, 32690, 32721, 32753, 32767,
      };
      return table;
    }

    static inline int16_t softClipAtanLookup(int32_t scaledInput) {
      const bool negative = scaledInput < 0;
      uint32_t magnitude = negative
          ? (uint32_t)(-(int64_t)scaledInput) : (uint32_t)scaledInput;
      if (magnitude >= 38272U)
        return negative ? MIN_16 : MAX_16;

      const uint16_t index = (uint16_t)(magnitude >> 6);
      const int32_t fraction = (int32_t)(magnitude & 63U);
      const uint16_t* table = softClipAtanTable();
      const int32_t difference = (int32_t)table[index + 1] - table[index];
      const int32_t output = table[index] + ((difference * fraction) >> 6);
      return negative ? (int16_t)-output : (int16_t)output;
    }

  public:

    /** Constructor. */
    FX() {}

    /** Reset Rungler history to an eight-bit starting pattern (default zero).
     * A mixed pattern gives more varied XOR loops at integer oscillator ratios.
     * The held output immediately reflects the seed, and clock history is low.
     * Call before audioStart(), or from the Rungler's audio owner.
     */
    void resetRungler(uint8_t seed = 0) {
      runglerRegister = seed;
      runglerOutput = runglerDac(seed);
      runglerClockHigh = false;
    }

    /** Clocked Rungler: pass the current data and clock oscillator samples.
     * Positive samples are logic 1; zero/negative samples are logic 0.
     * On each low-to-high clock edge, XOR data with the old cell 8, then
     * shift it into cell 1. Cells 6/7/8 have DAC weights 4/2/1, respectively.
     * Return the held uint8_t value: 0, 36, 73, 109, 146, 182, 219 or 255.
     * The register starts at zero; an initially positive clock clocks once.
     * Call once per sample, from one owner, using one FX instance per Rungler.
     * This processes sampled edges, without sub-sample timing or pitch feedback.
     * Reference: pereamengual.github.io/acmc-2026-rungler/lab/
     */
    inline uint8_t rungler(int16_t dataSample, int16_t clockSample) {
      const bool clockHigh = clockSample > 0;
      if (clockHigh && !runglerClockHigh) {
        const uint8_t data = (dataSample > 0) ^ (runglerRegister >> 7);
        runglerRegister = (uint8_t)((runglerRegister << 1) | data);
        runglerOutput = runglerDac(runglerRegister);
      }
      runglerClockHigh = clockHigh;
      return runglerOutput;
    }

    /** Wave Folding
    *  Fold clipped values
    *  Pass in a signal and an amount to multiply its value by
    * @param sample_in The next sample value
    * @param amount The degree of amplifcation which is then folded; 1.0 +
    */
    inline
    int16_t waveFold(int32_t sample_in, float amount) {
      if (amount <= 1) return sample_in;
      sample_in *= amount;
      while(abs(sample_in) > MAX_16) {
        if (sample_in > 0) sample_in = MAX_16 - (sample_in + MIN_16);
        if (sample_in <= 0) sample_in = MIN_16 - (sample_in + MAX_16);
      }
      return clip16(sample_in);
    }

    /** Fold only values that exceed the signed 16-bit audio range.
     * In-range samples pass unchanged; overrange 32-bit sums reflect at each
     * 16-bit boundary without applying extra gain before the fold.
     */
    inline int16_t waveFoldOverrange(int32_t sample_in) {
      const int64_t range = (int64_t)MAX_16 - MIN_16;
      const int64_t period = range * 2;
      int64_t folded = ((int64_t)sample_in - MIN_16) % period;
      if (folded < 0) folded += period;
      if (folded > range) folded = period - folded;
      return clip16((int32_t)(MIN_16 + folded));
    }

    /** Ring modulation with a dry/wet control.
     * @param carrier Signal being modulated.
     * @param modulator Modulating signal, normalized to the int16 range.
     * @param wetLevel Wet amount from 0 (unchanged carrier) to 1024 (full ring mod).
     */
    inline int16_t ringMod(int16_t carrier, int16_t modulator, uint16_t wetLevel = 1024) {
      if (wetLevel == 0) return carrier;
      if (wetLevel > 1024) wetLevel = 1024;
      int32_t ringSample = (static_cast<int32_t>(carrier) * modulator) >> 15;
      int32_t mixed = (static_cast<int32_t>(carrier) * (1024 - wetLevel) +
                       ringSample * wetLevel) >> 10;
      return clip16(mixed);
    }

    /** Trigger history for one oscillator-sync master/slave pair. */
    struct OscSyncState {
      int16_t previousMaster = 0;
      bool comparatorArmed = false;
      uint32_t previousMasterPhase = 0;
      bool phaseInitialized = false;
    };

    /** Sample-based hard sync for a master that is not an Osc object.
     * Arm only after a sufficiently negative master sample, then detect its
     * rising zero crossing. Linear crossing interpolation compensates for the
     * reset taking effect at the next sample. Osc masters should use the
     * phase-wrap overload below, which is independent of waveform shape.
     * Call after rendering sample_in, from the slave's audio task.
     */
    /** @param amount Zero disables sync; any positive value enables hard sync.
     * Kept as float for compatibility with existing callers.
     */
    inline int16_t hardSync(int16_t sample_in, int16_t sync_in, Osc& slave,
                           OscSyncState& state, float amount = 1.0f) {
      const int16_t previous = state.previousMaster;
      state.previousMaster = sync_in;
      if (amount <= 0.0f) {
        state.comparatorArmed = false;
        return sample_in;
      }
      constexpr int16_t hysteresis = MAX_16 / 64;
      if (sync_in <= -hysteresis) state.comparatorArmed = true;
      const bool risingCrossing = state.comparatorArmed && previous < 0 && sync_in >= 0;
      if (risingCrossing) {
        state.comparatorArmed = false;
        const int32_t span = (int32_t)sync_in - previous;
        const float crossingFraction = span > 0 ? (float)(-previous) / span : 1.0f;
        const float elapsedSamples = 2.0f - crossingFraction;
        slave.setPhaseRaw((uint32_t)(elapsedSamples * slave.getPhaseIncrementRaw()));
      }
      return sample_in;
    }

    /** Hard sync using an Osc master's phase wrap rather than its samples.
     * Call after both oscillators render the current sample, from the same
     * audio task. The master phase then represents the next sample. Its
     * post-wrap overshoot gives the fractional time since the reset; advance
     * the slave by the corresponding fraction of its own increment so its
     * next sample is at the correct phase.
     * @param sample_in Current slave sample, returned unchanged.
     * @param state Reset phaseInitialized when the master route changes.
     * @param resetPhase Optional fixed phase offset in cycles (0.0 to 1.0).
     */
    inline int16_t oscSync(int16_t sample_in, Osc& master, Osc& slave,
                           OscSyncState& state, float resetPhase = 0.0f) {
      const uint32_t masterPhase = master.getPhaseRaw();
      if (&master == &slave || !state.phaseInitialized) {
        state.previousMasterPhase = masterPhase;
        state.phaseInitialized = true;
        return sample_in;
      }
      const bool wrapped = masterPhase < state.previousMasterPhase;
      state.previousMasterPhase = masterPhase;
      if (wrapped) {
        const uint32_t masterIncrement = master.getPhaseIncrementRaw();
        if (masterIncrement != 0) {
          const uint32_t slaveIncrement = slave.getPhaseIncrementRaw();
          uint32_t target = (uint32_t)(((uint64_t)masterPhase * slaveIncrement +
                                        masterIncrement / 2) / masterIncrement);
          if (resetPhase > 0.0f && resetPhase < 1.0f) {
            target += (uint32_t)(resetPhase * (TABLE_SIZE << 16));
          }
          slave.setPhaseRaw(target);
        }
      }
      return sample_in;
    }

    // clip16() in M16.h does hard clipping

    /* Soft Clipping default
    * Distort sound based on input level and depth amount
    * Pass in a signal and depth amount.
    * Output level can vary, so best to mix with original signal.
    * @param sample_in The next sample value
    * @param amount The degree of clipping to be applied - 1 to 400 is a reasonable range
    * From amount of 1.0 (neutral) upward to about 25.0
    */
    inline
    int16_t softClip(int32_t sample_in, float amount) {
      return softClipTube(sample_in, amount);
    }

    /** Transparent threshold-based soft limiter.
     * Samples below the threshold pass through unchanged. Above it, a quadratic
     * knee starts with unity slope and gradually flattens to full scale, avoiding
     * the continuous coloration of the saturation-oriented softClip methods.
     * The knee reaches full scale at threshold + 2 * remaining headroom; larger
     * overloads remain limited without foldback.
     * @param sample_in Input sample; may exceed the 16-bit output range.
     * @param threshold Linear-region limit from 0.0 to 1.0 (default 0.85).
     */
    inline
    int16_t softLimit(int32_t sample_in, float threshold = 0.85f) {
      // The standard knee is fixed. Use a bounded integer parabola so loud
      // samples do not incur a floating-point division on the audio thread.
      // Rounding the knee entrance to the nearest sample changes the legacy
      // result by at most one 16-bit sample unit.
      if (threshold == 0.85f) {
        constexpr uint32_t knee = (MAX_16 * 85 + 50) / 100;
        constexpr uint32_t headroom = MAX_16 - knee;
        constexpr uint32_t denominator = 4 * headroom;
        const bool negative = sample_in < 0;
        const uint32_t magnitude = negative ? 0u - (uint32_t)sample_in : (uint32_t)sample_in;
        if (magnitude <= knee) return (int16_t)sample_in;
        if (magnitude >= knee + 2 * headroom) return negative ? MIN_16 : MAX_16;
        const uint32_t delta = magnitude - knee;
        // Truncate the resulting positive magnitude, as in the float path.
        const int32_t limited = magnitude - (delta * delta + denominator - 1) / denominator;
        return (int16_t)(negative ? -limited : limited);
      }
      threshold = max(0.0f, min(1.0f, threshold));
      const float thresholdLevel = threshold * MAX_16;
      const float magnitude = (sample_in >= 0)
          ? (float)sample_in : -(float)sample_in;

      if (magnitude <= thresholdLevel) return (int16_t)sample_in;
      if (threshold >= 1.0f) return clip16(sample_in);

      const float headroom = MAX_16 - thresholdLevel;
      const float kneePosition = (magnitude - thresholdLevel) / headroom;
      float limitedMagnitude;
      if (kneePosition >= 2.0f) {
        limitedMagnitude = MAX_16;
      } else {
        // y = x - x^2/4 has slope 1 at the knee entrance and slope 0
        // where it reaches full scale (x=2).
        const float shaped = kneePosition - 0.25f * kneePosition * kneePosition;
        limitedMagnitude = thresholdLevel + headroom * shaped;
      }

      int32_t output = (int32_t)limitedMagnitude;
      if (sample_in < 0) output = -output;
      return (int16_t)output;
    }

    /** Broken parabolic saturator based on the Reaktor 5 Core Broken Par Sat.
     * The center section is linear; the positive and negative parabolas
     * saturate independently when symmetry is nonzero.
     * @param sample_in Input sample, with 16-bit full scale at MAX_16.
     * @param level Saturation level in normalized audio units (default 1.0).
     * @param hardness 0 = broad parabolic curve, 1 = hard clipping.
     * @param symmetry -1 = negative side only, 0 = symmetric, 1 = positive only.
     * @return Shaped sample, clipped to the signed 16-bit audio range.
     */
    inline int16_t brokenParSat(int32_t sample_in, float level = 1.0f,
                                float hardness = 0.5f, float symmetry = 0.0f) {
      level = max(0.0f, level);
      hardness = max(0.0f, min(1.0f, hardness));
      symmetry = max(-1.0f, min(1.0f, symmetry));

      const float sideLevel = level *
          (sample_in >= 0 ? 1.0f + symmetry : 1.0f - symmetry);
      if (sideLevel <= 0.0f) return 0;

      const float input = abs((float)sample_in) * (1.0f / MAX_16);
      const float linearEnd = sideLevel * hardness;
      float output;
      if (input <= linearEnd) {
        output = input;
      } else {
        const float curveRange = sideLevel - linearEnd;
        if (curveRange <= 0.0f || input - linearEnd >= 2.0f * curveRange) {
          output = sideLevel;
        } else {
          const float x = input - linearEnd;
          output = linearEnd + x * (1.0f - 0.25f * x / curveRange);
        }
      }

      const int32_t shaped = (int32_t)(output * MAX_16 + 0.5f);
      return (int16_t)clip16(sample_in < 0 ? -shaped : shaped);
    }

    /** Precomputed coefficients for repeated broken-parabolic saturation.
     *  Prepare at control rate with prepareBrokenParSat(), then pass the
     *  result to brokenParSatPrepared() for audio-rate processing.
     */
    struct BrokenParSatShape {
      struct Side {
        float ceiling = 0.0f;
        float linearEnd = 0.0f;
        float curveEnd = 0.0f;
        float curvature = 0.0f;
      };
      Side positive, negative;
    };

    static BrokenParSatShape prepareBrokenParSat(float level = 1.0f,
                                                   float hardness = 0.5f,
                                                   float symmetry = 0.0f) {
      if (!isfinite(level)) level = 0.0f;
      if (!isfinite(hardness)) hardness = 0.5f;
      if (!isfinite(symmetry)) symmetry = 0.0f;
      level = max(0.0f, level);
      hardness = max(0.0f, min(1.0f, hardness));
      symmetry = max(-1.0f, min(1.0f, symmetry));
      BrokenParSatShape shape;
      auto prepareSide = [hardness](float sideLevel) {
        BrokenParSatShape::Side side;
        side.ceiling = sideLevel * MAX_16;
        side.linearEnd = side.ceiling * hardness;
        const float range = side.ceiling - side.linearEnd;
        side.curveEnd = side.linearEnd + 2.0f * range;
        side.curvature = range > 0.0f ? 0.25f / range : 0.0f;
        return side;
      };
      shape.positive = prepareSide(level * (1.0f + symmetry));
      shape.negative = prepareSide(level * (1.0f - symmetry));
      return shape;
    }

    /** Same saturation curve with precomputed knees and reciprocal range.
     *  No per-sample parameter clamping or floating-point division.
     */
    inline int16_t brokenParSatPrepared(int32_t sample, const BrokenParSatShape& shape) {
      const BrokenParSatShape::Side& side = sample >= 0 ? shape.positive : shape.negative;
      if (side.ceiling <= 0.0f) return 0;
      const float magnitude = abs((float)sample);
      if (magnitude <= side.linearEnd) return clip16(sample);
      float output = side.ceiling;
      if (magnitude < side.curveEnd) {
        const float x = magnitude - side.linearEnd;
        output = magnitude - x * x * side.curvature;
      }
      const int32_t rounded = (int32_t)(min((float)MAX_16, output) + 0.5f);
      return (int16_t)(sample < 0 ? -rounded : rounded);
    }

    /** Soft Clipping (atan)
    * Distort sound based on input level and depth amount
    * Pass in a signal and depth amount.
    * Output level can vary, so best to mix with original signal.
    * @param sample_in The next sample value
    * @param amount The degree of clipping to be applied - 1 to 400 is a reasonable range
    * From amount of 1.0 (neutral) upward to about 2.0 for some compression to
    * about 3.0 for mild drive, to about 4 - 6 for noticiable overdrive, to 7 - 10 for distortion
    * Uses a 1,198-byte read-only lookup table with linear interpolation.
    */
    inline
    int16_t softClipAtan(int32_t sample_in, float amount) {
      if (amount == 1.0f) return softClipAtanLookup(sample_in);
      const float driven = (float)sample_in * amount;
      if (driven != driven) return 0;
      if (driven >= 38272.0f) return MAX_16;
      if (driven <= -38272.0f) return MIN_16;
      return softClipAtanLookup((int32_t)driven);
    }

    /** Compatibility method. The atan table is read-only and needs no setup.
     */
    void initSoftClipAtan1Table() {}

    /** Cubic Soft Clipping
    * Faster and brighter than atan soft clip.
    * Uses polynomial x - x³/6.75 which has a sharper knee, preserving more harmonics.
    * @param sample_in The next sample value
    * @param amount The degree of clipping, 1.0 (neutral) to ~10.0 (heavy distortion)
    */
    inline
    int16_t softClipCubic(int32_t sample_in, float amount) {
      float x = amount * sample_in * (float)MAX_16_INV;
      float out;
      if (x > 1.5f) out = 1.0f;
      else if (x < -1.5f) out = -1.0f;
      else out = x - (x * x * x) * 0.148148f; // x - x³/6.75
      return clip16((int32_t)(out * MAX_16));
    }

    /** Fast Tanh Soft Clipping
    * Balanced tone between warm and bright using Pade approximant.
    * ~5x faster than real tanh, smooth curve with good harmonic balance.
    * @param sample_in The next sample value
    * @param amount The degree of clipping, 1.0 (neutral) to ~10.0 (heavy distortion)
    */
    inline
    int16_t softClipTanh(int32_t sample_in, float amount) {
      float x = amount * sample_in * (float)MAX_16_INV;
      float x2 = x * x;
      float out = x * (27.0f + x2) / (27.0f + 9.0f * x2);
      return clip16((int32_t)(out * MAX_16));
    }

    /** Asymetric Plinky-style saturation using the active sigmoid curve in tables.h.
     * At amount 1.0 the signal is clean at three-quarter level. Increasing amount
     * blends in the driven curve and raises its output toward full scale.
     * Input is clamped to signed 16-bit range before applying drive.
     * @param sample_in The next sample value.
     * @param amount Saturation from 1.0 (clean, three-quarter level) to 8.0 (full drive). 
     *    Values outside this range are clamped.
     */
    inline int16_t softClipAsym(int32_t sample_in, float amount = 1.0f) {
      static const int16_t curve[257] = {
      -16109, -16110, -16111, -16112, -16114, -16115, -16116, -16116,
      -16117, -16118, -16119, -16119, -16120, -16120, -16120, -16120,
      -16120, -16120, -16120, -16120, -16119, -16118, -16117, -16116,
      -16115, -16113, -16112, -16110, -16108, -16105, -16102, -16099,
      -16096, -16092, -16088, -16084, -16079, -16074, -16068, -16062,
      -16056, -16049, -16041, -16033, -16024, -16014, -16004, -15993,
      -15981, -15969, -15955, -15940, -15925, -15908, -15891, -15872,
      -15851, -15830, -15807, -15782, -15756, -15728, -15698, -15666,
      -15632, -15596, -15558, -15517, -15474, -15428, -15379, -15327,
      -15272, -15213, -15151, -15085, -15015, -14941, -14862, -14778,
      -14690, -14596, -14497, -14392, -14281, -14164, -14040, -13909,
      -13771, -13626, -13472, -13311, -13140, -12961, -12773, -12575,
      -12367, -12149, -11921, -11682, -11432, -11170, -10897, -10613,
      -10316, -10007, -9687, -9354, -9009, -8651, -8282, -7900,
      -7507, -7102, -6686, -6259, -5822, -5374, -4918, -4452,
      -3979, -3498, -3011, -2518, -2020, -1518, -1014, -507,
      0, 507, 1014, 1519, 2020, 2518, 3011, 3499,
      3980, 4454, 4919, 5376, 5824, 6262, 6689, 7106,
      7511, 7905, 8287, 8657, 9015, 9361, 9694, 10016,
      10325, 10623, 10908, 11182, 11444, 11695, 11935, 12165,
      12384, 12592, 12791, 12981, 13161, 13332, 13495, 13650,
      13797, 13936, 14068, 14193, 14312, 14424, 14531, 14631,
      14726, 14816, 14901, 14982, 15058, 15130, 15197, 15261,
      15322, 15379, 15433, 15483, 15531, 15577, 15619, 15659,
      15697, 15733, 15767, 15799, 15829, 15858, 15884, 15910,
      15934, 15956, 15977, 15998, 16017, 16035, 16052, 16068,
      16083, 16097, 16111, 16124, 16136, 16147, 16158, 16169,
      16179, 16188, 16197, 16205, 16214, 16221, 16229, 16236,
      16242, 16249, 16255, 16261, 16266, 16272, 16277, 16282,
      16287, 16291, 16296, 16300, 16304, 16308, 16312, 16316,
      16319, 16323, 16326, 16330, 16333, 16336, 16340, 16343,
      16346, 16349, 16352, 16355, 16358, 16360, 16363, 16366,
      16369,
      };
      const int32_t input = clip16(sample_in);
      const int32_t dry = input * 3 / 4;
      if (!(amount > 1.0f)) return (int16_t)dry;
      if (amount > 8.0f) amount = 8.0f;
      const float saturation = (amount - 1.0f) * (1.0f / 7.0f);

      const int32_t driven = clip16((int32_t)(input * (1.0f + 3.0f * saturation)));
      const uint32_t position = (uint32_t)(driven + 32768);
      const uint32_t index = position >> 8;
      const int32_t delta = (int32_t)curve[index + 1] - curve[index];
      const int32_t fraction = (int32_t)(position & 255U);
      const int32_t shaped = curve[index] +
          (delta * fraction + (delta >= 0 ? 128 : -128)) / 256;
      const int32_t wet = shaped * 2;
      const int32_t mix = (int32_t)(saturation * 1024.0f + 0.5f);
      return (int16_t)((dry * (1024 - mix) + wet * mix + 512) >> 10);
    }

    /** Tube-Style Asymmetric Saturation
    * Emulates tube amplifier characteristics with asymmetric clipping.
    * Adds even harmonics for warmth with presence, not dull.
    * @param sample_in The next sample value
    * @param amount The degree of saturation, 1.0 (mild) to ~10.0 (heavy)
    */
    inline
    int16_t softClipTube(int32_t sample_in, float amount) {
      float x = amount * sample_in * (float)MAX_16_INV;
      float out;
      if (x >= 0) {
        // Fast exp approximation: e^x ≈ (1 + x/8)^8 for small x, else clamp
        float ex = (x > 4.0f) ? 0.0f : fastExpNeg(x);
        out = 1.0f - ex;
      } else {
        float ex = (x < -4.0f) ? 0.0f : fastExpNeg(-x);
        out = ex - 1.0f;
      }
      return clip16((int32_t)(out * MAX_16));
    }

    /** Soft Clipping
    * Warm approximation of tube saturation.
    * Uses rational function: out = x * T / (T + |x|) where T = 32768
    * Float division is optimal on ESP32-S3 (hardware FPU, no hardware int divider)
    * and compiles correctly on all platforms.
    * @param sample_in The next sample value
    * @param amount The drive amount as integer, 1024 = unity, 2048 = 2x drive, etc.
    *               Useful range: 1024 (mild) to 10240 (heavy distortion)
    */
    inline
    int16_t softClipInt(int32_t sample_in, int32_t amount) {
      // Scale input by amount (amount is 10-bit fixed point, 1024 = 1.0)
      int64_t scaled = ((int64_t)sample_in * amount) >> 10;
      if (scaled > 98304) scaled = 98304;
      else if (scaled < -98304) scaled = -98304;
      int32_t x = (int32_t)scaled;

      // Rational soft clip: out = x * T / (T + |x|), T = 32768
      int32_t absX = (x >= 0) ? x : -x;
      float invDenom = 32768.0f / (32768.0f + (float)absX);
      int32_t out = (int32_t)((float)x * invDenom);

      // Final clamp to valid 16-bit range
      if (out > MAX_16) out = MAX_16;
      else if (out < MIN_16) out = MIN_16;

      return (int16_t)out;
    }

    /** Foldback Soft Clipping
    * Folds the waveform back instead of clipping, creating bright harmonics.
    * More aggressive/synth-like character than traditional soft clip.
    * @param sample_in The next sample value
    * @param amount The degree of folding, 1.0 (neutral) to ~4.0 (heavy fold)
    */
    inline
    int16_t softClipFold(int32_t sample_in, float amount) {
      float x = amount * sample_in * (float)MAX_16_INV;
      // Single fold at ±1 threshold
      if (x > 1.0f) x = 2.0f - x;
      else if (x < -1.0f) x = -2.0f - x;
      // Clamp result in case of extreme values
      if (x > 1.0f) x = 1.0f;
      else if (x < -1.0f) x = -1.0f;
      return (int16_t)(x * MAX_16);
    }

    /** Bit Crusher
    * Reduces bit depth for lo-fi digital distortion effect.
    * Quantizes the sample to fewer bits, creating stepped/grainy artifacts.
    * @param sample_in The next sample value
    * @param bits Bit depth from 1 (extreme) to 16 (clean). Typical range 4-12.
    */
    inline
    int16_t bitCrush(int32_t sample_in, int bits) {
      if (bits >= 16) return clip16(sample_in);
      if (bits < 1) bits = 1;
      int shift = 16 - bits;
      // Add half-step offset before truncation for rounding (reduces DC offset)
      int32_t halfStep = 1 << (shift - 1);
      // Quantize by shifting right then left (truncates lower bits)
      int32_t out = ((sample_in + halfStep) >> shift) << shift;
      return clip16(out);
    }

    /** Bit Crusher with Sample Rate Reduction
    * Combines bit depth reduction with sample-and-hold for classic lo-fi sound.
    * @param sample_in The next sample value
    * @param bits Bit depth from 1 (extreme) to 16 (clean). Typical range 4-12.
    * @param holdSamples Number of samples to hold (1 = no reduction, higher = more aliasing)
    *                    Values 1-16 typical. Creates staircase/aliasing artifacts.
    */
    inline
    int16_t bitCrush(int32_t sample_in, int bits, int holdSamples) {
      // Sample rate reduction via sample-and-hold
      if (holdSamples > 1) {
        crushHoldCounter++;
        if (crushHoldCounter >= holdSamples) {
          crushHoldCounter = 0;
          crushHoldValue = bitCrush(sample_in, bits);
        }
        return crushHoldValue;
      }
      return bitCrush(sample_in, bits);
    }

    /** Bit Crusher (float interface)
    * Reduces bit depth for lo-fi digital distortion effect.
    * @param sample_in The next sample value
    * @param amount Crush amount from 0.0 (clean) to 1.0 (extreme, ~2 bits)
    *               Maps logarithmically for more usable range in the middle.
    */
    inline
    int16_t bitCrushF(int32_t sample_in, float amount) {
      amount = max(0.0f, min(1.0f, amount));
      // Map 0-1 to 16-2 bits with curve for better control in sweet spot
      // amount=0 -> 16 bits, amount=0.5 -> ~6 bits, amount=1.0 -> 2 bits
      int bits = 16 - (int)(amount * amount * 14.0f);
      return bitCrush(sample_in, bits);
    }

    /** Overdrive
    * Distort sound based on input level and depth amount
    * Pass in a signal and depth amount.
    * Output level can vary, so best to mix with original signal.
    * @param sample_in The next sample value
    * @param amount The degree of clipping to be applied, from 1 to 4 is a reasonable range
    * Amounts less than 1.0 (neutral) will reduce the signal
    */
    inline
    int16_t overdrive(int32_t sample_in, float amount) {
      // filter input
      aveFilter.setFreq(10000); // htz approx 1/4 of sample rate
      sample_in = aveFilter.next(sample_in);
      amount *= 0.72; // scale so 1.0 is neutral
      // clipper
      sample_in = sample_in * amount;
      float sample = sample_in * MAX_16_INV * amount;
      float absSampIn = abs(sample);
      float clippedSampIn = (sample > 0) ? 1.0f : -1.0f;
      float clipOut = 0;
      float thresh = 0.33; //10922; //MAX_16 * 0.33;
      
      if (absSampIn < thresh) {
        clipOut = 2.0f * sample;
      } else if (absSampIn < 2 * thresh) {
        clipOut = clippedSampIn * (3.0f - (2.0f - 3.0f * absSampIn) * (2.0f - 3.0f * absSampIn)) / 3.0f;
      } else {
        clipOut = clippedSampIn;
      }
      return clip16(clipOut * MAX_16);
    }

    /** Set transparent compression parameters (call when parameters change, not every sample)
    *  @param threshold is the threshold value between 0.0 and 1.0
    *  @param ratio is the ratio value, > 1.0, typically 2 to 4
    *  @param attackMs detector attack time in milliseconds
    *  @param releaseMs detector release time in milliseconds
    *  @param makeupGain explicit output gain; defaults to transparent unity
    */
    inline
    void setCompression(float threshold, float ratio, float attackMs = 5.0f,
                        float releaseMs = 100.0f, float makeupGain = 1.0f) {
      compThreshold = max(0.0f, min(1.0f, threshold));
      compRatio = max(1.0f, ratio);
      compThreshInt = (int32_t)(compThreshold * MAX_16 + 0.5f);
      compInvRatioQ16 = (uint32_t)((1.0f / compRatio) * 65536.0f + 0.5f);
      compMakeupGain = max(0.0f, min(4.0f, makeupGain));
      compMakeupGainQ16 = (uint32_t)(compMakeupGain * 65536.0f + 0.5f);
      // Calculate envelope coefficients from time constants
      // coeff = exp(-1 / (time_seconds * sample_rate))
      float attackSamples = attackMs * 0.001f * SAMPLE_RATE;
      float releaseSamples = releaseMs * 0.001f * SAMPLE_RATE;
      compAttackCoeff = attackSamples > 0 ? fastExpNeg(1.0f / attackSamples) : 0.0f;
      compReleaseCoeff = releaseSamples > 0 ? fastExpNeg(1.0f / releaseSamples) : 0.0f;
      compOneMinusAttack = 1.0f - compAttackCoeff;
      compOneMinusRelease = 1.0f - compReleaseCoeff;
      compAttackStepQ24 = (uint32_t)(compOneMinusAttack * 16777216.0f + 0.5f);
      compReleaseStepQ24 = (uint32_t)(compOneMinusRelease * 16777216.0f + 0.5f);
    }

    /** Transparent mono peak compressor.
    * Uses a smoothed peak detector, applies no automatic makeup gain, and
    * returns int32_t without hard clipping so a limiter can safely follow it.
    *  @param sample is the input sample value
    *  Call setCompression() first to set threshold, ratio, attack and release times
    */
    inline
    int32_t compression(int32_t sample) {
      return processCompressionSample(sample, compEnvelopeQ8);
    }

    /** Left channel compressor with independent envelope state
    *  @param sample is the input sample value
    *  Call setCompression() first to set threshold, ratio, attack and release times
    */
    inline
    int32_t compressionL(int32_t sample) {
      return processCompressionSample(sample, compEnvelopeLQ8);
    }

    /** Right channel compressor with independent envelope state
    *  @param sample is the input sample value
    *  Call setCompression() first to set threshold, ratio, attack and release times
    */
    inline
    int32_t compressionR(int32_t sample) {
      return processCompressionSample(sample, compEnvelopeRQ8);
    }

    /** Stereo-linked transparent compressor. The louder channel drives one
     * detector and the same gain is applied to both channels, preserving image.
     */
    inline
    void compressionStereo(int32_t inputL, int32_t inputR,
                           int32_t &outputL, int32_t &outputR) {
      int32_t magnitudeL = compressionMagnitude(inputL);
      int32_t magnitudeR = compressionMagnitude(inputR);
      int32_t magnitude = max(magnitudeL, magnitudeR);
      updateCompressionDetectorInt(magnitude, compEnvelopeStereoQ8);
      uint32_t gainQ16 = compressionGainQ16(compEnvelopeStereoQ8);
      outputL = safeCompressionScaleInt(inputL, gainQ16);
      outputR = safeCompressionScaleInt(inputR, gainQ16);
    }

    /** Compressor with gain compensation (legacy version - parameters computed every sample)
    *  @param sample is the input sample value
    *  @param threshold is the threshold value between 0.0 and 1.0
    *  @param ratio is the ratio value, > 1.0, typically 2 to 4
    */
    inline
    int16_t compression(int32_t sample, float threshold, float ratio) {
      int16_t thresh = threshold * MAX_16;
      float invRatio = 1.0f / ratio;
      float gainCompensationRatio = 1.0f + (1.0f - threshold * (1.0f + 1.0f * invRatio));
      if (sample >= thresh || sample <= -thresh) {
          int32_t compressed_sample;
          if (sample > 0) {
              compressed_sample = (int32_t)((sample - thresh) * invRatio + thresh);
              if (compressed_sample > MAX_16) compressed_sample = MAX_16;
          } else {
              compressed_sample = (int32_t)((sample + thresh) * invRatio - thresh);
              if (compressed_sample < MIN_16) compressed_sample = MIN_16;
          }
          return compressed_sample * gainCompensationRatio;
      }
      return sample * gainCompensationRatio;
    }    

    /** Update the wave shaping table
  	* @param TABLE_NAME is the name of the array. Filled with 16bit values.
    * @param tableSize the length in samples, typically a power of 2.
    * Size of TABLE_SIZE is suggested, smaller or larger bit sizes will reduce or increase resolution.
  	*/
    inline
    void setShapeTable(int16_t * TABLE_NAME, int tableSize) {
      if (!TABLE_NAME || !prepareShapeTable(tableSize)) return;
      memcpy(shapeTable, TABLE_NAME, shapeTableSize * sizeof(int16_t));
      waveShaperStepInc = 65537.0 / shapeTableSize;
      waveShaperStepIncInv = 1.0f / waveShaperStepInc;
    }

    /** Wave Shaper
    * Distorts wave input by wave shaping function
    * Shaping wave is, like osc wavetables, WAVE_TABLE wide from MIN_16 to MAX_16 values
    * @sample_in is the input sample value from the carrier wave
    * @amount is the degree of distortion, from 0.0 to 1.0
    */
    inline
    int16_t waveShaper(int16_t sample_in, float amount) {
      if (!shapeTable || shapeTableSize <= 0) return sample_in;
      int index = sample_in;
      if (shapeTableSize > 0) index = min(shapeTableSize-1, (int)max(0.0f, (sample_in + MAX_16) * waveShaperStepIncInv));
      int16_t sampVal = shapeTable[index];
      if (amount >= 0 && amount < 1.0) sampVal = (sampVal * amount) + (sample_in * (1.0 - amount));
      return sampVal;
    }

    /** Blend a sample with a live shaping value instead of reading shapeTable.
     * The caller supplies the shaped value for this sample, for example from
     * another audio-rate signal. This is a dry/wet crossfade; it does not
     * derive a transfer curve from shape_in.
     * @param sample_in Original sample (dry signal).
     * @param shape_in Live value replacing the table lookup result.
     * @param amount 0.0 = dry, 1.0 = shape_in; clamped outside that range.
     */
    inline int16_t waveShaperLive(int16_t sample_in, int16_t shape_in, float amount) {
      if (!(amount > 0.0f)) return sample_in;
      if (amount >= 1.0f) return shape_in;
      const int32_t wetQ10 = static_cast<int32_t>(amount * 1024.0f + 0.5f);
      const int32_t mixed = static_cast<int32_t>(sample_in) * (1024 - wetQ10) +
                            static_cast<int32_t>(shape_in) * wetQ10;
      return static_cast<int16_t>(mixed / 1024);
    }

    /** Create a dedicated soft clip wave shaper
    *  Distorts wave input by wave shaping function
    * @amount is the degree of distortion, from 1.0 being minimal to ~10.0 being a lot
    * It is not efficient to update this in real time,
    * if required, then manage wave shape function in your main code
    */
    inline
    void setShapeTableSoftClip(float amount) {
      if (!prepareShapeTable(TABLE_SIZE)) return;
      waveShaperStepInc = 65537.0 / shapeTableSize;
      waveShaperStepIncInv = 1.0f / waveShaperStepInc;
      
      for(int i=0; i<shapeTableSize; i++) {
        shapeTable[i] = 20813.0 * atan(amount * ((MIN_16 + i * waveShaperStepInc) * (float)MAX_16_INV));
      }
    }

    /** Create a dedicated s-wave wave shaper
    *  Distorts wave input by the wave shaping function
    * @amount is the degree of distortion, from 0.0 to 1.0
    * Smaller values for amount may require gain increase compensation
    * It is not efficient to update this in real time,
    * if required, then manage wave shape function in your main code
    */
    inline
    void setShapeTableSigmoidCurve(float amount) {
      if (!prepareShapeTable(TABLE_SIZE)) return;
      waveShaperStepInc = 65537.0 / shapeTableSize;
      waveShaperStepIncInv = 1.0f / waveShaperStepInc;
      float tabInc = 1.0 / shapeTableSize * 2;
      for(int i=0; i<shapeTableSize * 0.5f; i++) {
        float sVal = pow(i * tabInc, amount);
        shapeTable[i] = sVal * MAX_16 - MAX_16;
        shapeTable[shapeTableSize - 1 - i] = MAX_16 - sVal * MAX_16;
      }
    }

    /** Create a randomly varied wave shaper
    *  Distorts wave input by the wave shaping function
    * @amount is the degree of distortion, from 0 to MAX_16;
    * Because random values are static and looped, the sound is grainy rather than noisy.
    */
    inline
    void setShapeTableJitter(float amount) {
      if (!prepareShapeTable(TABLE_SIZE)) return;
      waveShaperStepInc = 65537.0 / shapeTableSize;
      waveShaperStepIncInv = 1.0f / waveShaperStepInc;
      for(int i=0; i<shapeTableSize; i++) {
        shapeTable[i] = waveShaperStepInc * i + audioRand(amount * 2) - amount;
      }
    }

    /** A simple reverb using recursive delay lines.
    * Mono version that sums left and right channels
    * @audioIn A mono audio signal
    * Inspired by reverb example G08 in Pure Data.
    */
    inline
    int16_t reverb(int32_t audioIn) {
      // set up first time called
      if (!reverbInitiated) {
        initReverb(reverbSize);
      }
      int16_t dry = clip16(audioIn);
      processReverb(dry, dry);
      reverbCached = mixReverbChannel(dry, (revWetL + revWetR) / 2, reverbMix);
      return reverbCached;
    }

    /** A simple 'spring' reverb using recursive delay lines.
    * Stereo version that takes two inputs (can be the same) and sets left and right channel outs
    * @audioInLeft A mono audio signal
    * @audioInRight A mono audio signal
    * @audioOutLeft A mono audio destination variable for the left channel
    * @audioOutRight A mono audio destination variable for the right channel
    * Inspired by reverb example G08 in Pure Data.
    */
    inline
    void reverbStereo(int32_t audioInLeft, int32_t audioInRight, int32_t &audioOutLeft, int32_t &audioOutRight) {
      const int renderMix = reverbMix;
      // Thread-safe lazy initialization with mutex (dual-core platforms)
      if (!reverbInitiated) {
        #if IS_ESP32()
          extern SemaphoreHandle_t audioInitMutex;
          if (audioInitMutex != NULL && xSemaphoreTake(audioInitMutex, portMAX_DELAY)) {
            // Double-check after acquiring mutex
            if (!reverbInitiated) {
              initReverb(reverbSize);
            }
            xSemaphoreGive(audioInitMutex);
          } else {
            initReverb(reverbSize);
          }
        #elif IS_RP2040()
          extern mutex_t picoAudioInitMutex;
          extern bool picoMutexInitialized;
          if (picoMutexInitialized) {
            mutex_enter_blocking(&picoAudioInitMutex);
            if (!reverbInitiated) {
              initReverb(reverbSize);
            }
            mutex_exit(&picoAudioInitMutex);
          } else {
            initReverb(reverbSize);
          }
        #else
          initReverb(reverbSize);
        #endif
      }

      audioOutLeft = reverbCacheL;
      audioOutRight = reverbCacheR;
      processReverb(clip16(audioInLeft), clip16(audioInRight));
      audioOutLeft = mixReverbChannel(audioInLeft, revWetL, renderMix);
      audioOutRight = mixReverbChannel(audioInRight, revWetR, renderMix);
      reverbCacheL = audioOutLeft;
      reverbCacheR = audioOutRight;
    }

    /** Half-rate stereo reverb with interpolation for reduced CPU usage.
    * Processes reverb every other sample and applies smoothing to reduce artifacts.
    * Saves ~40-50% CPU compared to full-rate reverb.
    * @audioInLeft A mono audio signal for left channel
    * @audioInRight A mono audio signal for right channel
    * @audioOutLeft A mono audio destination variable for the left channel
    * @audioOutRight A mono audio destination variable for the right channel
    */
    inline
    void reverbStereoInterp(int32_t audioInLeft, int32_t audioInRight, int32_t &audioOutLeft, int32_t &audioOutRight) {
      const int renderMix = reverbMix;
      // Thread-safe lazy initialization with mutex (dual-core platforms)
      if (!reverbInitiated) {
        #if IS_ESP32()
          extern SemaphoreHandle_t audioInitMutex;
          if (audioInitMutex != NULL && xSemaphoreTake(audioInitMutex, portMAX_DELAY)) {
            if (!reverbInitiated) {
              initReverb(reverbSize);
            }
            xSemaphoreGive(audioInitMutex);
          } else {
            initReverb(reverbSize);
          }
        #elif IS_RP2040()
          extern mutex_t picoAudioInitMutex;
          extern bool picoMutexInitialized;
          if (picoMutexInitialized) {
            mutex_enter_blocking(&picoAudioInitMutex);
            if (!reverbInitiated) {
              initReverb(reverbSize);
            }
            mutex_exit(&picoAudioInitMutex);
          } else {
            initReverb(reverbSize);
          }
        #else
          initReverb(reverbSize);
        #endif
      }

      // Preserve the smoothed output between reverb evaluations.
      audioOutLeft = reverbInterpSmoothL;
      audioOutRight = reverbInterpSmoothR;

      int32_t outL; int32_t outR;
      reverbInterpToggle = !reverbInterpToggle;

      if (reverbInterpToggle) {
        // Process reverb this sample
        processReverb(clip16(audioInLeft), clip16(audioInRight));
        outL = mixReverbChannel(audioInLeft, revWetL, renderMix);
        outR = mixReverbChannel(audioInRight, revWetR, renderMix);
        reverbInterpPrevL = outL;
        reverbInterpPrevR = outR;
      } else {
        // Skip reverb processing, use previous output
        outL = reverbInterpPrevL;
        outR = reverbInterpPrevR;
      }

      // Smooth output with 1-pole lowpass to reduce half-rate artifacts
      reverbInterpSmoothL += (outL - reverbInterpSmoothL) >> 2;
      reverbInterpSmoothR += (outR - reverbInterpSmoothR) >> 2;
      audioOutLeft = reverbInterpSmoothL;
      audioOutRight = reverbInterpSmoothR;
    }

    /** Half-rate stereo reverb for the audio owner.
     * Use only when one dedicated audio core exclusively owns this FX object.
     * Call initReverbSafe() before audioStart() to keep allocation out of the
     * real-time callback. */
    inline void reverbStereoInterpUnlocked(int32_t audioInLeft, int32_t audioInRight,
                                           int32_t &audioOutLeft, int32_t &audioOutRight) {
      const int renderMix = reverbMix;
      if (!reverbInitiated) initReverb(reverbSize);
      int32_t outL;
      int32_t outR;
      reverbInterpToggle = !reverbInterpToggle;
      if (reverbInterpToggle) {
        processReverb(clip16(audioInLeft), clip16(audioInRight));
        outL = mixReverbChannel(audioInLeft, revWetL, renderMix);
        outR = mixReverbChannel(audioInRight, revWetR, renderMix);
        reverbInterpPrevL = outL;
        reverbInterpPrevR = outR;
      } else {
        outL = reverbInterpPrevL;
        outR = reverbInterpPrevR;
      }
      reverbInterpSmoothL += (outL - reverbInterpSmoothL) >> 2;
      reverbInterpSmoothR += (outR - reverbInterpSmoothR) >> 2;
      audioOutLeft = reverbInterpSmoothL;
      audioOutRight = reverbInterpSmoothR;
    }

    /** Reset the interpolated reverb smoothing state.
    * Call when enabling reverb after it was disabled to avoid transients.
    * @seedL Initial value for left channel smoother
    * @seedR Initial value for right channel smoother
    */
    inline
    void resetReverbInterp(int32_t seedL = 0, int32_t seedR = 0) {
      reverbInterpSmoothL = seedL;
      reverbInterpSmoothR = seedR;
      reverbInterpPrevL = seedL;
      reverbInterpPrevR = seedR;
    }

    /** Clear reverb buffers and history without changing settings or allocating.
     * Call only while no task is processing this FX instance. */
    void clearReverb() {
      if (revBuf1) memset(revBuf1, 0, REV_BUF_SIZE * 4 * sizeof(int16_t));
      delay1.empty();
      delay2.empty();
      delay3.empty();
      delay4.empty();
      revWritePos = 0;
      revFilterStore1 = revFilterStore2 = revFilterStore3 = revFilterStore4 = 0;
      revInputHPF_L = revInputHPF_R = 0;
      revWetL = revWetR = 0;
      reverbInterpToggle = false;
      resetReverbInterp();
      reverbShimmerPos1 = min((int)700, (int)reverbShimmerMaxOffset);
      reverbShimmerPos2 = min((int)1400, (int)reverbShimmerMaxOffset);
      reverbShimmerFade = 0;
      reverbShimmerFadeStep = 8;
      reverbShimmerRandom = 0x6d2b79f5;
    }

    /** A simple 'Chamberlin' reverb using allpass filter preprocessor and recursive delay lines. */
    inline
    void reverbStereo2(int32_t audioInLeft, int32_t audioInRight, int32_t &audioOutLeft, int32_t &audioOutRight) {
      const int renderMix = reverbMix;
      if (!reverb2Initiated) {
        allpass1.setDelayTime(49.6);
        allpass1.setFeedbackLevel(0.83);
        allpass2.setDelayTime(34.65);
        allpass2.setFeedbackLevel(0.79);
        reverb2Initiated = true;
      }
      if (!reverbInitiated) {
        #if IS_ESP32()
          extern SemaphoreHandle_t audioInitMutex;
          if (audioInitMutex != NULL && xSemaphoreTake(audioInitMutex, portMAX_DELAY)) {
            if (!reverbInitiated) initReverb(reverbSize);
            xSemaphoreGive(audioInitMutex);
          } else {
            initReverb(reverbSize);
          }
        #elif IS_RP2040()
          extern mutex_t picoAudioInitMutex;
          extern bool picoMutexInitialized;
          if (picoMutexInitialized) {
            mutex_enter_blocking(&picoAudioInitMutex);
            if (!reverbInitiated) initReverb(reverbSize);
            mutex_exit(&picoAudioInitMutex);
          } else {
            initReverb(reverbSize);
          }
        #else
          initReverb(reverbSize);
        #endif
      }
      // Allpass and reverb state belong to the same renderer.
      audioOutLeft = reverb2SmoothL;
      audioOutRight = reverb2SmoothR;
      reverb2Toggle = !reverb2Toggle;
      int32_t outL; int32_t outR;
      if (reverb2Toggle) {
        int32_t dryL = clip16(audioInLeft);
        int32_t dryR = clip16(audioInRight);
        // A Schroeder allpass has unity frequency response, but its
        // instantaneous peak gain can approach 3. Two in series need
        // up to 9x headroom in their 16-bit delay storage. Keep that
        // headroom through the feedback tank and restore wet gain only
        // after the tank so its recursive state cannot overload as easily.
        const int32_t scaledL = dryL / REVERB2_HEADROOM;
        const int32_t scaledR = dryR / REVERB2_HEADROOM;
        const int32_t summedMono = (scaledL + scaledR) / 2;
        const int32_t ap = allpass2.next(allpass1.next(summedMono));
        processReverb(clip16((scaledL + ap) / 2), clip16((scaledR + ap) / 2));
        outL = mixReverb2Channel(dryL, revWetL, renderMix);
        outR = mixReverb2Channel(dryR, revWetR, renderMix);
        reverbCacheL = outL;
        reverbCacheR = outR;
      } else {
        outL = reverbCacheL;
        outR = reverbCacheR;
      }
      reverb2SmoothL += (outL - reverb2SmoothL) >> 2;
      reverb2SmoothR += (outR - reverb2SmoothR) >> 2;
      audioOutLeft = reverb2SmoothL;
      audioOutRight = reverb2SmoothR;
    }

    /** A Dattorro/Griesinger plate-style reverb following Plinky's modulated approch with shimmer.
     * Call initPVerb() during setup to allocate and clear its 32 KB
     * delay buffer before audio starts. Dry/wet balance uses setReverbMix().
     * Keep this effect instance on one audio core while rendering.
     * @param audioInLeft Input left sample
     * @param audioInRight Input right sample
     * @param audioOutLeft Wet left output
     * @param audioOutRight Wet right output
     */
    inline void pVerb(int32_t audioInLeft, int32_t audioInRight,
                           int32_t &audioOutLeft, int32_t &audioOutRight) {
      const int renderMix = reverbMix;
      const int32_t renderFade = pVerbFade;
      const int16_t dryLeft = clip16(audioInLeft);
      const int16_t dryRight = clip16(audioInRight);
      if (!pVerbBuffer && !initPVerb()) {
        audioOutLeft = mixReverbChannel(dryLeft, 0, renderMix);
        audioOutRight = mixReverbChannel(dryRight, 0, renderMix);
        return;
      }

      const int i0 = pVerbPos;
      int i = i0;
      int32_t outL = 0;
      int32_t outR = 0;
      float wob = pVerbLfoNext(pVerbApLfoR, pVerbApLfoI,
                                    pVerbApLfoA) * pVerbModulation;
      const int apWobPos = (int)((wob + 1.0f) * 262144.0f);
      wob = pVerbLfoNext(pVerbDelayLfoR, pVerbDelayLfoI,
                              pVerbDelayLfoA) * pVerbModulation;
      const int delayWobPos = (int)((wob + 1.0f) * 262144.0f);

      int32_t acc = (dryLeft * pVerbSend) >> 17;
      pVerbAllpass(i, acc, 142, false, 0);
      pVerbAllpass(i, acc, 379, false, 0);
      acc += (dryRight * pVerbSend) >> 17;
      pVerbAllpass(i, acc, 107, false, 0);
      pVerbAllpass(i, acc, 277, false, 0);

      const int32_t reinject = acc;
      acc += pVerbFeedback;
      pVerbAllpass(i, acc, 672, true, apWobPos);
      pVerbAllpass(i, acc, 1800, false, 0);
      pVerbDelay(i, acc, 4453, false, 0);

      pVerbShimmerFade += pVerbShimmerFadeStep;
      if (pVerbShimmerFade >= 32768) {
        pVerbShimmerFade -= 32768;
        pVerbShimmerPos1 = pVerbShimmerPos2;
        pVerbShimmerPos2 = (rand() & 4095) + 8192;
        pVerbShimmerFadeStep = (rand() & 7) + 8;
      }

      const int mask = 16383;
      int32_t shimmer = 0;
      if (pVerbShimmer != 0) {
        const int s1 = pVerbBuffer[(i + pVerbShimmerPos1) & mask];
        const int s2 = pVerbBuffer[(i + pVerbShimmerPos2) & mask];
        const int s3 = pVerbBuffer[(i + pVerbShimmerPos1 + 1) & mask];
        const int s4 = pVerbBuffer[(i + pVerbShimmerPos2 + 1) & mask];
        const int shimmerL = (s1 >> 1) + (s3 >> 1);
        const int shimmerR = (s2 >> 1) + (s4 >> 1);
        shimmer = (shimmerL * (32767 - pVerbShimmerFade) +
                   shimmerR * pVerbShimmerFade) >> 15;
        shimmer = (shimmer * pVerbShimmer) >> 8;
        shimmer >>= 1;
      }
      acc += shimmer;
      outL = shimmer;
      outR = shimmer;
      --pVerbShimmerPos1;
      --pVerbShimmerPos2;

      pVerbLpf += (((acc * renderFade) >> 8) - pVerbLpf) * 0.95f;
      pVerbDc += (pVerbLpf - pVerbDc) * 0.005f;
      acc = (int32_t)(pVerbLpf - pVerbDc);
      outL += acc;

      acc += reinject;
      pVerbAllpass(i, acc, 908, true, delayWobPos);
      pVerbAllpass(i, acc, 2656, false, 0);
      pVerbDelay(i, acc, 3163, false, 0);
      pVerbLpf2 += (((acc * renderFade) >> 8) - pVerbLpf2) * 0.95f;
      acc = (int32_t)pVerbLpf2;
      outR += acc;

      pVerbPos = (i0 - 1) & mask;
      pVerbFeedback = (acc * renderFade) >> 8;
      audioOutLeft = mixReverbChannel(dryLeft, clip16(outL), renderMix);
      audioOutRight = mixReverbChannel(dryRight, clip16(outR), renderMix);
    }

    /** Allocate and clear Plinky's 16384-sample reverb buffer.
     * Call once during setup to keep allocation out of the audio callback.
     * Returns false if the buffer could not be allocated.
     */
    inline bool initPVerb() {
      if (!pVerbBuffer) {
        #if IS_ESP32()
        pVerbBuffer = M16MemoryDetail::allocateDspInt16(16384, "Plinky reverb");
        #endif
        if (!pVerbBuffer) {
          pVerbBuffer = new(std::nothrow) int16_t[16384];
        }
        if (!pVerbBuffer) return false;
      }
      for (int i = 0; i < 16384; ++i) pVerbBuffer[i] = 0;
      pVerbPos = 0;
      pVerbFeedback = 0;
      pVerbLpf = pVerbLpf2 = pVerbDc = 0.0f;
      pVerbShimmerPos1 = 2000;
      pVerbShimmerPos2 = 1000;
      pVerbShimmerFade = 0;
      pVerbShimmerFadeStep = 8;
      return true;
    }

    /** Set Plinky reverb send, from 0.0 (off) to 1.0. */
    inline void setPVerbSend(float amount) {
      pVerbSend = (int32_t)(constrain(amount, 0.0f, 1.0f) * 65536.0f);
    }

    /** Set the tank decay coefficient from 0.0 (short) to 1.0 (long). */
    inline void setPVerbDecay(float amount) {
      pVerbFade = (int32_t)(250.0f * constrain(amount, 0.0f, 1.0f));
    }

    /** Set shimmer amount from 0.0 (off) to 1.0 (Plinky's default coefficient). */
    inline void setPVerbShimmer(float amount) {
      pVerbShimmer = (int32_t)(240.0f * constrain(amount, 0.0f, 1.0f));
    }

    /** Set Plinky reverb modulation depth from 0.0 (off) to 1.0 (full depth).
     * The default depth is 0.5. Lower values reduce the pitch movement caused
     * by the modulated tank delay taps.
     */
    inline void setPVerbModulation(float amount) {
      pVerbModulation = constrain(amount, 0.0f, 1.0f);
    }

    /** Alias for setPVerbModulation(). */
    inline void setPVerbWobble(float amount) {
      setPVerbModulation(amount);
    }

    /** Set the reverb length
    * @rLen The amount of feedback that effects reverb decay time. Values from 0.0 to 1.0.
    */
    inline
    void setReverbLength(float rLen) {
      rLen = max(0.0f, min(1.0f, rLen));
      if (rLen == lastReverbLengthTarget) return;
      lastReverbLengthTarget = rLen;
      reverbFeedbackLevel = pow(rLen, 0.2f);
      // Plinky uses k_reverb_fade (0-250) to control tank decay.
      pVerbFade = (int32_t)(reverbFeedbackLevel * 250.0f);
      // Pre-calculate integer coefficient for optimized path
      reverbFeedbackInt = (int16_t)(reverbFeedbackLevel * 1024.0f);
      // Update Del objects if using legacy path
      if (reverbInitiated && !useOptimizedReverb) {
        delay1.setLevel(reverbFeedbackLevel);
        delay2.setLevel(reverbFeedbackLevel);
        delay3.setLevel(reverbFeedbackLevel);
        delay4.setLevel(reverbFeedbackLevel);
      }
      allpass1.setFeedbackLevel(reverbFeedbackLevel * 0.95);
      allpass2.setFeedbackLevel(reverbFeedbackLevel * 0.9);
    }

    /** Return the reverb length. */
    float getReverbLength() {
      return reverbFeedbackLevel;
    }

    /** Set the reverb amount
    * @rMix The balance between dry and wet signal, as the amount of wet signal, from 0.0 to 1.0.
    */
    inline
    void setReverbMix(float rMix) {
      reverbMix = max(0, min(1024, (int)(rMix * 1024.0f)));
      // Serial.print("reverbMix ");Serial.println(reverbMix);
    }

    /** Return the reverb amount, 0.0 - 1.0 */
    float getReverbMix() {
      return reverbMix * 0.0009765625f;
    }

    /** Report whether reverb is using the optimized power-of-two buffer path.
     * Returns false before reverb has been initialized or when a large reverb
     * size requires the legacy Del-based implementation.
     */
    inline bool reverbUsesOptimizedPath() const {
      return reverbInitiated && useOptimizedReverb;
    }

    /** Set dampening (high frequency absorption)
     *  @param damp 0.0-1.0, higher = more HF dampening (darker sound)
     */
    void setDampening(float damp) {
      damp = max(0.0f, min(1.0f, damp));
      // Pre-calculate damping coefficient (0.7-1.0 range)
      // Higher damp value = lower coefficient = more HF cut
      int16_t dampInt = (int16_t)(damp * 1024.0f);
      reverbDampCoeff = 717 + (((1024 - dampInt) * 307) >> 10);
    }

    /** Set shimmer amount for the standard reverb methods.
     * 0.0 disables shimmer; 1.0 uses the same nominal coefficient as pVerb.
     * It taps the existing reverb buffers and allocates no extra memory.
     */
    inline void setReverbShimmer(float amount) {
      reverbShimmer = (int32_t)(240.0f * constrain(amount, 0.0f, 1.0f));
    }

    /** Set the reverb memory size
    * @newSize A multiple of the default, >= 1.0
    * Larger sizes take up more memory
    */
    inline
    void setReverbSize(float newSize) {
      reverbSize = max(1.0f, newSize);
      initReverb(reverbSize);
    }

    /* This prevents PSRAM detection and memory allocation from happening in ISR context */
    inline
    void initReverbSafe() {
      if (!reverbInitiated) {
        // Trigger PSRAM diagnostics if not already done
        isPSRAMAvailable();
        initReverb(reverbSize);

        // Pre-initialize allpass filters to prevent lazy init in audio tasks
        allpass1.setDelayTime(49.6);
        allpass1.setFeedbackLevel(0.83);
        allpass2.setDelayTime(34.65);
        allpass2.setFeedbackLevel(0.79);
        // Force buffer allocation by calling next() once
        allpass1.next(0);
        allpass2.next(0);
        reverb2Initiated = true;

        Serial.println("Reverb and allpass filters pre-initialized");
      }
    }

    /** A mono chorus using a modulated delay line.
     * Based on Dattorro, Jon. 1997. Effect design, part 2: Delay line modulation and chorus.
     * Journal of the Audio Engineering Society 45(10), 764–788.
    * @audioIn A mono audio signal
    */
    inline
    int16_t chorus(int32_t audioIn) {
      // set up first time called
      if (!chorusInitiated) {
        initChorus();
      }
      int16_t result = 0;
      float chorusLfoVal = chorusLfo.next() * MAX_16_INV;
      chorusDelay.setTime(chorusDelayTime + chorusLfoVal * chorusLfoWidth);
      int32_t delVal = chorusDelay.next(audioIn);
      int32_t inVal = (audioIn * (chorusMixInput))>>10;
      delVal = (delVal * chorusMixDelay)>>10;
      // Normalize output to prevent clipping
      int32_t sum = inVal + delVal;
      result = clip16((sum * chorusMixNorm)>>10);
      return result;
    }

    /** A stereo chorus using two modulated delay lines.
    * @audioInLeft An audio signal
    * @audioInRight An audio signal
    * @audioOutLeft A variable to receive audio output for the left channel
    * @audioOutLeft A variable to receive audio output for the right channel
    */
    inline
    void chorusStereo(int32_t audioInLeft, int32_t audioInRight, int32_t &audioOutLeft, int32_t &audioOutRight) {
      // set up first time called
      if (!chorusInitiated) {
        initChorus();
      }
      // The delay lines use separate triangle oscillators sharing one table.
      // The right modulation is inverted, while a small rate offset prevents
      // their opposite-direction motion from repeating as a short pattern.
      float chorusLfoVal = chorusLfo.next() * MAX_16_INV;
      float chorusLfoVal2 = chorusLfo2.next() * MAX_16_INV;
      chorusDelay.setTime(chorusDelayTime + chorusLfoVal * chorusLfoWidth);
      chorusDelay2.setTime(chorusDelayTime2 - chorusLfoVal2 * chorusLfoWidth);
      int32_t delVal = chorusDelay.next(audioInLeft);
      int32_t delVal2 = chorusDelay2.next(audioInRight);
      int32_t inVal = (audioInLeft * (chorusMixInput))>>10;
      int32_t inVal2 = (audioInRight * (chorusMixInput))>>10;
      delVal = (delVal * chorusMixDelay)>>10;
      delVal2 = (delVal2 * chorusMixDelay)>>10;
      // Normalize output to prevent clipping
      int32_t sumL = inVal + delVal;
      int32_t sumR = inVal2 + delVal2;
      int32_t wetL = clip16((sumL * chorusMixNorm)>>10);
      int32_t wetR = clip16((sumR * chorusMixNorm)>>10);
      // Mid/side width control applies only to the wet chorus. The dry path
      // remains unchanged, so increasing spread does not move its centre.
      int32_t wetMid = (wetL + wetR) >> 1;
      int32_t wetSide = (wetL - wetR) >> 1;
      wetSide = (wetSide * _chorusSpread) >> 10;
      wetL = clip16(wetMid + wetSide);
      wetR = clip16(wetMid - wetSide);
      // Dry/wet blend controlled by setChorusMix()
      audioOutLeft  = ((audioInLeft  * (1024 - _chorusMixLevel)) >> 10) + ((wetL * _chorusMixLevel) >> 10);
      audioOutRight = ((audioInRight * (1024 - _chorusMixLevel)) >> 10) + ((wetR * _chorusMixLevel) >> 10);
    }

    /** Stereo chorus for the audio owner.
     * Use only when one dedicated audio core exclusively owns this FX object. */
    inline void chorusStereoUnlocked(int32_t audioInLeft, int32_t audioInRight,
                                     int32_t &audioOutLeft, int32_t &audioOutRight) {
      if (!chorusInitiated) initChorus();
      float chorusLfoVal = chorusLfo.nextUnlocked() * MAX_16_INV;
      float chorusLfoVal2 = chorusLfo2.nextUnlocked() * MAX_16_INV;
      chorusDelay.setTime(chorusDelayTime + chorusLfoVal * chorusLfoWidth);
      chorusDelay2.setTime(chorusDelayTime2 - chorusLfoVal2 * chorusLfoWidth);
      int32_t delVal = chorusDelay.nextUnlocked(audioInLeft);
      int32_t delVal2 = chorusDelay2.nextUnlocked(audioInRight);
      int32_t inVal = (audioInLeft * chorusMixInput) >> 10;
      int32_t inVal2 = (audioInRight * chorusMixInput) >> 10;
      delVal = (delVal * chorusMixDelay) >> 10;
      delVal2 = (delVal2 * chorusMixDelay) >> 10;
      int32_t wetL = clip16(((inVal + delVal) * chorusMixNorm) >> 10);
      int32_t wetR = clip16(((inVal2 + delVal2) * chorusMixNorm) >> 10);
      int32_t wetMid = (wetL + wetR) >> 1;
      int32_t wetSide = ((wetL - wetR) >> 1) * _chorusSpread >> 10;
      wetL = clip16(wetMid + wetSide);
      wetR = clip16(wetMid - wetSide);
      audioOutLeft = ((audioInLeft * (1024 - _chorusMixLevel)) >> 10) +
                     ((wetL * _chorusMixLevel) >> 10);
      audioOutRight = ((audioInRight * (1024 - _chorusMixLevel)) >> 10) +
                      ((wetR * _chorusMixLevel) >> 10);
    }

    /** Set the chorus dry/wet mix level.
    * @mix 0.0 = dry only, 1.0 = wet only, 0.5 = equal blend (default)
    */
    inline
    void setChorusMix(float mix) {
      if (!chorusInitiated) initChorus();
      _chorusMixLevel = (int)(constrain(mix, 0.0f, 1.0f) * 1024);
    }

    /** Set stereo width of the wet chorus signal.
    * @spread 0.0 = mono wet signal, 0.5 = natural width (default),
    *         1.0 = exaggerated stereo width
    */
    inline
    void setChorusSpread(float spread) {
      if (!chorusInitiated) initChorus();
      _chorusSpread = (int)(constrain(spread, 0.0f, 1.0f) * 2048.0f);
    }

    /** Set the chorus effect depth
    * @depth amount of chorus to add to the input signal, 0.0 to 1.0
    */
    inline
    void setChorusDepth(float depth) {
      if (!chorusInitiated) initChorus();
      depth = pow(depth, 0.8) * 0.5;
      chorusMixInput = panLeft(depth) * 1024;
      chorusMixDelay = panRight(depth) * 1024;
      updateChorusMixNorm();
    }

    /** Set the chorus width
    * @depth pitch width of chorus LFO, 0.0 to 1.0
    */
    inline
    void setChorusWidth(float depth) {
      if (!chorusInitiated) initChorus();
      chorusLfoWidth = pow(max(0.0f, depth), 1.5) * 3.0;
    }

    /** Set the chorus rate
    * @rate pitch frequency of chorus LFO, in hertz. Typically 0.01 to 5.0
    */
    inline
    void setChorusRate(float rate) {
      if (!chorusInitiated) initChorus();
      chorusLfoRate = max(0.01f, rate);
      applyChorusLfoRates();
    }

    /** Set the fixed rate difference between the stereo chorus LFOs.
     * @amount 0.0 uses equal rates; 1.0 separates them by +/-5%.
     * The default is 0.6, giving left/right rates of 0.97x and 1.03x.
     */
    inline
    void setChorusStereoDetune(float amount) {
      if (!chorusInitiated) initChorus();
      chorusStereoDetune = constrain(amount, 0.0f, 1.0f);
      applyChorusLfoRates();
    }

    /** Set the chorus feedback level
    * @val feedback level of the chorus delay line, from 0.0 to 1.0
    * Note: do not add an initChorus() trigger here — setChorusFeedback is
    * called from within initChorus() and would cause infinite recursion.
    */
    inline
    void setChorusFeedback(float val) {
      chorusFeedback = val;
      chorusDelay.setFeedback(true);
      chorusDelay.setFeedbackLevel(max(0.0f, min(1.0f, chorusFeedback)));
      chorusDelay2.setFeedback(true);
      chorusDelay2.setFeedbackLevel(max(0.0f, min(1.0f, chorusFeedback)));
    }

    /** Set the chorus delay time
    * @time delay time in ms, typically 20 to 40 ms
    */
    inline
    void setChorusDelayTime(float time) {
      if (!chorusInitiated) initChorus();
      chorusDelayTime = min(40.0f, max(0.0f, time));
      chorusDelayTime2 = min(40.0f, max(0.0f, time * 0.74f));
    }

    /** Smooth input signal using simple 1-pole lowpass filter
     * @param input The next input sample value
     * @param smoothingFactor Smoothing factor from 0.0 (no smoothing) to 1.0 (max smoothing - no output)
    */
    int32_t smooth(int32_t input, float smoothingFactor) {
      // Simple 1-pole lowpass filter for smoothing
      prevSmoothValue += (int32_t)((input - prevSmoothValue) * (1.0f - smoothingFactor));
      return prevSmoothValue;
    }

    /** Smooth left channel with separate state
     * @param input The next input sample value
     * @param smoothingFactor Smoothing factor from 0.0 (no smoothing) to 1.0 (max smoothing)
     */
    int32_t smoothL(int32_t input, float smoothingFactor) {
      prevSmoothValueL += (int32_t)((input - prevSmoothValueL) * (1.0f - smoothingFactor));
      return prevSmoothValueL;
    }

    /** Smooth right channel with separate state
     * @param input The next input sample value
     * @param smoothingFactor Smoothing factor from 0.0 (no smoothing) to 1.0 (max smoothing)
     */
    int32_t smoothR(int32_t input, float smoothingFactor) {
      prevSmoothValueR += (int32_t)((input - prevSmoothValueR) * (1.0f - smoothingFactor));
      return prevSmoothValueR;
    }

    /** Smooth stereo signal with separate state per channel
     * @param inputL Left channel input
     * @param inputR Right channel input
     * @param outputL Reference to left channel output
     * @param outputR Reference to right channel output
     * @param smoothingFactor Smoothing factor from 0.0 (no smoothing) to 1.0 (max smoothing)
     */
    void smoothStereo(int32_t inputL, int32_t inputR, int32_t &outputL, int32_t &outputR, float smoothingFactor) {
      float coeff = 1.0f - smoothingFactor;
      prevSmoothValueL += (int32_t)((inputL - prevSmoothValueL) * coeff);
      prevSmoothValueR += (int32_t)((inputR - prevSmoothValueR) * coeff);
      outputL = prevSmoothValueL;
      outputR = prevSmoothValueR;
    }


  private:
    /** Plinky reverb delay primitives. The original tank uses half of each
     * documented delay length and a 12-bit fractional wobble position.
     */
    inline int16_t pVerbInterpolate(int base, int wobPos) const {
      base -= wobPos >> 12;
      wobPos &= 0x0fff;
      const int16_t a0 = pVerbBuffer[base & 16383];
      const int16_t a1 = pVerbBuffer[(base - 1) & 16383];
      return (int16_t)(((int32_t)a0 * (4096 - wobPos) + (int32_t)a1 * wobPos) >> 12);
    }

    inline void pVerbAllpass(int &pos, int32_t &acc, int length, bool wobble, int wobPos) {
      const int next = (pos + length / 2) & 16383;
      const int16_t delayed = wobble ? pVerbInterpolate(next, wobPos) : pVerbBuffer[next];
      acc -= delayed >> 1;
      pVerbBuffer[pos] = clip16(acc);
      acc = (acc >> 1) + delayed;
      pos = next;
    }

    inline void pVerbDelay(int &pos, int32_t &acc, int length, bool wobble, int wobPos) {
      const int next = (pos + length / 2) & 16383;
      pVerbBuffer[pos] = clip16(acc);
      acc = wobble ? pVerbInterpolate(next, wobPos): pVerbBuffer[next];
      pos = next;
    }

    inline float pVerbLfoNext(float &real, float &imag, float increment) {
      real -= increment * imag;
      imag += increment * real;
      return real;
    }

    /** Mix a clipped dry signal with the normalized, delay-only reverb tap.
     * Keeping both endpoints within the 16-bit range makes this a unity-gain
     * crossfade; the final clip is then only a defensive guard.
     */
    inline int16_t mixReverbChannel(int32_t dryInput, int32_t wetInput, int mix) {
      int32_t dry = clip16(dryInput);
      int32_t wet = clip16(wetInput);
      int32_t mixed = dry * (1024 - mix) + wet * mix;
      // Symmetric rounding avoids the negative bias of a signed right shift.
      mixed += (mixed >= 0) ? 512 : -512;
      return clip16(mixed / 1024);
    }

    static constexpr int REVERB2_HEADROOM = 9;

    // Restore the Chamberlin wet gain in the wide dry/wet sum, rather than
    // clipping the compensated wet signal before mix. The dry endpoint is
    // unchanged; soft limiting protects the final 16-bit output.
    inline int16_t mixReverb2Channel(int32_t dry, int32_t wet, int mix) {
      if (mix == 0) return clip16(dry);
      int32_t mixed = dry * (1024 - mix) + wet * (mix * REVERB2_HEADROOM);
      mixed += (mixed >= 0) ? 512 : -512;
      const int32_t sample = mixed / 1024;
      const int32_t magnitude = abs(sample);
      const int32_t knee = MAX_16 * 9 / 10;
      if (magnitude <= knee) return (int16_t)sample;
      // Smoothly approach full scale even when a very loud wet transient
      // exceeds it several times over. This rational knee has unity slope
      // at the start and avoids a flat hard ceiling; all products fit int32.
      const int32_t headroom = MAX_16 - knee;
      const int32_t limited = MAX_16 - headroom * headroom /
                              (headroom + magnitude - knee);
      return (int16_t)(sample < 0 ? -limited : limited);
    }

    /** Fast approximation of e^(-x) for x >= 0
    * Uses (1 - x/n)^n approximation, accurate for 0 <= x <= 4
    */
    inline float fastExpNeg(float x) {
      // Approximate e^(-x) using (1 - x/8)^8
      float t = 1.0f - x * 0.125f;
      t = t * t; // ^2
      t = t * t; // ^4
      t = t * t; // ^8
      return max(0.0f, t);
    }

    int16_t reverbCached = 0;
    int16_t* pVerbBuffer = nullptr;
    int pVerbPos = 0;
    int32_t pVerbFeedback = 0;
    int32_t pVerbSend = 65536;
    #if IS_ESP32() || IS_RP2040()
    std::atomic<int32_t> pVerbFade{240};
    #else
    int32_t pVerbFade = 240;
    #endif
    int32_t pVerbShimmer = 240;
    float pVerbModulation = 0.2f;
    float pVerbApLfoR = 1.0f, pVerbApLfoI = 0.0f;
    float pVerbApLfoA = (1.0f / 32777.0f * 9.4f) * 2.0f;
    float pVerbDelayLfoR = 1.0f, pVerbDelayLfoI = 0.0f;
    float pVerbDelayLfoA = (1.3f / 32777.0f * 3.15971f) * 2.0f;
    int pVerbShimmerPos1 = 2000, pVerbShimmerPos2 = 1000;
    int pVerbShimmerFade = 0, pVerbShimmerFadeStep = 8;
    float pVerbLpf = 0.0f, pVerbLpf2 = 0.0f, pVerbDc = 0.0f;
    // Bit crusher sample-and-hold state
    int16_t crushHoldValue = 0;
    int16_t crushHoldCounter = 0;
    bool reverbInitiated = false;
    float reverbFeedbackLevel = 0.93; // 0.0 to 1.0
    float reverbSize = 4.0; // >= 1, memory allocated to delay lengths
    float lastReverbLengthTarget = -1.0f; // control-context cache
    #if IS_ESP32() || IS_RP2040()
    std::atomic<int> reverbMix{40};
    std::atomic<int16_t> reverbFeedbackInt{950};
    std::atomic<int16_t> reverbDampCoeff{904};
    #else
    int reverbMix = 40;
    int16_t reverbFeedbackInt = 950, reverbDampCoeff = 904;
    #endif
    int32_t revFilterStore1 = 0, revFilterStore2 = 0, revFilterStore3 = 0, revFilterStore4 = 0;
    int32_t revInputHPF_L = 0, revInputHPF_R = 0;  // Input highpass filter state

    // Optimized reverb delay buffers - power-of-2 sizes for fast modulo via bitwise AND
    // Default size 4.0 needs 2137 samples at 44.1kHz. Keep the smaller
    // allocation on constrained targets; their existing legacy path still works.
    #if IS_ESP32() || IS_RP2040() || defined(__IMXRT1062__)
    static const int REV_BUF_BITS = 12;
    #else
    static const int REV_BUF_BITS = 10;
    #endif
    static const int REV_BUF_SIZE = 1 << REV_BUF_BITS;
    static const int REV_BUF_MASK = REV_BUF_SIZE - 1;

    int16_t* revBuf1 = nullptr;
    int16_t* revBuf2 = nullptr;
    int16_t* revBuf3 = nullptr;
    int16_t* revBuf4 = nullptr;
    uint16_t revWritePos = 0;  // Single write position for all buffers
    uint16_t revDelay1 = 0, revDelay2 = 0, revDelay3 = 0, revDelay4 = 0;  // Delay offsets in samples
    uint16_t reverbShimmerMaxOffset = REV_BUF_SIZE - 1;
    int32_t reverbShimmer = 0;
    uint16_t reverbShimmerPos1 = 700, reverbShimmerPos2 = 1400;
    uint16_t reverbShimmerFade = 0, reverbShimmerFadeStep = 8;
    uint32_t reverbShimmerRandom = 0x6d2b79f5;

    // Legacy Del objects kept for API compatibility (setReverbSize with unusual sizes)
    Del delay1, delay2, delay3, delay4;
    bool useOptimizedReverb = false;  // Flag to use optimized path

    int32_t revD1, revD2, revD3, revD4, revP1, revP2, revP3, revP4, revP5, revP6, revM3, revM4, revM5, revM6;
    int32_t revWetL = 0, revWetR = 0;
    int16_t * shapeTable = nullptr;
    bool shapeTableHeapAllocation = false;
    int shapeTableSize = 0;
    float waveShaperStepInc = MAX_16 * 2.0 * TABLE_SIZE_INV;
    float waveShaperStepIncInv;
    bool chorusInitiated = false;
    int _chorusMixLevel = 512; // 0-1024, dry/wet blend for chorusStereo() and chorus()
    int _chorusSpread = 1024; // Public range 0.0-1.0; 0.5 = unchanged wet mid/side width
    int chorusDelayTime = 38;
    int chorusDelayTime2 = 28;
    float chorusLfoRate = 0.5; // Hz; default stereo chorus modulation rate
    float chorusLfoWidth = 0.8; // ms
    float chorusStereoDetune = 0.6f; // 0-1; default gives 0.97x/1.03x stereo rates
    int chorusMixInput = 600; // 0 - 1024
    int chorusMixDelay = 800; // 0 - 1024
    int chorusMixNorm = 731; // normalization factor to prevent clipping (1024 * 1024 / (600 + 800))
    float chorusFeedback = 0.4; // 0.0 to 1.0
    int16_t * chorusLfoTable;
    Osc chorusLfo, chorusLfo2;
    Del chorusDelay, chorusDelay2;
    All allpass1, allpass2;
    bool reverb2Initiated = false;
    bool reverb2Toggle = false;
    int32_t reverb2SmoothL = 0, reverb2SmoothR = 0;
    // Half-rate reverb interpolation state
    bool reverbInterpToggle = false;
    int32_t reverbInterpPrevL = 0, reverbInterpPrevR = 0;
    int32_t reverbInterpSmoothL = 0, reverbInterpSmoothR = 0;
    int32_t reverbCacheL = 0, reverbCacheR = 0;
    int32_t prevSaturationOutput = 0;
    EMA aveFilter;
    int32_t prevSmoothValue = 0;
    int32_t prevSmoothValueL = 0;
    int32_t prevSmoothValueR = 0;

    // Compression state
    float compThreshold = 0.5f;        // Cached threshold (0.0-1.0)
    float compRatio = 4.0f;            // Cached ratio
    float compMakeupGain = 1.0f;       // Explicit makeup; unity by default
    float compAttackCoeff = 0.9955f;   // Attack smoothing coeff (~5ms at 44.1kHz)
    float compReleaseCoeff = 0.9998f;  // Release smoothing coeff (~100ms at 44.1kHz)
    float compOneMinusAttack = 0.0045f;  // 1.0 - compAttackCoeff (pre-computed)
    float compOneMinusRelease = 0.0002f; // 1.0 - compReleaseCoeff (pre-computed)
    // Fixed-point compressor hot path. The detector retains eight fractional
    // sample bits and uses Q24 coefficients; ratio/makeup/gain use Q16.
    int32_t compThreshInt = 16384;
    uint32_t compInvRatioQ16 = 16384;       // 1 / 4
    uint32_t compMakeupGainQ16 = 65536;     // unity
    uint32_t compAttackStepQ24 = 75497;     // 0.0045
    uint32_t compReleaseStepQ24 = 3355;     // 0.0002
    int64_t compEnvelopeQ8 = 0;
    int64_t compEnvelopeLQ8 = 0;
    int64_t compEnvelopeRQ8 = 0;
    int64_t compEnvelopeStereoQ8 = 0;

    inline int32_t compressionMagnitude(int32_t sample) {
      if (sample >= 0) return sample;
      if (sample == INT32_MIN) return INT32_MAX;
      return -sample;
    }

    inline void updateCompressionDetectorInt(int32_t magnitude, int64_t &detectorQ8) {
      int64_t deltaQ8 = ((int64_t)magnitude << 8) - detectorQ8;
      uint32_t stepQ24 = deltaQ8 > 0 ? compAttackStepQ24 : compReleaseStepQ24;
      detectorQ8 += (deltaQ8 * stepQ24) >> 24;
    }

    inline uint32_t compressionGainQ16(int64_t detectorQ8) {
      int32_t detector = (int32_t)(detectorQ8 >> 8);
      uint32_t gainQ16 = compMakeupGainQ16;
      if (detector > compThreshInt && detector > 0) {
        int32_t over = detector - compThreshInt;
        int32_t compressedLevel = compThreshInt +
            (int32_t)(((int64_t)over * compInvRatioQ16) >> 16);
        // Normal 16-bit audio and summed stereo returns usually fit a
        // 32-bit numerator. Preserve the wide path for larger inputs.
        uint32_t compressionQ16 = compressedLevel <= 65535
            ? ((uint32_t)compressedLevel << 16) / (uint32_t)detector
            : (uint32_t)(((uint64_t)compressedLevel << 16) / (uint32_t)detector);
        gainQ16 = compMakeupGainQ16 == 65536 ? compressionQ16
            : (uint32_t)(((uint64_t)compressionQ16 * compMakeupGainQ16) >> 16);
      }
      return gainQ16;
    }

    inline int32_t safeCompressionScaleInt(int32_t sample, uint32_t gainQ16) {
      if (gainQ16 == 65536) return sample;
      int64_t output = ((int64_t)sample * gainQ16) >> 16;
      if (output > INT32_MAX) return INT32_MAX;
      if (output < INT32_MIN) return INT32_MIN;
      return (int32_t)output;
    }

    inline int32_t processCompressionSample(int32_t sample, int64_t &detectorQ8) {
      updateCompressionDetectorInt(compressionMagnitude(sample), detectorQ8);
      return safeCompressionScaleInt(sample, compressionGainQ16(detectorQ8));
    }

    /** Recalculate chorus normalization factor to prevent clipping */
    void updateChorusMixNorm() {
      int mixSum = chorusMixInput + chorusMixDelay;
      if (mixSum > 1024) {
        chorusMixNorm = (1024 * 1024) / mixSum; // scale down to unity gain
      } else {
        chorusMixNorm = 1024; // no scaling needed
      }
    }

    /** Publish independently detuned rates to the two stereo LFOs. */
    inline void applyChorusLfoRates() {
      const float detune = chorusStereoDetune * 0.05f;
      chorusLfo.setFreq(max(0.01f, chorusLfoRate * (1.0f - detune)));
      chorusLfo2.setFreq(max(0.01f, chorusLfoRate * (1.0f + detune)));
    }

    bool prepareShapeTable(int size) {
      if (size <= 0) return false;
      if (shapeTable && shapeTableSize == size) return true;
      #if IS_ESP32()
        if (shapeTableHeapAllocation) free(shapeTable);
        else delete[] shapeTable;
        shapeTable = M16MemoryDetail::allocateDspInt16((size_t)size);
        shapeTableHeapAllocation = shapeTable != nullptr;
        if (!shapeTable) shapeTable = new(std::nothrow) int16_t[size];
      #else
        delete[] shapeTable;
        shapeTable = new(std::nothrow) int16_t[size];
      #endif
      shapeTableSize = shapeTable ? size : 0;
      return shapeTable != nullptr;
    }

    /** Set the reverb params */
    void initReverb() {
      initReverb(reverbSize);
    }

    /** Allocate optimized reverb buffers */
    bool allocateReverbBuffers() {
      if (revBuf1 && revBuf2 && revBuf3 && revBuf4) return true;
      // One allocation makes publication all-or-nothing. No partially allocated
      // fast path can be selected if PSRAM/internal heap is exhausted.
      int16_t* storage = nullptr;
      #if IS_ESP32()
      storage = M16MemoryDetail::allocateDspInt16(REV_BUF_SIZE * 4, "reverb buffers");
      #endif
      if (!storage) storage = new(std::nothrow) int16_t[REV_BUF_SIZE * 4]();
      if (!storage) return false;
      memset(storage, 0, REV_BUF_SIZE * 4 * sizeof(int16_t));
      revBuf1 = storage;
      revBuf2 = storage + REV_BUF_SIZE;
      revBuf3 = storage + REV_BUF_SIZE * 2;
      revBuf4 = storage + REV_BUF_SIZE * 3;
      revWritePos = 0;
      return true;
    }

    /** Set the reverb params
    * @size Bigger sizes increase delay line times for better quality but use more memory (x2, x3, x4, etc.)
    */
    void initReverb(float size) {
      reverbSize = size;
      // Always sync integer coefficient with float level
      reverbFeedbackInt = (int16_t)(reverbFeedbackLevel * 1024.0f);

      // Calculate delay times in samples (1/8 of Pd values)
      float d1_ms = 7.5f * size;
      float d2_ms = 8.993f * size;
      float d3_ms = 10.844f * size;
      float d4_ms = 12.118f * size;

      float d1_samp = d1_ms * SAMPLE_RATE * 0.001f;
      float d2_samp = d2_ms * SAMPLE_RATE * 0.001f;
      float d3_samp = d3_ms * SAMPLE_RATE * 0.001f;
      float d4_samp = d4_ms * SAMPLE_RATE * 0.001f;

      // Check if delays fit in optimized buffers
      if (d1_samp < REV_BUF_SIZE && d2_samp < REV_BUF_SIZE &&
          d3_samp < REV_BUF_SIZE && d4_samp < REV_BUF_SIZE &&
          allocateReverbBuffers()) {
        // Use optimized path only after the complete allocation succeeds.
        revDelay1 = d1_samp;
        revDelay2 = d2_samp;
        revDelay3 = d3_samp;
        revDelay4 = d4_samp;
        reverbShimmerMaxOffset = REV_BUF_SIZE - 1;
        useOptimizedReverb = true;
      } else {
        // Fall back to Del-based reverb for large sizes
        delay1.setMaxDelayTime(8 * size); delay2.setMaxDelayTime(9 * size);
        delay3.setMaxDelayTime(11 * size); delay4.setMaxDelayTime(13 * size);
        delay1.setTime(d1_ms); delay1.setLevel(reverbFeedbackLevel); delay1.setFeedback(true); delay1.setFiltered(0);
        delay2.setTime(d2_ms); delay2.setLevel(reverbFeedbackLevel); delay2.setFeedback(true); delay2.setFiltered(0);
        delay3.setTime(d3_ms); delay3.setLevel(reverbFeedbackLevel); delay3.setFeedback(true); delay3.setFiltered(0);
        delay4.setTime(d4_ms); delay4.setLevel(reverbFeedbackLevel); delay4.setFeedback(true); delay4.setFiltered(0);
        // Del::read(offset) offsets from the configured delay tap and only
        // wraps once. Larger offsets can address outside its buffer, so keep
        // the shimmer scan within the delay distance as well as buffer size.
        reverbShimmerMaxOffset = max(1, min((int)delay1.getBufferLength() - 1,
                                             (int)delay1.getDelayLength()));
        useOptimizedReverb = false;
      }
      reverbShimmerPos1 = min((int)reverbShimmerPos1, (int)reverbShimmerMaxOffset);
      reverbShimmerPos2 = min((int)reverbShimmerPos2, (int)reverbShimmerMaxOffset);
      reverbInitiated = true;
    }

    /** Compute reverb - optimized version with inlined buffer operations */
    inline void processReverb(int16_t audioInLeft, int16_t audioInRight) {
      const int16_t renderFeedback = reverbFeedbackInt;
      const int16_t renderDamp = reverbDampCoeff;
      if (useOptimizedReverb) {
        if (!revBuf1 || !revBuf2 || !revBuf3 || !revBuf4) {
          revWetL = revWetR = 0;
          return;
        }
        // Fast path: inlined circular buffer operations with bitwise AND wrap
        uint16_t wp = revWritePos;

        // Input highpass filter to prevent low frequencies entering feedback loop
        // Simple one-pole HPF: y[n] = x[n] - lpf[n], where lpf[n] = lpf[n-1] + (x[n] - lpf[n-1]) * coeff
        // coeff = 64/1024 ≈ 0.0625 gives ~40Hz cutoff at 44.1kHz
        revInputHPF_L += (audioInLeft - revInputHPF_L + 8) >> 4;
        revInputHPF_R += (audioInRight - revInputHPF_R + 8) >> 4;
        int32_t inL = audioInLeft - revInputHPF_L;
        int32_t inR = audioInRight - revInputHPF_R;

        // Read from delay lines (no function call overhead, no filtering, no level scaling)
        int32_t d1 = revBuf1[(wp - revDelay1) & REV_BUF_MASK];
        int32_t d2 = revBuf2[(wp - revDelay2) & REV_BUF_MASK];
        int32_t d3 = revBuf3[(wp - revDelay3) & REV_BUF_MASK];
        int32_t d4 = revBuf4[(wp - revDelay4) & REV_BUF_MASK];

        // Apply feedback level (with rounding to reduce quantization noise)
        d1 = (d1 * renderFeedback + 512) >> 10;
        d2 = (d2 * renderFeedback + 512) >> 10;
        d3 = (d3 * renderFeedback + 512) >> 10;
        d4 = (d4 * renderFeedback + 512) >> 10;

        // Apply dampening lowpass filter (with rounding)
        revFilterStore1 += ((d1 - revFilterStore1) * renderDamp + 512) >> 10;
        revFilterStore2 += ((d2 - revFilterStore2) * renderDamp + 512) >> 10;
        revFilterStore3 += ((d3 - revFilterStore3) * renderDamp + 512) >> 10;
        revFilterStore4 += ((d4 - revFilterStore4) * renderDamp + 512) >> 10;

        // Use filtered values directly (dampening already reduces HF, input HPF handles LF)
        d1 = revFilterStore1;
        d2 = revFilterStore2;
        d3 = revFilterStore3;
        d4 = revFilterStore4;

        // Reverb output is delay-only.  The old output taps were inL+d1 and
        // inR+d2, which added the dry signal twice at intermediate mix values
        // and could drive the public output clipper. Averaging two tanks per
        // channel also keeps the wet endpoint at unity gain.
        revWetL = (d1 + d3) / 2;
        revWetR = (d2 + d4) / 2;

        // Keep shimmer out of the feedback matrix. Reinjecting a correlated
        // delay tap at the tank input can cancel parts of the existing tail.
        applyReverbShimmer(revWetL, revWetR, wp);

        // Mixing matrix (Hadamard-style diffusion)
        revP1 = inL + d1;
        revP2 = inR + d2;
        int32_t p3 = revP1 + revP2;
        int32_t m3 = revP1 - revP2;
        int32_t p4 = d3 + d4;
        int32_t m4 = d3 - d4;

        // Write to delay lines (with rounding for cleaner output)
        int32_t w1 = (p3 + p4 + 1) >> 1;
        int32_t w2 = (m3 + m4 + 1) >> 1;
        int32_t w3 = (p3 - p4 + 1) >> 1;
        int32_t w4 = (m3 - m4 + 1) >> 1;

        // Soft limiting before hard clip for smoother saturation
        if (w1 > 24576) w1 = 24576 + ((w1 - 24576) >> 2);
        else if (w1 < -24576) w1 = -24576 + ((w1 + 24576) >> 2);
        if (w2 > 24576) w2 = 24576 + ((w2 - 24576) >> 2);
        else if (w2 < -24576) w2 = -24576 + ((w2 + 24576) >> 2);
        if (w3 > 24576) w3 = 24576 + ((w3 - 24576) >> 2);
        else if (w3 < -24576) w3 = -24576 + ((w3 + 24576) >> 2);
        if (w4 > 24576) w4 = 24576 + ((w4 - 24576) >> 2);
        else if (w4 < -24576) w4 = -24576 + ((w4 + 24576) >> 2);

        // Final clamp to 16-bit range
        revBuf1[wp] = (w1 > MAX_16) ? MAX_16 : ((w1 < MIN_16) ? MIN_16 : w1);
        revBuf2[wp] = (w2 > MAX_16) ? MAX_16 : ((w2 < MIN_16) ? MIN_16 : w2);
        revBuf3[wp] = (w3 > MAX_16) ? MAX_16 : ((w3 < MIN_16) ? MIN_16 : w3);
        revBuf4[wp] = (w4 > MAX_16) ? MAX_16 : ((w4 < MIN_16) ? MIN_16 : w4);

        // Increment write position with fast wrap
        revWritePos = (wp + 1) & REV_BUF_MASK;
      } else {
        // Legacy path using Del objects — with HPF, dampening, and soft limiting
        // to match the optimized path's audio quality

        // Input HPF to prevent DC/low-freq accumulation in feedback loop
        revInputHPF_L += (audioInLeft - revInputHPF_L + 8) >> 4;
        revInputHPF_R += (audioInRight - revInputHPF_R + 8) >> 4;
        int32_t inL = audioInLeft - revInputHPF_L;
        int32_t inR = audioInRight - revInputHPF_R;

        // Read from delay lines
        int32_t d1 = delay1.read(); int32_t d2 = delay2.read();
        int32_t d3 = delay3.read(); int32_t d4 = delay4.read();

        // Dampening lowpass filter on delay outputs
        revFilterStore1 += ((d1 - revFilterStore1) * renderDamp + 512) >> 10;
        revFilterStore2 += ((d2 - revFilterStore2) * renderDamp + 512) >> 10;
        revFilterStore3 += ((d3 - revFilterStore3) * renderDamp + 512) >> 10;
        revFilterStore4 += ((d4 - revFilterStore4) * renderDamp + 512) >> 10;
        d1 = revFilterStore1; d2 = revFilterStore2;
        d3 = revFilterStore3; d4 = revFilterStore4;

        revWetL = (d1 + d3) / 2;
        revWetR = (d2 + d4) / 2;

        // Add shimmer at the wet output so it cannot change or cancel the
        // reverb tank's internal feedback signal.
        applyReverbShimmer(revWetL, revWetR, 0);

        // Mixing matrix (Hadamard-style diffusion)
        revP1 = inL + d1; revP2 = inR + d2;
        int32_t p3 = revP1 + revP2; int32_t m3 = revP1 - revP2;
        int32_t p4 = d3 + d4; int32_t m4 = d3 - d4;

        // Compute write values
        int32_t w1 = (p3 + p4 + 1) >> 1;
        int32_t w2 = (m3 + m4 + 1) >> 1;
        int32_t w3 = (p3 - p4 + 1) >> 1;
        int32_t w4 = (m3 - m4 + 1) >> 1;

        // Soft limiting before hard clip — prevents harsh clipping in feedback loop
        if (w1 > 24576) w1 = 24576 + ((w1 - 24576) >> 2);
        else if (w1 < -24576) w1 = -24576 + ((w1 + 24576) >> 2);
        if (w2 > 24576) w2 = 24576 + ((w2 - 24576) >> 2);
        else if (w2 < -24576) w2 = -24576 + ((w2 + 24576) >> 2);
        if (w3 > 24576) w3 = 24576 + ((w3 - 24576) >> 2);
        else if (w3 < -24576) w3 = -24576 + ((w3 + 24576) >> 2);
        if (w4 > 24576) w4 = 24576 + ((w4 - 24576) >> 2);
        else if (w4 < -24576) w4 = -24576 + ((w4 + 24576) >> 2);

        delay1.write(w1); delay2.write(w2);
        delay3.write(w3); delay4.write(w4);
      }
    }

    /** Add a light, moving-delay shimmer tap to the wet output.
     * Two read heads crossfade while their offsets move by one sample per
     * sample, creating the same rising-delay impression as pVerb's shimmer.
     * Keeping this outside the feedback matrix avoids phase cancellation
     * changing the tank's existing reverb tail.
     * Disabled by default, so the normal reverb path has only one branch.
     */
    inline void applyReverbShimmer(int32_t &wetL, int32_t &wetR, uint16_t writePos) {
      const int32_t amount = reverbShimmer;
      if (amount == 0 || reverbShimmerMaxOffset < 128) return;

      if (reverbShimmerFade >= 32768) {
        reverbShimmerFade -= 32768;
        reverbShimmerPos1 = reverbShimmerPos2;
        // A small xorshift avoids rand() and its library/locking overhead in
        // the audio callback while varying the incoming delay head.
        reverbShimmerRandom ^= reverbShimmerRandom << 13;
        reverbShimmerRandom ^= reverbShimmerRandom >> 17;
        reverbShimmerRandom ^= reverbShimmerRandom << 5;
        reverbShimmerPos2 = 128 + (reverbShimmerRandom % (reverbShimmerMaxOffset - 127));
        reverbShimmerRandom ^= reverbShimmerRandom << 13;
        reverbShimmerRandom ^= reverbShimmerRandom >> 17;
        reverbShimmerRandom ^= reverbShimmerRandom << 5;
        reverbShimmerFadeStep = 8 + (reverbShimmerRandom & 7);
      }

      int32_t tapL1, tapL2, tapR1, tapR2;
      if (useOptimizedReverb) {
        const int readL1 = (writePos - reverbShimmerPos1) & REV_BUF_MASK;
        const int readL2 = (writePos - reverbShimmerPos2) & REV_BUF_MASK;
        const int readR1 = (writePos - reverbShimmerPos1) & REV_BUF_MASK;
        const int readR2 = (writePos - reverbShimmerPos2) & REV_BUF_MASK;
        tapL1 = revBuf1[readL1]; tapL2 = revBuf1[readL2];
        tapR1 = revBuf2[readR1]; tapR2 = revBuf2[readR2];
      } else {
        // Del::read(offset) adds its offset to a fixed delay tap, unlike the
        // optimized reader which subtracts the moving head from writePos.
        // Reverse the offset here so the head advances two samples per output
        // sample in both paths and keeps the octave-up pitch motion.
        const int offset1 = reverbShimmerMaxOffset - reverbShimmerPos1;
        const int offset2 = reverbShimmerMaxOffset - reverbShimmerPos2;
        tapL1 = delay1.read(offset1); tapL2 = delay1.read(offset2);
        tapR1 = delay2.read(offset1); tapR2 = delay2.read(offset2);
      }

      const int32_t weight1 = 32767 - reverbShimmerFade;
      int32_t shimmerL = (tapL1 * weight1 + tapL2 * reverbShimmerFade) >> 15;
      int32_t shimmerR = (tapR1 * weight1 + tapR2 * reverbShimmerFade) >> 15;
      // The moving tap is an additional wet voice, not part of the tank's
      // feedback. Match pVerb's nominal half-level shimmer contribution.
      wetL += ((shimmerL * amount) >> 8) >> 0; // >> 0 is a no-op but keeps the same math structure as pVerb
      wetR += ((shimmerR * amount) >> 8) >> 0;

      ++reverbShimmerFade;
      // Fade rate is represented as a phase increment to stay in integer math.
      reverbShimmerFade += reverbShimmerFadeStep - 1;
      reverbShimmerPos1 = reverbShimmerPos1 ? reverbShimmerPos1 - 1 : reverbShimmerMaxOffset;
      reverbShimmerPos2 = reverbShimmerPos2 ? reverbShimmerPos2 - 1 : reverbShimmerMaxOffset;
    }

    void initChorus() {
      #if IS_ESP32()
        // Prefer internal RAM for a small LFO table; otherwise try PSRAM
        chorusLfoTable = M16MemoryDetail::allocateDspInt16(FULL_TABLE_SIZE, "chorus LFO");
        if (!chorusLfoTable) {
          chorusLfoTable = new int16_t[FULL_TABLE_SIZE];
          Serial.println("Chorus LFO in regular RAM");
        }
      #else
        chorusLfoTable = new int16_t[FULL_TABLE_SIZE];
      #endif
      Osc::triGen(chorusLfoTable); // shared triangle LFO for both delay lines
      chorusLfo.setTable(chorusLfoTable);
      chorusLfo2.setTable(chorusLfoTable);
      chorusLfo.setPhase(0.0f);
      chorusLfo2.setPhase(0.0f);
      applyChorusLfoRates();
      chorusDelay.setMaxDelayTime(chorusDelayTime + 3);
      chorusDelay2.setMaxDelayTime(chorusDelayTime2 + 3);
      setChorusFeedback(chorusFeedback);
      chorusInitiated = true;
    }
};

#endif /* FX_H_ */
