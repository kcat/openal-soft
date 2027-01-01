/**
 * This file is part of the OpenAL Soft cross platform audio library
 *
 * Copyright (C) 2019 by Anis A. Hireche
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * * Redistributions of source code must retain the above copyright notice,
 *   this list of conditions and the following disclaimer.
 *
 * * Redistributions in binary form must reproduce the above copyright notice,
 *   this list of conditions and the following disclaimer in the documentation
 *   and/or other materials provided with the distribution.
 *
 * * Neither the name of Spherical-Harmonic-Transform nor the names of its
 *   contributors may be used to endorse or promote products derived from
 *   this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#include "alc/effects/base.h"
#include "core/bufferline.h"
#include "opthelper_macros.hpp"

#if HAVE_CXXMODULES
import std;
import common.stdext;

import core.ambi_utils;
import core.context;
import core.device;
import core.effects.base;
import core.effectslot;
import core.mixer;
import core.mixparams;
import intrusive_ptr;

#else

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <ranges>
#include <span>
#include <variant>

#include "core/ambidefs.h"
#include "core/context.h"
#include "core/device.h"
#include "core/effects/base.hpp"
#include "core/effectslot.h"
#include "core/mixer.hpp"
#include "core/mixparams.hpp"
#include "intrusive_ptr.hpp"
#include "numeric.hpp"
#include "zudl.hpp"
#endif

struct BufferStorage;

namespace {

constexpr auto MaxUpdateSamples = 256_uz;
constexpr auto NumFormants = 4_uz;
constexpr auto RcpQFactor = 1.0f / 5.0f;
enum : std::size_t {
    VowelAIndex,
    VowelBIndex,
    NumFilters
};

constexpr auto WaveformFracBits = 24_uz;
constexpr auto WaveformFracOne = 1_uz << WaveformFracBits;
constexpr auto WaveformFracMask = WaveformFracOne - 1;

inline auto Sin(unsigned const index) noexcept NONBLOCKING -> float
{
    constexpr auto scale = std::numbers::pi_v<float>*2.0f / float{WaveformFracOne};
    return std::sin(static_cast<float>(index) * scale)*0.5f + 0.5f;
}

inline auto Saw(unsigned const index) noexcept NONBLOCKING -> float
{ return static_cast<float>(index) / float{WaveformFracOne}; }

inline auto Triangle(unsigned const index) noexcept NONBLOCKING -> float
{ return std::fabs(static_cast<float>(index)*(2.0f/WaveformFracOne) - 1.0f); }

inline auto Half(unsigned) noexcept NONBLOCKING -> float { return 0.5f; }

template<float(&func)(unsigned) noexcept NONBLOCKING>
void Oscillate(std::span<float> const dst, unsigned index, unsigned const step) noexcept
    NONBLOCKING
{
    std::ranges::generate(dst, [&index,step]
    {
        index += step;
        index &= WaveformFracMask;
        return func(index);
    });
}

struct FormantFilter {
    float mCoeff{0.0f};
    float mGain{1.0f};
    float mS1{0.0f};
    float mS2{0.0f};

    FormantFilter() = default;
    FormantFilter(float f0norm, float gain)
      : mCoeff{std::tan(std::numbers::pi_v<float> * std::min(f0norm, 0.49f))}, mGain{gain}
    { }

    void process(const float *samplesIn, float *samplesOut, const size_t numInput) noexcept
    {
        /* A state variable filter from a topology-preserving transform.
         * Based on a talk given by Ivan Cohen: https://www.youtube.com/watch?v=esjHXGPyrhg
         */
        const auto g = mCoeff;
        const auto gain = mGain;
        const auto h = 1.0f / (1.0f + (g*RcpQFactor) + (g*g));
        const auto coeff = RcpQFactor + g;
        auto s1 = mS1;
        auto s2 = mS2;

        const auto input = std::span{samplesIn, numInput};
        const auto output = std::span{samplesOut, numInput};
        std::ranges::transform(input, output, output.begin(),
            [g,gain,h,coeff,&s1,&s2](const float in, const float out) noexcept -> float
        {
            const auto H = (in - coeff*s1 - s2)*h;
            const auto B = g*H + s1;
            const auto L = g*B + s2;

            s1 = g*H + B;
            s2 = g*B + L;

            /* Apply peak and accumulate samples. */
            return out + B*gain;
        });
        mS1 = s1;
        mS2 = s2;
    }

    void copyParamsFrom(FormantFilter const &other) noexcept
    {
        mCoeff = other.mCoeff;
        mGain = other.mGain;
    }

    void clear() noexcept
    {
        mS1 = 0.0f;
        mS2 = 0.0f;
    }
};


struct VmorpherState final : EffectState {
    struct OutParams {
        unsigned mTargetChannel{InvalidChannelIndex};

        /* Effect parameters */
        std::array<std::array<FormantFilter,NumFormants>,NumFilters> mFormants;

        /* Effect gains for each channel */
        float mCurrentGain{};
        float mTargetGain{};
    };
    std::array<OutParams,MaxAmbiChannels> mChans;

    void (*mGetSamples)(std::span<float> dst, unsigned index, unsigned step) noexcept NONBLOCKING{};

    unsigned mIndex{0};
    unsigned mStep{1};

    /* Effects buffers */
    alignas(16) std::array<float,MaxUpdateSamples> mSampleBufferA{};
    alignas(16) std::array<float,MaxUpdateSamples> mSampleBufferB{};
    alignas(16) std::array<float,MaxUpdateSamples> mLfo{};

    void deviceUpdate(const DeviceBase *device, const BufferStorage *buffer) override;
    void update(const ContextBase *context, const EffectSlotBase *slot, const EffectProps *props,
        EffectTarget target) noexcept NONBLOCKING override;
    void process(size_t samplesToDo, std::span<const FloatBufferLine> samplesIn,
        std::span<FloatBufferLine> samplesOut) noexcept override;

    static std::array<FormantFilter,NumFormants> getFiltersByPhoneme(VMorpherPhoneme phoneme,
        float frequency, float pitch) noexcept;
};

std::array<FormantFilter,NumFormants> VmorpherState::getFiltersByPhoneme(VMorpherPhoneme phoneme,
    float frequency, float pitch) noexcept
{
    /* Using soprano formant set of values to
     * better match mid-range frequency space.
     *
     * See: https://www.classes.cs.uchicago.edu/archive/1999/spring/CS295/Computing_Resources/Csound/CsManual3.48b1.HTML/Appendices/table3.html
     */
    switch(phoneme)
    {
    case VMorpherPhoneme::A:
        return {{
            {( 800 * pitch) / frequency, 1.000000f}, /* std::pow(10.0f,   0 / 20.0f); */
            {(1150 * pitch) / frequency, 0.501187f}, /* std::pow(10.0f,  -6 / 20.0f); */
            {(2900 * pitch) / frequency, 0.025118f}, /* std::pow(10.0f, -32 / 20.0f); */
            {(3900 * pitch) / frequency, 0.100000f}  /* std::pow(10.0f, -20 / 20.0f); */
        }};
    case VMorpherPhoneme::E:
        return {{
            {( 350 * pitch) / frequency, 1.000000f}, /* std::pow(10.0f,   0 / 20.0f); */
            {(2000 * pitch) / frequency, 0.100000f}, /* std::pow(10.0f, -20 / 20.0f); */
            {(2800 * pitch) / frequency, 0.177827f}, /* std::pow(10.0f, -15 / 20.0f); */
            {(3600 * pitch) / frequency, 0.009999f}  /* std::pow(10.0f, -40 / 20.0f); */
        }};
    case VMorpherPhoneme::I:
        return {{
            {( 270 * pitch) / frequency, 1.000000f}, /* std::pow(10.0f,   0 / 20.0f); */
            {(2140 * pitch) / frequency, 0.251188f}, /* std::pow(10.0f, -12 / 20.0f); */
            {(2950 * pitch) / frequency, 0.050118f}, /* std::pow(10.0f, -26 / 20.0f); */
            {(3900 * pitch) / frequency, 0.050118f}  /* std::pow(10.0f, -26 / 20.0f); */
        }};
    case VMorpherPhoneme::O:
        return {{
            {( 450 * pitch) / frequency, 1.000000f}, /* std::pow(10.0f,   0 / 20.0f); */
            {( 800 * pitch) / frequency, 0.281838f}, /* std::pow(10.0f, -11 / 20.0f); */
            {(2830 * pitch) / frequency, 0.079432f}, /* std::pow(10.0f, -22 / 20.0f); */
            {(3800 * pitch) / frequency, 0.079432f}  /* std::pow(10.0f, -22 / 20.0f); */
        }};
    case VMorpherPhoneme::U:
        return {{
            {( 325 * pitch) / frequency, 1.000000f}, /* std::pow(10.0f,   0 / 20.0f); */
            {( 700 * pitch) / frequency, 0.158489f}, /* std::pow(10.0f, -16 / 20.0f); */
            {(2700 * pitch) / frequency, 0.017782f}, /* std::pow(10.0f, -35 / 20.0f); */
            {(3800 * pitch) / frequency, 0.009999f}  /* std::pow(10.0f, -40 / 20.0f); */
        }};
    default:
        break;
    }
    return {};
}


void VmorpherState::deviceUpdate(const DeviceBase*, const BufferStorage*)
{
    mChans.fill(OutParams{});
}

void VmorpherState::update(const ContextBase *context, const EffectSlotBase *slot,
    const EffectProps *props_, const EffectTarget target) noexcept NONBLOCKING
{
    auto &props = IGNORE_FUNCTION_EFFECTS(std::get<VmorpherProps>(*props_));
    auto const &device = context->mDevice;
    const auto frequency = static_cast<float>(device.mSampleRate);
    const auto step = props.Rate / frequency;
    mStep = std::min(al::saturating_round<unsigned>(step * WaveformFracOne),
        unsigned{WaveformFracOne-1});

    if(mStep == 0)
        mGetSamples = Oscillate<Half>;
    else if(props.Waveform == VMorpherWaveform::Sinusoid)
        mGetSamples = Oscillate<Sin>;
    else if(props.Waveform == VMorpherWaveform::Triangle)
        mGetSamples = Oscillate<Triangle>;
    else /*if(props.Waveform == VMorpherWaveform::Sawtooth)*/
        mGetSamples = Oscillate<Saw>;

    const auto pitchA = std::pow(2.0f, static_cast<float>(props.PhonemeACoarseTuning) / 12.0f);
    const auto pitchB = std::pow(2.0f, static_cast<float>(props.PhonemeBCoarseTuning) / 12.0f);

    auto vowelA = getFiltersByPhoneme(props.PhonemeA, frequency, pitchA);
    auto vowelB = getFiltersByPhoneme(props.PhonemeB, frequency, pitchB);

    /* Copy the filter coefficients to the input channels. */
    for(auto i=0_uz;i < slot->Wet.Buffer.size();++i)
    {
        for(auto j=0_uz;j < NumFormants;++j)
        {
            mChans[i].mFormants[VowelAIndex][j].copyParamsFrom(vowelA[j]);
            mChans[i].mFormants[VowelBIndex][j].copyParamsFrom(vowelB[j]);
        }
    }

    mOutTarget = target.Main->Buffer;
    target.Main->setAmbiMixParams(slot->Wet, slot->Gain,
        [this](std::size_t const idx, std::uint8_t const outchan, float const outgain)
    {
        mChans[idx].mTargetChannel = outchan;
        mChans[idx].mTargetGain = outgain;
    });
}

void VmorpherState::process(const size_t samplesToDo,
    const std::span<const FloatBufferLine> samplesIn, const std::span<FloatBufferLine> samplesOut)
    noexcept NONBLOCKING
{
    alignas(16) auto blended = std::array<float,MaxUpdateSamples>{};

    /* Following the EFX specification for a conformant implementation which describes
     * the effect as a pair of 4-band formant filters blended together using an LFO.
     */
    for(auto base=0_uz;base < samplesToDo;)
    {
        const auto td = std::min(MaxUpdateSamples, samplesToDo-base);

        mGetSamples(std::span{mLfo}.first(td), mIndex, mStep);
        mIndex += static_cast<unsigned>(mStep * td);
        mIndex &= WaveformFracMask;

        auto chandata = mChans.begin();
        std::ranges::for_each(samplesIn, [&,this](const FloatConstBufferSpan input)
        {
            const auto outidx = chandata->mTargetChannel;
            if(outidx == InvalidChannelIndex)
            {
                ++chandata;
                return;
            }

            const auto vowelA = std::span{chandata->mFormants[VowelAIndex]};
            const auto vowelB = std::span{chandata->mFormants[VowelBIndex]};

            /* Process first vowel. */
            std::ranges::fill(mSampleBufferA | std::views::take(td), 0.0f);
            vowelA[0].process(&input[base], mSampleBufferA.data(), td);
            vowelA[1].process(&input[base], mSampleBufferA.data(), td);
            vowelA[2].process(&input[base], mSampleBufferA.data(), td);
            vowelA[3].process(&input[base], mSampleBufferA.data(), td);

            /* Process second vowel. */
            std::ranges::fill(mSampleBufferB | std::views::take(td), 0.0f);
            vowelB[0].process(&input[base], mSampleBufferB.data(), td);
            vowelB[1].process(&input[base], mSampleBufferB.data(), td);
            vowelB[2].process(&input[base], mSampleBufferB.data(), td);
            vowelB[3].process(&input[base], mSampleBufferB.data(), td);

            for(auto i=0_uz;i < td;++i)
                blended[i] = al::lerp(mSampleBufferA[i], mSampleBufferB[i], mLfo[i]);

            /* Now, mix the processed sound data to the output. */
            MixSamples(std::span{blended}.first(td), std::span{samplesOut[outidx]}.subspan(base),
                chandata->mCurrentGain, chandata->mTargetGain, samplesToDo-base);
            ++chandata;
        });

        base += td;
    }
}


struct VmorpherStateFactory final : public EffectStateFactory {
    al::intrusive_ptr<EffectState> create() override
    { return al::intrusive_ptr<EffectState>{new VmorpherState{}}; }
};

} // namespace

auto VmorpherStateFactory_getFactory() -> EffectStateFactory&
{
    static auto VmorpherFactory = VmorpherStateFactory{};
    return VmorpherFactory;
}
