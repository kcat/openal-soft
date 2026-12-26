
#include "config.h"

#include "opthelper_macros.hpp"

#if HAVE_CXXMODULES
import common.std;
import common.stdext;

import core.filters.biquad;
import gsl;

#else

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <ranges>

#include "core/filters/biquad.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#endif


namespace {

/* The number of steps for the filter to transition from the current to target
 * coefficients. More steps create a smoother transition, but increases the
 * amount of time to reach the target coefficients.
 */
constexpr auto InterpSteps = 8u;
/* The number of sample frames to process for each interpolation step. More
 * sample frames improve performance, but increases the amount of time to reach
 * the target coefficients.
 */
constexpr auto SamplesPerStep = 32u;
constexpr auto SamplesPerStepMask = SamplesPerStep - 1u;

static_assert(std::has_single_bit(SamplesPerStep), "SamplesPerStep must be a power of 2");

/* Sets dst to the given value, returns true if it's meaningfully different. */
[[nodiscard]]
auto check_set(float &dst, float const value) noexcept NONBLOCKING -> bool
{
    const auto is_diff = !(std::abs(value - dst) <= 0.015625f/* 1/64 */);
    dst = value;
    return is_diff;
}

} // namespace


auto BiquadFilter::updateState(bool const is_diff) noexcept NONBLOCKING
{
    switch(mState)
    {
    case State::Initial:
        break;

    case State::Normal:
        if(is_diff)
        {
            mState = State::Fading;
            mCounter = gsl::narrow_cast<std::uint16_t>(InterpSteps*SamplesPerStep
                + SamplesPerStepMask);
        }
        else
            mCurrentCoeffs = mTargetCoeffs;
        break;

    case State::Fading:
        if(is_diff)
            mCounter = gsl::narrow_cast<std::uint16_t>((InterpSteps*SamplesPerStep)
                | (mCounter&SamplesPerStepMask));
        break;
    }
}

auto BiquadFilter::setParams(BiquadType const type, float const f0norm, float gain,
    float const rcpQ) noexcept NONBLOCKING -> void
{
    /* HACK: Limit gain to -100dB. This shouldn't ever happen, all callers
     * already clamp to minimum of 0.001, or have a limited range of values
     * that don't go below 0.126. But it seems to with some callers. This needs
     * to be investigated.
     */
    gain = std::max(gain, 0.00001f);

    auto const w0 = std::numbers::pi_v<float>*2.0f * std::min(f0norm, 0.49f);
    auto const sin_w0 = std::sin(w0);
    auto const cos_w0 = std::cos(w0);
    auto const alpha = sin_w0/2.0f * rcpQ;

    auto sqrtgain_alpha_2 = float{};
    auto a = std::array<float, 3>{{1.0f, 0.0f, 0.0f}};
    auto b = std::array<float, 3>{{1.0f, 0.0f, 0.0f}};

    /* Calculate filter coefficients depending on filter type */
    switch(type)
    {
    case BiquadType::HighShelf:
        sqrtgain_alpha_2 = 2.0f * std::sqrt(gain) * alpha;
        b[0] =       gain*((gain+1.0f) + (gain-1.0f)*cos_w0 + sqrtgain_alpha_2);
        b[1] = -2.0f*gain*((gain-1.0f) + (gain+1.0f)*cos_w0                   );
        b[2] =       gain*((gain+1.0f) + (gain-1.0f)*cos_w0 - sqrtgain_alpha_2);
        a[0] =             (gain+1.0f) - (gain-1.0f)*cos_w0 + sqrtgain_alpha_2;
        a[1] =  2.0f*     ((gain-1.0f) - (gain+1.0f)*cos_w0                   );
        a[2] =             (gain+1.0f) - (gain-1.0f)*cos_w0 - sqrtgain_alpha_2;
        break;
    case BiquadType::LowShelf:
        sqrtgain_alpha_2 = 2.0f * std::sqrt(gain) * alpha;
        b[0] =       gain*((gain+1.0f) - (gain-1.0f)*cos_w0 + sqrtgain_alpha_2);
        b[1] =  2.0f*gain*((gain-1.0f) - (gain+1.0f)*cos_w0                   );
        b[2] =       gain*((gain+1.0f) - (gain-1.0f)*cos_w0 - sqrtgain_alpha_2);
        a[0] =             (gain+1.0f) + (gain-1.0f)*cos_w0 + sqrtgain_alpha_2;
        a[1] = -2.0f*     ((gain-1.0f) + (gain+1.0f)*cos_w0                   );
        a[2] =             (gain+1.0f) + (gain-1.0f)*cos_w0 - sqrtgain_alpha_2;
        break;
    case BiquadType::Peaking:
        b[0] =  1.0f + alpha * gain;
        b[1] = -2.0f * cos_w0;
        b[2] =  1.0f - alpha * gain;
        a[0] =  1.0f + alpha / gain;
        a[1] = -2.0f * cos_w0;
        a[2] =  1.0f - alpha / gain;
        break;

    case BiquadType::LowPass:
        b[0] = (1.0f - cos_w0) / 2.0f;
        b[1] =  1.0f - cos_w0;
        b[2] = (1.0f - cos_w0) / 2.0f;
        a[0] =  1.0f + alpha;
        a[1] = -2.0f * cos_w0;
        a[2] =  1.0f - alpha;
        break;
    case BiquadType::HighPass:
        b[0] =  (1.0f + cos_w0) / 2.0f;
        b[1] = -(1.0f + cos_w0);
        b[2] =  (1.0f + cos_w0) / 2.0f;
        a[0] =   1.0f + alpha;
        a[1] =  -2.0f * cos_w0;
        a[2] =   1.0f - alpha;
        break;
    case BiquadType::BandPass:
        b[0] =  alpha;
        b[1] =  0.0f;
        b[2] = -alpha;
        a[0] =  1.0f + alpha;
        a[1] = -2.0f * cos_w0;
        a[2] =  1.0f - alpha;
        break;
    }

    auto is_diff = check_set(mTargetCoeffs.mB0, b[0] / a[0]);
    is_diff |= check_set(mTargetCoeffs.mB1, b[1] / a[0]);
    is_diff |= check_set(mTargetCoeffs.mB2, b[2] / a[0]);
    is_diff |= check_set(mTargetCoeffs.mA1, a[1] / a[0]);
    is_diff |= check_set(mTargetCoeffs.mA2, a[2] / a[0]);
    updateState(is_diff);
}

void BiquadFilter::copyParamsFrom(BiquadFilter const& other) noexcept NONBLOCKING
{
    auto is_diff = check_set(mTargetCoeffs.mB0, other.mTargetCoeffs.mB0);
    is_diff |= check_set(mTargetCoeffs.mB1, other.mTargetCoeffs.mB1);
    is_diff |= check_set(mTargetCoeffs.mB2, other.mTargetCoeffs.mB2);
    is_diff |= check_set(mTargetCoeffs.mA1, other.mTargetCoeffs.mA1);
    is_diff |= check_set(mTargetCoeffs.mA2, other.mTargetCoeffs.mA2);
    updateState(is_diff);
}


auto BiquadFilter::processStep(std::span<float const> const src, std::span<float> const dst)
    noexcept NONBLOCKING -> void
{
    auto z1 = mZ1;
    auto z2 = mZ2;
    auto const coeffs = mCurrentCoeffs;

    /* Processing loop is Transposed Direct Form II. This requires less storage
     * compared to Direct Form I (only two delay components, instead of a four-
     * sample history; the last two inputs and outputs), and works better for
     * floating-point which favors summing similarly-sized values while being
     * less bothered by overflow.
     *
     * See: http://www.earlevel.com/main/2003/02/28/biquads/
     */
    std::ranges::transform(src, dst.begin(), [&z1, &z2, coeffs](float const x) noexcept -> float
    {
        auto const y = x*coeffs.mB0 + z1;
        z1 = x*coeffs.mB1 - y*coeffs.mA1 + z2;
        z2 = x*coeffs.mB2 - y*coeffs.mA2;
        return y;
    });

    mZ1 = z1;
    mZ2 = z2;
}

auto BiquadFilter::process(std::span<float const> src, std::span<float> dst) noexcept NONBLOCKING
    -> void
{
    if(mState == State::Initial) [[unlikely]]
    {
        mCurrentCoeffs = mTargetCoeffs;
        mState = State::Normal;
        mCounter = 0;
    }
    else if(mState == State::Fading)
    {
        auto counter = mCounter / SamplesPerStep;
        auto steprem = std::size_t{mCounter&SamplesPerStepMask} + 1;
        while(counter > 0)
        {
            auto const td = std::min(steprem, src.size());
            processStep(src.first(td), dst);

            steprem -= td;
            if(steprem)
            {
                mCounter = gsl::narrow_cast<std::uint16_t>((SamplesPerStep - steprem)
                    | (counter*SamplesPerStep));
                return;
            }

            src = src.subspan(td);
            dst = dst.subspan(td);

            steprem = SamplesPerStep;
            --counter;
            if(not counter)
            {
                mCurrentCoeffs = mTargetCoeffs;
                mState = State::Normal;
                mCounter = 0;
                break;
            }

            auto const alpha = 1.0f / static_cast<float>(counter+1);
            mCurrentCoeffs.mB0 = al::lerp(mCurrentCoeffs.mB0, mTargetCoeffs.mB0, alpha);
            mCurrentCoeffs.mB1 = al::lerp(mCurrentCoeffs.mB1, mTargetCoeffs.mB1, alpha);
            mCurrentCoeffs.mB2 = al::lerp(mCurrentCoeffs.mB2, mTargetCoeffs.mB2, alpha);
            mCurrentCoeffs.mA1 = al::lerp(mCurrentCoeffs.mA1, mTargetCoeffs.mA1, alpha);
            mCurrentCoeffs.mA2 = al::lerp(mCurrentCoeffs.mA2, mTargetCoeffs.mA2, alpha);

            if(src.empty())
            {
                mCounter = gsl::narrow_cast<std::uint16_t>((counter*SamplesPerStep)
                    | SamplesPerStepMask);
                return;
            }
        }
    }

    if(mState == State::Normal)
        processStep(src, dst);
}


void BiquadFilter::dualProcessStep(BiquadFilter& other, std::span<float const> const src,
    std::span<float> const dst) noexcept NONBLOCKING
{
    ASSUME(this != &other);
    auto z01 = mZ1;
    auto z02 = mZ2;
    auto const coeffs0 = mCurrentCoeffs;
    auto z11 = other.mZ1;
    auto z12 = other.mZ2;
    auto const coeffs1 = other.mCurrentCoeffs;

    std::ranges::transform(src, dst.begin(), [&z01,&z02,&z11,&z12,coeffs0,coeffs1](float const x0)
        noexcept -> float
    {
        auto const y0 = x0*coeffs0.mB0 + z01;
        z01 = x0*coeffs0.mB1 - y0*coeffs0.mA1 + z02;
        z02 = x0*coeffs0.mB2 - y0*coeffs0.mA2;
        auto const x1 = y0;

        auto const y1 = x1*coeffs1.mB0 + z11;
        z11 = x1*coeffs1.mB1 - y1*coeffs1.mA1 + z12;
        z12 = x1*coeffs1.mB2 - y1*coeffs1.mA2;
        return y1;
    });

    mZ1 = z01;
    mZ2 = z02;
    other.mZ1 = z11;
    other.mZ2 = z12;
}

void BiquadFilter::dualProcess(BiquadFilter& other, std::span<float const> src,
    std::span<float> dst) noexcept NONBLOCKING
{
    ASSUME(this != &other);

    if(mState == State::Initial) [[unlikely]]
    {
        mCurrentCoeffs = mTargetCoeffs;
        mState = State::Normal;
        mCounter = 0;
    }
    if(other.mState == State::Initial) [[unlikely]]
    {
        other.mCurrentCoeffs = other.mTargetCoeffs;
        other.mState = State::Normal;
        other.mCounter = 0;
    }

    if(mState == State::Fading or other.mState == State::Fading)
    {
        auto counter = mState == State::Fading ? mCounter/SamplesPerStep : 0u;
        auto steprem = mState == State::Fading ? std::size_t{mCounter&SamplesPerStepMask}+1
            : std::size_t{0};
        if(other.mState == State::Fading)
        {
            counter = std::max(other.mCounter/SamplesPerStep, counter);
            steprem = std::max(std::size_t{other.mCounter&SamplesPerStepMask}+1, steprem);
        }

        while(counter > 0)
        {
            auto const td = std::min(steprem, src.size());
            dualProcessStep(other, src.first(td), dst);

            steprem -= td;
            if(steprem)
            {
                counter = (counter*SamplesPerStep) | gsl::narrow_cast<unsigned>(steprem-1);
                mCounter = gsl::narrow_cast<std::uint16_t>(counter * (mState == State::Fading));
                other.mCounter = gsl::narrow_cast<std::uint16_t>(counter
                    * (other.mState == State::Fading));
                return;
            }
            steprem = SamplesPerStep;

            src = src.subspan(td);
            dst = dst.subspan(td);

            --counter;
            if(not counter)
            {
                mCurrentCoeffs = mTargetCoeffs;
                mState = State::Normal;
                mCounter = 0;
                other.mCurrentCoeffs = other.mTargetCoeffs;
                other.mState = State::Normal;
                other.mCounter = 0;
                break;
            }

            auto const alpha = 1.0f / static_cast<float>(counter+1);
            mCurrentCoeffs.mB0 = al::lerp(mCurrentCoeffs.mB0, mTargetCoeffs.mB0, alpha);
            mCurrentCoeffs.mB1 = al::lerp(mCurrentCoeffs.mB1, mTargetCoeffs.mB1, alpha);
            mCurrentCoeffs.mB2 = al::lerp(mCurrentCoeffs.mB2, mTargetCoeffs.mB2, alpha);
            mCurrentCoeffs.mA1 = al::lerp(mCurrentCoeffs.mA1, mTargetCoeffs.mA1, alpha);
            mCurrentCoeffs.mA2 = al::lerp(mCurrentCoeffs.mA2, mTargetCoeffs.mA2, alpha);
            other.mCurrentCoeffs.mB0 = al::lerp(other.mCurrentCoeffs.mB0, other.mTargetCoeffs.mB0,
                alpha);
            other.mCurrentCoeffs.mB1 = al::lerp(other.mCurrentCoeffs.mB1, other.mTargetCoeffs.mB1,
                alpha);
            other.mCurrentCoeffs.mB2 = al::lerp(other.mCurrentCoeffs.mB2, other.mTargetCoeffs.mB2,
                alpha);
            other.mCurrentCoeffs.mA1 = al::lerp(other.mCurrentCoeffs.mA1, other.mTargetCoeffs.mA1,
                alpha);
            other.mCurrentCoeffs.mA2 = al::lerp(other.mCurrentCoeffs.mA2, other.mTargetCoeffs.mA2,
                alpha);

            if(src.empty())
            {
                counter = (counter*SamplesPerStep) | SamplesPerStepMask;
                mCounter = gsl::narrow_cast<std::uint16_t>(counter * (mState == State::Fading));
                other.mCounter = gsl::narrow_cast<std::uint16_t>(counter
                    * (other.mState == State::Fading));
                return;
            }
        }
    }

    if(not src.empty())
        dualProcessStep(other, src, dst);
}
