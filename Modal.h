/*
 * Modal.h
 *
 * A single damped modal resonator. Combine instances in parallel for percussion.
 *
 * by Andrew R. Brown 2026
 * 
 * This file is part of the M16 audio library, it relies on M16.h
 * 
 * M16 is licensed under a Creative Commons Attribution-NonCommercial-ShareAlike
 * 4.0 International License.
 */

#ifndef MODAL_H_
#define MODAL_H_

#include "M16.h"
#include <math.h>
#include <stdint.h>
#include <limits.h>

class Modal {
public:
    /** Construct one silent resonance, tuned to 440 Hz with a one-second T60 decay. */
    Modal() { updateCoefficients(); }

    /** Set frequency in Hz. Zero or >= 45% of the sample rate silences and
     * clears the mode instead of folding/clamping high partials together.
     * Positive frequencies below 1 Hz clamp to 1 Hz; nonfinite values and
     * negative frequencies are ignored. Set M16's sample rate before configuring
     * modes in setup.
     * Setters also refresh coefficients if the sample rate has changed.
     *
     * All methods require one owner (normally audioUpdate, or setup before
     * audio starts). For cross-core control, hand prepared silent copies or
     * parameter snapshots to that owner; setters are not concurrent-safe.
     */
    void setFreq(float frequency) {
        if (!isfinite(frequency) || frequency < 0.0f) return;
        if (frequency > 0.0f && frequency < 1.0f) frequency = 1.0f;
        if (frequency == frequencyHz && coefficientSampleRate == SAMPLE_RATE) return;
        frequencyHz = frequency;
        updateCoefficients();
    }

    /** Set the ringing time in milliseconds, measured as T60 decay:
     * after excitation stops, amplitude falls to one-thousandth (60 dB down)
     * in this time. This is a natural decay, not a timed switch to silence.
     * Positive times clamp to 1..60000 ms. Zero silences and clears the mode.
     * Negative/nonfinite values are ignored. Changes preserve ringing state
     * while enabled; ramp large changes in the owner if a smooth change is wanted.
     */
    void setDecay(float milliseconds) {
        if (!isfinite(milliseconds) || milliseconds < 0.0f) return;
        if (milliseconds > 60000.0f) milliseconds = 60000.0f;
        if (milliseconds > 0.0f && milliseconds < 1.0f) milliseconds = 1.0f;
        if (milliseconds == decayMs && coefficientSampleRate == SAMPLE_RATE) return;
        decayMs = milliseconds;
        updateCoefficients();
    }

    /** Return the configured resonant frequency in Hz. */
    float getFreq() const { return frequencyHz; }
    /** Return the configured T60 decay time in milliseconds. */
    float getDecay() const { return decayMs; }

    /** Apply a brief pitch offset from a prepared copy with matching tuning
     * and decay. Call at control intervals on the audio owner. Supports
     * +/- one octave, limiting the shifted frequency to 45% of sample rate.
     * A ratio of 1 restores the original coefficients exactly.
     */
    inline void setTransientPitch(const Modal& base, float ratio) {
        if (!enabled || !base.enabled) return;
        const float rate = base.coefficientSampleRate;
        const float shifted = fminf(base.frequencyHz * ratio, 0.45f * rate);
        // Evaluate the half angle, then double it for an accurate octave sweep.
        const float half = (shifted - base.frequencyHz) * (3.141592653589793f / rate);
        const float squared = half * half;
        const float sine = half * (1.0f - squared * (1.0f / 6.0f - squared *
                           (1.0f / 120.0f - squared / 5040.0f)));
        const float cosine = 1.0f - squared * (0.5f - squared *
                             (1.0f / 24.0f - squared / 720.0f));
        const float c = cosine * cosine - sine * sine;
        const float s = 2.0f * sine * cosine;
        rotationReal = base.rotationReal * c - base.rotationImaginary * s;
        rotationImaginary = base.rotationImaginary * c + base.rotationReal * s;
    }

    /** Stop the current ringing immediately, retaining tuning and decay settings. */
    void reset() { realState = imaginaryState = 0.0f; }

    /** Process the next input sample and return the resonating output sample.
     * Input uses signed audio sample units, not a normalized 0..1 volume.
     * Pass a strike or other excitation; next() alone supplies zero and lets
     * the mode ring. Shape mallet softness before this call with a filter;
     * setDecay() controls how long the body rings.
     * An isolated impulse A produces A*r^n*sin(n*w), starting with a zero
     * output sample. Its sinusoidal amplitude is approximately |A|, independent
     * of decay (no unity-resonance normalization). Repeated strikes add energy.
     *
     * Floating-point state retains fractional tails and headroom. Output is
     * truncated to integer sample units and saturated only at INT32 limits;
     * mix in a wide accumulator and apply final gain/clip16 at the DAC boundary.
     * No allocation, locks or transcendental functions occur here.
     */
    inline int32_t next(int32_t excitation = 0) {
        if (!enabled) return 0;
        const float previousReal = realState;
        realState = rotationReal * previousReal - rotationImaginary * imaginaryState
                  + (float)excitation;
        imaginaryState = rotationImaginary * previousReal + rotationReal * imaginaryState;
        // Both quadratures must be quiet: a zero crossing is not silence.
        if (excitation == 0 && fabsf(realState) < 0.0001f &&
            fabsf(imaginaryState) < 0.0001f) reset();
        if (imaginaryState >= 2147483648.0f) return INT32_MAX;
        if (imaginaryState <= -2147483648.0f) return INT32_MIN;
        return (int32_t)imaginaryState;
    }

private:
    float frequencyHz = 440.0f;
    float decayMs = 1000.0f;
    int coefficientSampleRate = 0;
    float rotationReal = 0.0f;
    float rotationImaginary = 0.0f;
    float realState = 0.0f;
    float imaginaryState = 0.0f;
    bool enabled = false;

    void updateCoefficients() {
        coefficientSampleRate = SAMPLE_RATE;
        enabled = coefficientSampleRate > 0 && frequencyHz > 0.0f &&
                  frequencyHz < 0.45f * coefficientSampleRate && decayMs > 0.0f;
        if (!enabled) {
            reset();
            return;
        }
        const float angle = 6.283185307179586f * frequencyHz / coefficientSampleRate;
        const float radius = expf(-6907.755278982137f /
                                  (coefficientSampleRate * decayMs));
        // Damped complex rotation: four multiplies/sample, with no subtraction
        // of nearly equal delayed outputs at low frequency. The two states
        // represent quadratures, not two successive output samples.
        rotationReal = radius * cosf(angle);
        rotationImaginary = radius * sinf(angle);
    }
};

#endif /* MODAL_H_ */
