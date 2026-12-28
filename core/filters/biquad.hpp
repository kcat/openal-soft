#ifndef CORE_FILTERS_BIQUAD_HPP
#define CORE_FILTERS_BIQUAD_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

#include "cemath.hpp"
#include "opthelper_macros.hpp"


/* Filters implementation is based on the "Cookbook formulae for audio
 * EQ biquad filter coefficients" by Robert Bristow-Johnson
 * http://www.musicdsp.org/files/Audio-EQ-Cookbook.txt
 */
/* Implementation note: For the shelf and peaking filters, the specified gain
 * is for the centerpoint of the transition band. This better fits EFX filter
 * behavior, which expects the shelf's reference frequency to reach the given
 * gain. To set the gain for the shelf or peak itself, use the square root of
 * the desired linear gain (or halve the dB gain).
 */

enum class BiquadType {
    /** EFX-style low-pass filter, specifying a gain and reference frequency. */
    HighShelf,
    /** EFX-style high-pass filter, specifying a gain and reference frequency. */
    LowShelf,
    /** Peaking filter, specifying a gain and reference frequency. */
    Peaking,

    /** Low-pass cut-off filter, specifying a cut-off frequency. */
    LowPass,
    /** High-pass cut-off filter, specifying a cut-off frequency. */
    HighPass,
    /** Band-pass filter, specifying a center frequency. */
    BandPass,
};

class BiquadFilter {
    enum class State : std::uint8_t {
        Initial,
        Normal,
    };

    struct Coefficients {
        /* Transfer function coefficients "b" (numerator) */
        float mB0{1.0f}, mB1{0.0f}, mB2{0.0f};
        /* Transfer function coefficients "a" (denominator; a0 is pre-applied). */
        float mA1{0.0f}, mA2{0.0f};
    };

    /* Last two delayed components for direct form II. */
    float mZ1{0.0f}, mZ2{0.0f};
    Coefficients mCurrentCoeffs;
    Coefficients mTargetCoeffs;
    State mState{State::Initial};
    std::uint16_t mCounter{0};

    auto updateState(bool is_diff) noexcept NONBLOCKING;
    auto setParams(BiquadType type, float w0, float gain, float rcpQ) noexcept NONBLOCKING -> void;

    /**
     * Calculates the rcpQ (i.e. 1/Q) coefficient for shelving filters, using
     * the reference gain and shelf slope parameter.
     * \param gain 0 < gain
     * \param slope 0 < slope <= 1
     */
    static constexpr
    auto rcpQFromSlope(float const gain, float const slope) noexcept NONBLOCKING -> float
    { return ce::sqrt((gain + 1.0f/gain)*(1.0f/slope - 1.0f) + 2.0f); }

    /**
     * Calculates the rcpQ (i.e. 1/Q) coefficient for filters, using the
     * normalized frequency angle and bandwidth.
     * \param w0 0 < w0 < pi.
     * \param bandwidth 0 < bandwidth
     */
    static
    auto rcpQFromBandwidth(float const w0, float const bandwidth) noexcept NONBLOCKING -> float
    { return 2.0f*std::sinh(std::log(2.0f)/2.0f*bandwidth*w0/std::sin(w0)); }

    auto processStep(std::span<float const> src, std::span<float> dst) noexcept NONBLOCKING
        -> void;
    auto dualProcessStep(BiquadFilter& other, std::span<float const> src, std::span<float> dst)
        noexcept NONBLOCKING -> void;

public:
    void clear() noexcept NONBLOCKING
    {
        mZ1 = mZ2 = 0.0f;
        mState = State::Initial;
        mCounter = 0;
    }

    /**
     * Sets the filter state for the specified filter type and its parameters.
     *
     * \param type The type of filter to apply.
     * \param f0norm The normalized reference frequency (ref / sample_rate).
     * This is the center point for the Shelf, Peaking, and BandPass filter
     * types, or the cutoff frequency for the LowPass and HighPass filter
     * types.
     * \param gain The gain for the reference frequency response. Only used by
     * the Shelf and Peaking filter types.
     * \param slope Slope steepness of the transition band.
     */
    void setParamsFromSlope(BiquadType const type, float const f0norm, float gain,
        float const slope) noexcept NONBLOCKING
    {
        const auto w0 = std::numbers::pi_v<float>*2.0f * std::clamp(f0norm, 0.00390625f, 0.49f);
        gain = std::clamp(gain, 0.001f, 1'000.0f); /* Limit -60dB...+60dB */
        setParams(type, w0, gain, rcpQFromSlope(gain, slope));
    }

    /**
     * Sets the filter state for the specified filter type and its parameters.
     *
     * \param type The type of filter to apply.
     * \param f0norm The normalized reference frequency (ref / sample_rate).
     * This is the center point for the Shelf, Peaking, and BandPass filter
     * types, or the cutoff frequency for the LowPass and HighPass filter
     * types.
     * \param gain The gain for the reference frequency response. Only used by
     * the Shelf and Peaking filter types.
     * \param bandwidth Normalized bandwidth of the transition band.
     */
    void setParamsFromBandwidth(BiquadType const type, float const f0norm, float const gain,
        float const bandwidth) noexcept NONBLOCKING
    {
        const auto w0 = std::numbers::pi_v<float>*2.0f * std::clamp(f0norm, 0.00390625f, 0.49f);
        setParams(type, w0, gain, rcpQFromBandwidth(w0, bandwidth));
    }

    void copyParamsFrom(BiquadFilter const &other) noexcept NONBLOCKING;

    void process(std::span<float const> src, std::span<float> dst) noexcept NONBLOCKING;
    /** Processes this filter and the other at the same time. */
    void dualProcess(BiquadFilter& other, std::span<float const> src, std::span<float> dst)
        noexcept NONBLOCKING;

    /* Rather hacky. It's just here to support "manual" processing. */
    [[nodiscard]]
    auto getComponents() const noexcept NONBLOCKING -> std::array<float, 2> { return {mZ1,mZ2}; }
    void setComponents(float const z1, float const z2) noexcept NONBLOCKING { mZ1 = z1; mZ2 = z2; }
    [[nodiscard]]
    auto processOne(float const in, float &z1, float &z2) const noexcept NONBLOCKING -> float
    {
        const auto out = in*mTargetCoeffs.mB0 + z1;
        z1 = in*mTargetCoeffs.mB1 - out*mTargetCoeffs.mA1 + z2;
        z2 = in*mTargetCoeffs.mB2 - out*mTargetCoeffs.mA2;
        return out;
    }
};

struct DualBiquad {
    BiquadFilter& f0;
    BiquadFilter& f1;

    auto process(std::span<float const> const src, std::span<float> const dst) const noexcept
        NONBLOCKING -> void
    { f0.dualProcess(f1, src, dst); }
};

#endif /* CORE_FILTERS_BIQUAD_HPP */
