
#include "config.h"
#include "config_simd.h"

#include "core/bufferline.h"
#include "core/resampler_limits.hpp"

#if HAVE_CXXMODULES
import common.std;
import common.stdext;

import alstring;
import core.ambi_utils;
import core.async_event;
import core.buffer_storage;
import core.context;
import core.cpu_caps;
import core.devformat;
import core.device;
import core.filters.biquad;
import core.filters.nfc;
import core.filters.splitter;
import core.fmt_traits;
import core.logging;
import core.mixer;
import core.mixer.defs;
import core.mixer.hrtfdefs;
import core.storage_formats;
import core.uhjfilter;
import core.voice;
import gsl;
import opthelpers;
import zudl;
#include "opthelper_macros.hpp"

#else

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "alstring.h"
#include "core/ambi_utils.hpp"
#include "core/async_event.hpp"
#include "core/buffer_storage.h"
#include "core/context.h"
#include "core/cpu_caps.hpp"
#include "core/devformat.hpp"
#include "core/device.h"
#include "core/filters/biquad.hpp"
#include "core/filters/nfc.hpp"
#include "core/filters/splitter.hpp"
#include "core/fmt_traits.hpp"
#include "core/logging.h"
#include "core/mixer/defs.hpp"
#include "core/mixer/hrtfdefs.hpp"
#include "core/mixer.hpp"
#include "core/storage_formats.hpp"
#include "core/uhjfilter.hpp"
#include "core/voice.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif


namespace al {
    using ssize_t = std::make_signed_t<std::size_t>;
}

namespace {

[[nodiscard]] constexpr
auto make_i16(std::byte const hi, std::byte const lo) noexcept -> std::int16_t
{
    return static_cast<std::int16_t>((std::to_integer<std::uint16_t>(hi)<<8)
        | std::to_integer<std::uint16_t>(lo));
}

static_assert((DeviceBase::MixerLineSize&3) == 0, "MixerLineSize must be a multiple of 4");
static_assert((MaxResamplerEdge&3) == 0, "MaxResamplerEdge is not a multiple of 4");

constexpr auto PitchLimit = (std::numeric_limits<int>::max()-MixerFracMask) / MixerFracOne
    / BufferLineSize;
static_assert(MaxPitch <= PitchLimit, "MaxPitch, BufferLineSize, or MixerFracBits is too large");
static_assert(BufferLineSize > MaxPitch, "MaxPitch must be less then BufferLineSize");

constexpr auto SilentCoeffs = std::array<float, MaxOutputChannels>{};

using NfcFilterProc = auto(NfcFilter::*)(std::span<float const> src, std::span<float> dst)
    noexcept NONBLOCKING -> void;

constexpr auto NfcProcess = std::to_array<NfcFilterProc>({nullptr, &NfcFilter::process1,
    &NfcFilter::process2, &NfcFilter::process3, &NfcFilter::process4});
static_assert(NfcProcess.size() == MaxAmbiOrder+1);


using namespace std::chrono;
using namespace std::string_view_literals;

using HrtfMixerFunc = auto(*)(std::span<float const> InSamples, std::span<f32x2> AccumSamples,
    unsigned IrSize, MixHrtfFilter const *hrtfparams, std::size_t SamplesToDo) noexcept NONBLOCKING
    -> void;
using HrtfMixerBlendFunc = auto(*)(std::span<float const> InSamples, std::span<f32x2> AccumSamples,
    unsigned IrSize, HrtfFilter const *oldparams, MixHrtfFilter const *newparams,
    std::size_t SamplesToDo) noexcept NONBLOCKING -> void;

constinit auto MixHrtfSamples = HrtfMixerFunc{MixHrtf_C};
constinit auto MixHrtfBlendSamples = HrtfMixerBlendFunc{MixHrtfBlend_C};

[[nodiscard]]
auto SelectMixer() -> MixerOutFunc
{
#if HAVE_NEON
    if(CPUCapFlags.test(CPUCap::NEON))
        return Mix_NEON;
#endif
#if HAVE_SSE
    if(CPUCapFlags.test(CPUCap::SSE))
        return Mix_SSE;
#endif
    return Mix_C;
}

[[nodiscard]]
auto SelectMixerOne() -> MixerOneFunc
{
#if HAVE_NEON
    if(CPUCapFlags.test(CPUCap::NEON))
        return Mix_NEON;
#endif
#if HAVE_SSE
    if(CPUCapFlags.test(CPUCap::SSE))
        return Mix_SSE;
#endif
    return Mix_C;
}

auto SelectHrtfMixer() -> HrtfMixerFunc
{
#if HAVE_NEON
    if(CPUCapFlags.test(CPUCap::NEON))
        return MixHrtf_NEON;
#endif
#if HAVE_SSE
    if(CPUCapFlags.test(CPUCap::SSE))
        return MixHrtf_SSE;
#endif
    return MixHrtf_C;
}

auto SelectHrtfBlendMixer() -> HrtfMixerBlendFunc
{
#if HAVE_NEON
    if(CPUCapFlags.test(CPUCap::NEON))
        return MixHrtfBlend_NEON;
#endif
#if HAVE_SSE
    if(CPUCapFlags.test(CPUCap::SSE))
        return MixHrtfBlend_SSE;
#endif
    return MixHrtfBlend_C;
}

} // namespace

void Voice::InitMixer(std::optional<std::string> const &resopt)
{
    if(resopt)
    {
        struct ResamplerEntry {
            std::string_view const name;
            Resampler const resampler;
        };
        auto constexpr ResamplerList = std::to_array<ResamplerEntry>({
            {.name="none"sv, .resampler=Resampler::Point},
            {.name="point"sv, .resampler=Resampler::Point},
            {.name="linear"sv, .resampler=Resampler::Linear},
            {.name="spline"sv, .resampler=Resampler::Spline},
            {.name="gaussian"sv, .resampler=Resampler::Gaussian},
            {.name="bsinc12"sv, .resampler=Resampler::BSinc12},
            {.name="fast_bsinc12"sv, .resampler=Resampler::FastBSinc12},
            {.name="bsinc24"sv, .resampler=Resampler::BSinc24},
            {.name="fast_bsinc24"sv, .resampler=Resampler::FastBSinc24},
            {.name="bsinc48"sv, .resampler=Resampler::BSinc48},
            {.name="fast_bsinc48"sv, .resampler=Resampler::FastBSinc48},
        });

        auto resampler = std::string_view{*resopt};
        if(al::ci_equal(resampler, "cubic"sv))
        {
            WARN("Resampler option \"{}\" is deprecated, using spline", *resopt);
            resampler = "spline"sv;
        }
        else if(al::ci_equal(resampler, "sinc4"sv) or al::ci_equal(resampler, "sinc8"sv))
        {
            WARN("Resampler option \"{}\" is deprecated, using gaussian", *resopt);
            resampler = "gaussian"sv;
        }
        else if(al::ci_equal(resampler, "bsinc"sv))
        {
            WARN("Resampler option \"{}\" is deprecated, using bsinc12", *resopt);
            resampler = "bsinc12"sv;
        }

        auto const iter = std::ranges::find_if(ResamplerList,
            [resampler](ResamplerEntry const &entry)
        { return al::ci_equal(resampler, entry.name); });
        if(iter == ResamplerList.end())
            ERR("Invalid resampler: {}", *resopt);
        else
            ResamplerDefault = iter->resampler;
    }

    MixSamplesOut = SelectMixer();
    MixSamplesOne = SelectMixerOne();
    MixHrtfBlendSamples = SelectHrtfBlendMixer();
    MixHrtfSamples = SelectHrtfMixer();
}


namespace {

/* IMA ADPCM Stepsize table */
constexpr auto IMAStep_size = std::to_array<std::int32_t>({
       7,    8,    9,   10,   11,   12,   13,   14,   16,   17,   19,
      21,   23,   25,   28,   31,   34,   37,   41,   45,   50,   55,
      60,   66,   73,   80,   88,   97,  107,  118,  130,  143,  157,
     173,  190,  209,  230,  253,  279,  307,  337,  371,  408,  449,
     494,  544,  598,  658,  724,  796,  876,  963, 1060, 1166, 1282,
    1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
    4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493,10442,
   11487,12635,13899,15289,16818,18500,20350,22358,24633,27086,29794,
   32767
});

/* IMA4 ADPCM Codeword decode table */
constexpr auto IMA4Codeword = std::to_array<std::int32_t>({
    1, 3, 5, 7, 9, 11, 13, 15,
   -1,-3,-5,-7,-9,-11,-13,-15,
});

/* IMA4 ADPCM Step index adjust decode table */
constexpr auto IMA4Index_adjust = std::to_array<std::int32_t>({
   -1,-1,-1,-1, 2, 4, 6, 8,
   -1,-1,-1,-1, 2, 4, 6, 8
});

/* MSADPCM Adaption table */
constexpr auto MSADPCMAdaption = std::to_array<std::int32_t>({
    230, 230, 230, 230, 307, 409, 512, 614,
    768, 614, 512, 409, 307, 230, 230, 230
});

/* MSADPCM Adaption Coefficient tables */
constexpr auto MSADPCMAdaptionCoeff = std::array{
    std::array<std::int32_t, 2>{{256,    0}},
    std::array<std::int32_t, 2>{{512, -256}},
    std::array<std::int32_t, 2>{{  0,    0}},
    std::array<std::int32_t, 2>{{192,   64}},
    std::array<std::int32_t, 2>{{240,    0}},
    std::array<std::int32_t, 2>{{460, -208}},
    std::array<std::int32_t, 2>{{392, -232}}
};


void SendSourceStoppedEvent(ContextBase const& context, unsigned const id)
{
    auto& ring = *context.mAsyncEvents;
    auto const evt_vec = ring.getWriteVector();
    if(evt_vec[0].empty()) return;

    auto &evt = InitAsyncEvent<AsyncSourceStateEvent>(evt_vec[0].front());
    evt.mId = id;
    evt.mState = AsyncSrcState::Stop;

    ring.writeAdvance(1);
}


auto DoFilters(BiquadInterpFilter& lpfilter, BiquadInterpFilter& hpfilter,
    std::span<float, BufferLineSize> const dst LIFETIMEBOUND,
    std::span<float const> const src LIFETIMEBOUND, bool const active) -> std::span<float const>
{
    if(active)
    {
        DualBiquadInterp{lpfilter, hpfilter}.process(src, dst);
        return dst.first(src.size());
    }
    lpfilter.clear();
    hpfilter.clear();
    return src;
}


template<typename T>
void LoadSamples(std::span<float> const dstSamples, std::span<T const> const srcData,
    std::size_t const srcChan, std::size_t const srcOffset, std::size_t const srcStep,
    std::size_t const samplesPerBlock [[maybe_unused]]) noexcept
{
    using TypeTraits = SampleInfo<T>;
    assert_check(srcChan < srcStep);

    auto ssrc = srcData.begin();
    std::advance(ssrc, srcOffset*srcStep + srcChan);
    dstSamples.front() = TypeTraits::to_float(*ssrc);
    std::ranges::generate(dstSamples | std::views::drop(1), [&ssrc,srcStep]
    {
        std::advance(ssrc, srcStep);
        return TypeTraits::to_float(*ssrc);
    });
}

template<>
void LoadSamples<IMA4Data>(std::span<float> dstSamples, std::span<IMA4Data const> src,
    std::size_t const srcChan, std::size_t const srcOffset, std::size_t const srcStep,
    std::size_t const samplesPerBlock) noexcept
{
    static constexpr auto MaxStepIndex = al::ssize_t{std::ssize(IMAStep_size) - 1};

    assert_check(srcStep > 0 && srcStep <= 2);
    assert_check(srcChan < srcStep);
    assert_check(samplesPerBlock > 1);
    auto const blockBytes = ((samplesPerBlock-1_uz)/2_uz + 4_uz)*srcStep;

    /* Skip to the ADPCM block containing the srcOffset sample. */
    src = src.subspan(srcOffset / samplesPerBlock * blockBytes);
    /* Calculate how many samples need to be skipped in the block. */
    auto skip = srcOffset % samplesPerBlock;

    /* NOTE: This could probably be optimized better. */
    while(!dstSamples.empty())
    {
        /* Each IMA4 block starts with a signed 16-bit sample, and a signed(?)
         * 16-bit table index. The table index needs to be clamped.
         */
        auto sample = std::int32_t{make_i16(src[srcChan*4 + 1].value, src[srcChan*4 + 0].value)};
        auto ima_idx = al::ssize_t{make_i16(src[srcChan*4 + 3].value, src[srcChan*4 + 2].value)};
        ima_idx = std::clamp(ima_idx, 0_z, MaxStepIndex);

        auto const nibbleData = src.subspan((srcStep+srcChan)*4);
        src = src.subspan(blockBytes);

        if(skip == 0)
        {
            dstSamples[0] = gsl::narrow_cast<float>(sample) / 32768.0f;
            dstSamples = dstSamples.subspan(1);
            if(dstSamples.empty()) return;
        }
        else
            --skip;

        /* The rest of the block is arranged as a series of nibbles, contained
         * in 4 *bytes* per channel interleaved. So every 8 nibbles we need to
         * skip 4 bytes per channel to get the next nibbles for this channel.
         */
        auto decode_nibble = [&sample,&ima_idx,srcStep,nibbleData](std::size_t const nibbleOffset)
            noexcept -> std::int32_t
        {
            static constexpr auto NibbleMask = std::byte{0xf};
            auto const byteShift = (nibbleOffset&1) * 4;
            auto const wordOffset = (nibbleOffset>>1) & ~3_uz;
            auto const byteOffset = wordOffset*srcStep + ((nibbleOffset>>1)&3);

            auto const nibble = (nibbleData[byteOffset].value >> byteShift) & NibbleMask;
            auto const codeidx = to_integer<std::size_t>(nibble);

            sample += IMA4Codeword[codeidx] * IMAStep_size[as_unsigned(ima_idx)] / 8;
            sample = std::clamp(sample, -32768, 32767);

            ima_idx = std::clamp(ima_idx + IMA4Index_adjust[codeidx], 0_z,
                MaxStepIndex);

            return sample;
        };

        /* First, decode the samples that we need to skip in the block (will
         * always be less than the block size). They need to be decoded despite
         * being ignored for proper state on the remaining samples.
         */
        auto const startOffset = skip + 1_uz;
        auto nibbleOffset = 0_uz;
        for(;skip;--skip)
        {
            std::ignore = decode_nibble(nibbleOffset);
            ++nibbleOffset;
        }

        /* Second, decode the rest of the block and write to the output, until
         * the end of the block or the end of output.
         */
        auto const written = std::min(samplesPerBlock-startOffset, dstSamples.size());
        std::ranges::generate(dstSamples.first(written), [&]
        {
            auto const decspl = decode_nibble(nibbleOffset);
            ++nibbleOffset;

            return gsl::narrow_cast<float>(decspl) / 32768.0f;
        });
        dstSamples = dstSamples.subspan(written);
    }
}

template<>
void LoadSamples<MSADPCMData>(std::span<float> dstSamples, std::span<MSADPCMData const> src,
    std::size_t const srcChan, std::size_t const srcOffset, std::size_t const srcStep,
    std::size_t const samplesPerBlock) noexcept
{
    assert_check(srcStep > 0 && srcStep <= 2);
    assert_check(srcChan < srcStep);
    assert_check(samplesPerBlock > 2);
    auto const blockBytes = ((samplesPerBlock-2_uz)/2_uz + 7_uz)*srcStep;

    src = src.subspan(srcOffset / samplesPerBlock * blockBytes);
    auto skip = srcOffset % samplesPerBlock;

    while(!dstSamples.empty())
    {
        /* Each MS ADPCM block starts with an 8-bit block predictor, used to
         * dictate how the two sample history values are mixed with the decoded
         * sample, and an initial signed 16-bit scaling value which scales the
         * nibble sample value. This is followed by the two initial 16-bit
         * sample history values.
         */
        auto const blockpred = std::min(std::to_integer<std::uint8_t>(src[srcChan].value),
            std::uint8_t{MSADPCMAdaptionCoeff.size()-1});
        auto scale = std::int32_t{make_i16(src[srcStep + 2*srcChan + 1].value,
            src[srcStep + 2*srcChan + 0].value)};

        auto sampleHistory = std::array{
            std::int32_t{make_i16(src[3*srcStep + 2*srcChan + 1].value,
                src[3*srcStep + 2*srcChan + 0].value)},
            std::int32_t{make_i16(src[5*srcStep + 2*srcChan + 1].value,
                src[5*srcStep + 2*srcChan + 0].value)}};

        auto const nibbleData = src.subspan(7*srcStep);
        src = src.subspan(blockBytes);

        auto const coeffs = std::span{MSADPCMAdaptionCoeff[blockpred]};

        /* The second history sample is "older", so it's the first to be
         * written out.
         */
        if(skip == 0)
        {
            dstSamples[0] = gsl::narrow_cast<float>(sampleHistory[1]) / 32768.0f;
            if(dstSamples.size() < 2) return;
            dstSamples[1] = gsl::narrow_cast<float>(sampleHistory[0]) / 32768.0f;
            dstSamples = dstSamples.subspan(2);
            if(dstSamples.empty()) return;
        }
        else if(skip == 1)
        {
            --skip;
            dstSamples[0] = gsl::narrow_cast<float>(sampleHistory[0]) / 32768.0f;
            dstSamples = dstSamples.subspan(1);
            if(dstSamples.empty()) return;
        }
        else
            skip -= 2;

        /* The rest of the block is a series of nibbles, interleaved per
         * channel.
         */
        auto decode_nibble = [&sampleHistory,&scale,coeffs,nibbleData]
            (std::size_t const nibbleOffset) noexcept -> std::int32_t
        {
            static constexpr auto NibbleMask = std::byte{0xf};
            auto const byteOffset = nibbleOffset>>1;
            auto const byteShift = ((nibbleOffset&1)^1) * 4;

            auto const nibble = (nibbleData[byteOffset].value >> byteShift) & NibbleMask;
            auto const nval = to_integer<std::uint8_t>(nibble);

            auto const pred = ((std::int32_t{nval}^0x08) - 0x08) * scale;
            auto const diff = (sampleHistory[0]*coeffs[0] + sampleHistory[1]*coeffs[1]) / 256;
            auto const sample = std::clamp(pred + diff, -32768, 32767);

            sampleHistory[1] = sampleHistory[0];
            sampleHistory[0] = sample;

            scale = std::max(MSADPCMAdaption[nval] * scale / 256, 16);

            return sample;
        };

        /* First, skip samples. */
        auto const startOffset = skip + 2_uz;
        auto nibbleOffset = srcChan;
        for(;skip;--skip)
        {
            std::ignore = decode_nibble(nibbleOffset);
            nibbleOffset += srcStep;
        }

        /* Now decode the rest of the block, until the end of the block or the
         * dst buffer is filled.
         */
        auto const written = std::min(samplesPerBlock-startOffset, dstSamples.size());
        std::ranges::generate(dstSamples.first(written), [&]
        {
            auto const sample = decode_nibble(nibbleOffset);
            nibbleOffset += srcStep;

            return gsl::narrow_cast<float>(sample) / 32768.0f;
        });
        dstSamples = dstSamples.subspan(written);
    }
}

void LoadSamples(std::span<float> const dstSamples, SampleVariant const &src,
    std::size_t const srcChan, std::size_t const srcOffset, std::size_t const srcStep,
    std::size_t const samplesPerBlock) noexcept NONBLOCKING
{
    IGNORE_FUNCTION_EFFECTS(
        std::visit([&]<typename T>(T&& splvec)
        {
            using sample_t = std::remove_cvref_t<T>::value_type;
            LoadSamples<sample_t>(dstSamples, splvec, srcChan, srcOffset, srcStep,
                samplesPerBlock);
        }, src);
    )
}

void LoadBufferStatic(VoiceBufferItem const *const buffer,
    VoiceBufferItem const *const bufferLoopItem, std::size_t const dataPosInt,
    std::size_t const srcChannel, std::size_t const srcStep, std::span<float> voiceSamples)
{
    if(!bufferLoopItem)
    {
        auto lastSample = 0.0f;
        /* Load what's left to play from the buffer */
        if(buffer->mSampleLen > dataPosInt) [[likely]]
        {
            const auto buffer_remaining = buffer->mSampleLen - dataPosInt;
            const auto remaining = std::min(voiceSamples.size(), buffer_remaining);
            LoadSamples(voiceSamples.first(remaining), buffer->mSamples, srcChannel, dataPosInt,
                srcStep, buffer->mBlockAlign);
            lastSample = voiceSamples[remaining-1];
            voiceSamples = voiceSamples.subspan(remaining);
        }

        std::ranges::fill(voiceSamples, lastSample);
    }
    else
    {
        auto const loopStart = std::size_t{buffer->mLoopStart};
        auto const loopEnd = std::size_t{buffer->mLoopEnd};
        ASSUME(loopEnd > loopStart);

        auto const intPos = (dataPosInt < loopEnd) ? dataPosInt
            : (((dataPosInt-loopStart)%(loopEnd-loopStart)) + loopStart);

        /* Load what's left of this loop iteration */
        auto const remaining = std::min(voiceSamples.size(), loopEnd-intPos);
        LoadSamples(voiceSamples.first(remaining), buffer->mSamples, srcChannel, intPos, srcStep,
            buffer->mBlockAlign);
        voiceSamples = voiceSamples.subspan(remaining);

        /* Load repeats of the loop to fill the buffer. */
        auto const loopSize = loopEnd - loopStart;
        while(auto const toFill = std::min(voiceSamples.size(), loopSize))
        {
            LoadSamples(voiceSamples.first(toFill), buffer->mSamples, srcChannel, loopStart,
                srcStep, buffer->mBlockAlign);
            voiceSamples = voiceSamples.subspan(toFill);
        }
    }
}

void LoadBufferCallback(VoiceBufferItem const *const buffer, std::size_t const dataPosInt,
    std::size_t const numCallbackSamples, std::size_t const srcChannel, std::size_t const srcStep,
    std::span<float> voiceSamples)
{
    auto lastSample = 0.0f;
    if(numCallbackSamples > dataPosInt) [[likely]]
    {
        auto const remaining = std::min(voiceSamples.size(), numCallbackSamples-dataPosInt);
        LoadSamples(voiceSamples.first(remaining), buffer->mSamples, srcChannel, dataPosInt,
            srcStep, buffer->mBlockAlign);
        lastSample = voiceSamples[remaining-1];
        voiceSamples = voiceSamples.subspan(remaining);
    }

    std::ranges::fill(voiceSamples, lastSample);
}

void LoadBufferQueue(VoiceBufferItem const *buffer, VoiceBufferItem const *const bufferLoopItem,
    std::size_t dataPosInt, std::size_t const srcChannel, std::size_t const srcStep,
    std::span<float> voiceSamples)
{
    auto lastSample = 0.0f;
    /* Crawl the buffer queue to fill in the temp buffer */
    while(buffer && !voiceSamples.empty())
    {
        if(dataPosInt >= buffer->mSampleLen)
        {
            dataPosInt -= buffer->mSampleLen;
            buffer = buffer->mNext.load(std::memory_order_acquire);
            if(!buffer) buffer = bufferLoopItem;
            continue;
        }

        auto const remaining = std::min(voiceSamples.size(), buffer->mSampleLen-dataPosInt);
        LoadSamples(voiceSamples.first(remaining), buffer->mSamples, srcChannel, dataPosInt,
            srcStep, buffer->mBlockAlign);

        lastSample = voiceSamples[remaining-1];
        voiceSamples = voiceSamples.subspan(remaining);
        if(voiceSamples.empty())
            break;

        dataPosInt = 0;
        buffer = buffer->mNext.load(std::memory_order_acquire);
        if(!buffer) buffer = bufferLoopItem;
    }

    std::ranges::fill(voiceSamples, lastSample);
}

/**
 * Calculates the number of dst samples that can be loaded given the remaining
 * buffer size, and the number of src samples that are needed to load it.
 */
[[nodiscard]] constexpr
auto CalculateBufferSize(unsigned const fracPos, unsigned const increment,
    unsigned const dstRemaining) noexcept
{
    constexpr auto ResBufSize = std::tuple_size_v<decltype(DeviceBase::mResampleData)>;
    constexpr auto SrcSizeMax = unsigned{ResBufSize - MaxResamplerEdge};

    struct BufferSize {
        unsigned dst, src;
    };

    /* If ext=true, calculate the last written dst pos from the dst count,
     * convert to the last read src pos, then add one to get the src count.
     *
     * If ext=false, convert the dst count to src count directly.
     *
     * Without this, the src count could be short by one when increment < 1.0,
     * or not have a full src at the end when increment > 1.0.
     */
    auto const ext = increment <= MixerFracOne;

    auto const srcSize64 = ((std::uint64_t{dstRemaining - ext}*increment + fracPos)
        >> MixerFracBits) + ext + MaxResamplerEdge;
    if(srcSize64 <= SrcSizeMax)
        return BufferSize{.dst=dstRemaining, .src=gsl::narrow_cast<unsigned>(srcSize64)};

    /* If the source size got saturated, we can't fill the desired dst size.
     * Figure out how many dst samples we can fill.
     */
    auto const dstSize64 = ((std::uint64_t{SrcSizeMax - MaxResamplerEdge}<<MixerFracBits)
        - fracPos) / increment;
    if(dstSize64 < dstRemaining)
    {
        /* Some resamplers require the destination being 16-byte aligned, so
         * limit to a multiple of 4 samples to maintain alignment if we need to
         * do another iteration after this.
         */
        return BufferSize{.dst=gsl::narrow_cast<unsigned>(dstSize64)&~3u, .src=SrcSizeMax};
    }
    return BufferSize{.dst=dstRemaining, .src=SrcSizeMax};
}

auto LoadResampledSamples(Voice &voice, Voice::State const vstate,
    int const intBufferPos, unsigned const fracBufferPos, unsigned const increment,
    unsigned const samplesToLoad, unsigned const samplesToMix,
    VoiceBufferItem const *const bufferListItem, VoiceBufferItem const *const bufferLoopItem,
    std::span<std::span<float>> const mixingSamples, DeviceBase &device) noexcept NONBLOCKING
    -> void
{
    /* UHJ2 and SuperStereo only have 2 buffer channels, but 3 mixing channels
     * (3rd channel is generated from decoding).
     */
    auto const realChannels = (voice.mFmtChannels == FmtChannels::Mono) ? 1_uz
        : (voice.mFmtChannels == FmtChannels::UHJ2
            || voice.mFmtChannels == FmtChannels::SuperStereo) ? 2_uz
        : mixingSamples.size();

    for(auto const chan : std::views::iota(0_uz, realChannels))
    {
        auto const prevSamples = std::span{voice.mPrevSamples[chan]};
        std::ranges::copy(prevSamples, device.mResampleData.begin());
        auto const srcBuffer = std::span{device.mResampleData}.subspan<MaxResamplerEdge>();
        auto intPos = intBufferPos;
        auto fracPos = fracBufferPos;
        auto cbOffset = voice.mCallbackBlockOffset;

        /* Load samples for this channel from the available buffer(s), with
         * resampling.
         */
        for(auto samplesLoaded = 0u;samplesLoaded < samplesToLoad;)
        {
            auto const bufferSize = CalculateBufferSize(fracPos, increment,
                samplesToLoad-samplesLoaded);

            auto srcSampleDelay = 0u;
            if(intPos < 0) [[unlikely]]
            {
                /* If the current position is negative, there's that many silent
                 * samples to load before using the buffer.
                 */
                srcSampleDelay = gsl::narrow_cast<unsigned>(-intPos);
                if(srcSampleDelay >= bufferSize.src)
                {
                    /* If the number of silent source samples exceeds the number to
                     * load, the output will be silent.
                     */
                    std::ranges::fill(mixingSamples[chan].subspan(samplesLoaded, bufferSize.dst),
                        0.0f);
                    std::ranges::fill(srcBuffer.first(bufferSize.src), 0.0f);

                    samplesLoaded += bufferSize.dst;
                    if(samplesLoaded < samplesToLoad)
                    {
                        fracPos += bufferSize.dst*increment;
                        auto const srcOffset = fracPos >> MixerFracBits;
                        fracPos &= MixerFracMask;
                        intPos = al::saturating_add(intPos, gsl::narrow_cast<int>(srcOffset));
                    }
                    continue;
                }

                std::ranges::fill(srcBuffer | std::views::take(srcSampleDelay), 0.0f);
            }

            /* Load the necessary samples from the given buffer(s). */
            if(!bufferListItem) [[unlikely]]
            {
                auto const avail = std::min(bufferSize.src, MaxResamplerEdge);
                auto const tofill = std::max(bufferSize.src, MaxResamplerEdge);
                auto const srcbuf = srcBuffer.first(tofill);

                /* When loading from a voice that ended prematurely, only take
                 * the samples that get closest to 0 amplitude. This helps
                 * sounds fade out better.
                 */
                auto const srciter = std::ranges::min_element(srcbuf.begin(),
                    std::next(srcbuf.begin(), gsl::narrow_cast<ptrdiff_t>(avail)), {},
                    [](float const s) { return std::abs(s); });

                std::ranges::fill(std::next(srciter), srcbuf.end(), *srciter);
            }
            else if(voice.mFlags.test(VoiceFlag::IsStatic))
            {
                auto const uintPos = al::saturating_cast<unsigned>(intPos);
                LoadBufferStatic(bufferListItem, bufferLoopItem, uintPos, chan, voice.mFrameStep,
                    srcBuffer.first(bufferSize.src).subspan(srcSampleDelay));
            }
            else if(voice.mFlags.test(VoiceFlag::IsCallback))
            {
                auto const needSamples = cbOffset + bufferSize.src - srcSampleDelay;
                auto const needBlocks = (needSamples + voice.mSamplesPerBlock-1)
                    / voice.mSamplesPerBlock;
                if(!voice.mFlags.test(VoiceFlag::CallbackStopped)
                    && needBlocks > voice.mNumCallbackBlocks)
                {
                    auto const byteOffset = std::size_t{voice.mNumCallbackBlocks}
                        * voice.mBytesPerBlock;
                    auto const needBytes = (needBlocks-voice.mNumCallbackBlocks)
                        * voice.mBytesPerBlock;

                    auto const samples = IGNORE_FUNCTION_EFFECTS(std::visit([](auto &splspan)
                    { return std::as_writable_bytes(splspan); }, bufferListItem->mSamples));

                    auto const gotBytes = al::saturating_cast<unsigned>(bufferListItem->mCallback(
                        bufferListItem->mUserData, &samples[byteOffset],
                        gsl::narrow_cast<int>(needBytes)));

                    voice.mFlags.set(VoiceFlag::CallbackStopped, needBytes != gotBytes);
                    if(gotBytes <= needBytes)
                        voice.mNumCallbackBlocks += gotBytes / voice.mBytesPerBlock;
                }
                auto const numSamples = voice.mNumCallbackBlocks * voice.mSamplesPerBlock;
                LoadBufferCallback(bufferListItem, cbOffset, numSamples, chan,
                    voice.mFrameStep, srcBuffer.first(bufferSize.src).subspan(srcSampleDelay));
            }
            else
            {
                auto const uintPos = al::saturating_cast<unsigned>(intPos);
                LoadBufferQueue(bufferListItem, bufferLoopItem, uintPos, chan, voice.mFrameStep,
                    srcBuffer.first(bufferSize.src).subspan(srcSampleDelay));
            }

            /* If there's a matching sample step and no phase offset, use a simple
             * copy for resampling.
             */
            if(increment == MixerFracOne && fracPos == 0)
                std::ranges::copy(srcBuffer.first(bufferSize.dst),
                    mixingSamples[chan].subspan(samplesLoaded).begin());
            else
                voice.mResampler(&voice.mResampleState, device.mResampleData, fracPos, increment,
                    mixingSamples[chan].subspan(samplesLoaded, bufferSize.dst));

            /* Store the last source samples used for next time. */
            if(vstate == Voice::Playing) [[likely]]
            {
                /* Only store samples for the end of the mix, excluding what
                 * gets loaded for decoder padding.
                 */
                if(auto const loadEnd = samplesLoaded + bufferSize.dst;
                    samplesToMix > samplesLoaded && samplesToMix <= loadEnd) [[likely]]
                {
                    auto const dstOffset = std::size_t{samplesToMix - samplesLoaded};
                    auto const srcOffset = (dstOffset*increment + fracPos) >> MixerFracBits;
                    std::ranges::copy(device.mResampleData | std::views::drop(srcOffset)
                        | std::views::take(prevSamples.size()), prevSamples.begin());
                }
            }

            samplesLoaded += bufferSize.dst;
            if(samplesLoaded < samplesToLoad)
            {
                fracPos += bufferSize.dst*increment;
                auto const srcOffset = fracPos >> MixerFracBits;
                fracPos &= MixerFracMask;
                if(intPos < 0)
                {
                    intPos += gsl::narrow_cast<int>(srcOffset);
                    cbOffset += al::saturating_cast<unsigned>(intPos);
                }
                else
                {
                    intPos = al::saturating_add(intPos, gsl::narrow_cast<int>(srcOffset));
                    cbOffset += srcOffset;
                }

                /* If more samples need to be loaded, copy the back of the
                 * resampleBuffer to the front to reuse it. prevSamples isn't
                 * reliable since it's only updated for the end of the mix.
                 */
                std::ranges::copy(device.mResampleData | std::views::drop(srcOffset)
                    | std::views::take(MaxResamplerPadding), device.mResampleData.begin());
            }
        }
    }

    if(voice.mDuplicateMono)
    {
        /* NOTE: a mono source shouldn't have a decoder or the VoiceIsAmbisonic
         * flag, so aliasing instead of copying to the second channel shouldn't
         * be a problem.
         */
        mixingSamples[1] = mixingSamples[0];
    }
    else for(auto &samples : mixingSamples.subspan(realChannels))
        std::ranges::fill(samples, 0.0f);
}


void DoHrtfMix(std::span<float const> const samples, DirectParams &parms, float const targetGain,
    std::size_t const counter, std::size_t outPos, bool const isPlaying, DeviceBase &device)
{
    auto const IrSize = device.mIrSize;
    auto const HrtfSamples = std::span{device.ExtraSampleData};
    auto const AccumSamples = std::span{device.HrtfAccumData};

    /* Copy the HRTF history and new input samples into a temp buffer. */
    auto const src_iter = std::ranges::copy(parms.Hrtf.History, HrtfSamples.begin()).out;
    std::ranges::copy(samples, src_iter);
    /* Copy the last used samples back into the history buffer for later. */
    if(isPlaying) [[likely]]
    {
        auto const endsamples = HrtfSamples.subspan(samples.size(), parms.Hrtf.History.size());
        std::ranges::copy(endsamples, parms.Hrtf.History.begin());
    }

    /* If fading and this is the first mixing pass, fade between the IRs. */
    auto fademix = 0_uz;
    if(counter && outPos == 0)
    {
        fademix = std::min(samples.size(), counter);

        auto gain = targetGain;

        /* The new coefficients need to fade in completely since they're
         * replacing the old ones. To keep the gain fading consistent,
         * interpolate between the old and new target gains given how much of
         * the fade time this mix handles.
         */
        if(counter > fademix)
        {
            auto const a = gsl::narrow_cast<float>(fademix) / gsl::narrow_cast<float>(counter);
            gain = al::lerp(parms.Hrtf.Old.Gain, targetGain, a);
        }

        auto const hrtfparams = MixHrtfFilter{
            parms.Hrtf.Target.Coeffs,
            parms.Hrtf.Target.Delay,
            0.0f, gain / gsl::narrow_cast<float>(fademix)};
        MixHrtfBlendSamples(HrtfSamples, AccumSamples.subspan(outPos), IrSize, &parms.Hrtf.Old,
            &hrtfparams, fademix);

        /* Update the old parameters with the result. */
        parms.Hrtf.Old = parms.Hrtf.Target;
        parms.Hrtf.Old.Gain = gain;
        outPos += fademix;
    }

    if(fademix < samples.size())
    {
        auto const todo = samples.size() - fademix;
        auto gain = targetGain;

        /* Interpolate the target gain if the gain fading lasts longer than
         * this mix.
         */
        if(counter > samples.size())
        {
            auto const a = gsl::narrow_cast<float>(todo)
                / gsl::narrow_cast<float>(counter-fademix);
            gain = al::lerp(parms.Hrtf.Old.Gain, targetGain, a);
        }

        auto const hrtfparams = MixHrtfFilter{
            parms.Hrtf.Target.Coeffs,
            parms.Hrtf.Target.Delay,
            parms.Hrtf.Old.Gain,
            (gain - parms.Hrtf.Old.Gain) / gsl::narrow_cast<float>(todo)};
        MixHrtfSamples(HrtfSamples.subspan(fademix), AccumSamples.subspan(outPos), IrSize,
            &hrtfparams, todo);

        /* Store the now-current gain for next time. */
        parms.Hrtf.Old.Gain = gain;
    }
}

void DoNfcMix(std::span<float const> const samples, std::span<FloatBufferLine> outBuffer,
    DirectParams &parms, std::span<float const, MaxOutputChannels> const outGains,
    unsigned const counter, unsigned const outPos, DeviceBase &device) noexcept NONBLOCKING
{
    MixSamples(samples, std::span{outBuffer[0]}.subspan(outPos), parms.Gains.Current[0],
        outGains[0], counter);
    outBuffer = outBuffer.subspan(1);
    auto CurrentGains = std::span{parms.Gains.Current}.subspan(1);
    auto TargetGains = outGains.subspan(1);

    auto const nfcsamples = std::span{device.ExtraSampleData}.first(samples.size());
    auto order = 1_uz;
    while(auto const chancount = std::size_t{device.NumChannelsPerOrder[order]})
    {
        /* TODO: Don't know why it thinks this is not nonblocking when the
         * member function pointer type is marked nonblocking.
         */
        IGNORE_FUNCTION_EFFECTS(
            (parms.NFCtrlFilter.*NfcProcess[order])(samples, nfcsamples);
        )
        MixSamples(nfcsamples, outBuffer.first(chancount), CurrentGains, TargetGains, counter,
            outPos);
        if(++order == MaxAmbiOrder+1)
            break;
        outBuffer = outBuffer.subspan(chancount);
        CurrentGains = CurrentGains.subspan(chancount);
        TargetGains = TargetGains.subspan(chancount);
    }
}

auto DoMix(Voice &voice, Voice::State const vstate, unsigned const numSends, unsigned const outPos,
    unsigned const counter, std::span<std::span<float> const> const mixingSamples,
    DeviceBase &device) -> void
{
    auto chandata = voice.mChans.begin();
    for(auto const samplespan : mixingSamples)
    {
        /* Now filter and mix to the appropriate outputs. */
        auto const FilterBuf = std::span{device.FilteredData};
        {
            auto &parms = chandata->mDryParams;
            auto const samples = DoFilters(parms.LowPass, parms.HighPass, FilterBuf, samplespan,
                voice.mDirect.FilterActive);

            if(voice.mFlags.test(VoiceFlag::HasHrtf))
            {
                auto const targetGain = parms.Hrtf.Target.Gain
                    * gsl::narrow_cast<float>(vstate == Voice::Playing);
                DoHrtfMix(samples, parms, targetGain, counter, outPos, (vstate == Voice::Playing),
                    device);
            }
            else
            {
                auto const targetGains = (vstate == Voice::Playing) ? std::span{parms.Gains.Target}
                    : std::span{SilentCoeffs};
                if(voice.mFlags.test(VoiceFlag::HasNfc))
                    DoNfcMix(samples, voice.mDirect.Buffer, parms, targetGains, counter, outPos, device);
                else
                    MixSamples(samples, voice.mDirect.Buffer, parms.Gains.Current, targetGains, counter,
                        outPos);
            }
        }

        for(auto const send : std::views::iota(0u, numSends))
        {
            if(voice.mSend[send].Buffer.empty())
                continue;

            auto &parms = chandata->mWetParams[send];
            auto const samples = DoFilters(parms.LowPass, parms.HighPass, FilterBuf, samplespan,
                voice.mSend[send].FilterActive);

            auto const targetGains = (vstate == Voice::Playing) ? std::span{parms.Gains.Target}
                : std::span{SilentCoeffs}.first<MaxAmbiChannels>();
            MixSamples(samples, voice.mSend[send].Buffer, parms.Gains.Current, targetGains, counter,
                outPos);
        }

        ++chandata;
    }
}

} // namespace

void Voice::mix(State const vstate, ContextBase& context, nanoseconds const deviceTime,
    unsigned const samplesToDo) noexcept NONBLOCKING
{
    ASSUME(samplesToDo > 0);

    auto& device = context.mDevice;
    auto const numSends = device.NumAuxSends;

    /* Get voice info */
    auto bufPosInt = mPosition.load(std::memory_order_relaxed);
    auto bufPosFrac = mPositionFrac.load(std::memory_order_relaxed);
    auto *bufferListItem = mCurrentBuffer.load(std::memory_order_relaxed);
    auto *bufferLoopItem = mLoopBuffer.load(std::memory_order_relaxed);
    auto const increment = mStep;
    if(increment < 1) [[unlikely]]
    {
        /* If the voice is supposed to be stopping but can't be mixed, just
         * stop it before bailing.
         */
        if(vstate == Stopping)
            mPlayState.store(Stopped, std::memory_order_release);
        return;
    }

    /* If the static voice's current position is beyond the buffer loop end
     * position, disable looping.
     */
    if(mFlags.test(VoiceFlag::IsStatic) && bufferLoopItem)
    {
        if(std::cmp_greater_equal(bufPosInt, bufferListItem->mLoopEnd))
            bufferLoopItem = nullptr;
    }

    auto outPos = 0u;

    /* Check if we're doing a delayed start, and we start in this update. */
    if(mStartTime > deviceTime) [[unlikely]]
    {
        /* If the voice is supposed to be stopping but hasn't actually started
         * yet, make sure its stopped.
         */
        if(vstate == Stopping)
        {
            mPlayState.store(Stopped, std::memory_order_release);
            return;
        }

        /* If the start time is too far ahead, don't bother. */
        auto const diff = mStartTime - deviceTime;
        if(diff >= seconds{1})
            return;

        /* Get the number of samples ahead of the current time that output
         * should start at. Skip this update if it's beyond the output sample
         * count.
         */
        outPos = gsl::narrow_cast<unsigned>(round<seconds>(diff * device.mSampleRate).count());
        if(outPos >= samplesToDo) return;
    }

    /* Calculate the number of samples to mix, and the number of (resampled)
     * samples that need to be loaded (mixing samples and decoder padding).
     */
    auto const samplesToMix = samplesToDo - outPos;
    auto const samplesToLoad = samplesToMix + mDecoderPadding;

    /* Get a span of pointers to hold the floating point, deinterlaced,
     * resampled buffer data to be mixed.
     */
    auto samplePointers = std::array<std::span<float>, DeviceBase::MixerChannelsMax>{};
    auto const mixingSamples = std::span{samplePointers}
        .first((mFmtChannels == FmtChannels::Mono && !mDuplicateMono) ? 1_uz : mChans.size());
    {
        auto const channelStep = (samplesToLoad+3u)&~3u;
        auto base = device.mSampleData.end() - mixingSamples.size()*channelStep;
        std::ranges::generate(mixingSamples, [&base,samplesToLoad,channelStep]
        {
            const auto ret = base;
            std::advance(base, channelStep);
            return std::span{ret, samplesToLoad};
        });
    }

    LoadResampledSamples(*this, vstate, bufPosInt, bufPosFrac, increment, samplesToLoad,
        samplesToMix, bufferListItem, bufferLoopItem, mixingSamples, device);

    if(mDecoder)
    {
        mDecoder->decode(mixingSamples, (vstate==Playing));
        std::ranges::transform(mixingSamples, mixingSamples.begin(),
            [samplesToMix](std::span<float> const samples)
        { return samples.first(samplesToMix); });
    }

    if(mFlags.test(VoiceFlag::IsAmbisonic))
    {
        auto chandata = mChans.begin();
        for(auto const samplespan : mixingSamples)
        {
            chandata->mAmbiSplitter.processScale(samplespan, chandata->mAmbiHFScale,
                chandata->mAmbiLFScale);
            ++chandata;
        }
    }

    auto const counter = mFlags.test(VoiceFlag::IsFading) ? std::min(samplesToMix, 64u) : 0u;
    if(!counter)
    {
        /* No fading, just overwrite the old/current params. */
        for(auto &chandata : mChans)
        {
            if(auto &parms = chandata.mDryParams; !mFlags.test(VoiceFlag::HasHrtf))
                parms.Gains.Current = parms.Gains.Target;
            else
                parms.Hrtf.Old = parms.Hrtf.Target;

            std::ignore = std::ranges::mismatch(mSend | std::views::take(numSends),
                chandata.mWetParams, [](TargetData const &send, SendParams &parms)
            {
                if(!send.Buffer.empty())
                    parms.Gains.Current = parms.Gains.Target;
                return true;
            });
        }
    }

    DoMix(*this, vstate, numSends, outPos, counter, mixingSamples, device);

    mFlags.set(VoiceFlag::IsFading);

    /* Don't update positions and buffers if we were stopping. */
    if(vstate == Stopping) [[unlikely]]
    {
        mPlayState.store(Stopped, std::memory_order_release);
        return;
    }

    /* Update voice positions and buffers as needed. */
    bufPosFrac += increment*samplesToMix;
    auto const samplesDone = bufPosFrac >> MixerFracBits;
    bufPosInt = al::saturating_add(bufPosInt, gsl::narrow_cast<int>(samplesDone));
    bufPosFrac &= MixerFracMask;

    auto buffers_done = 0u;
    if(bufferListItem && bufPosInt > 0) [[likely]]
    {
        if(mFlags.test(VoiceFlag::IsStatic))
        {
            if(bufferLoopItem)
            {
                /* Handle looping static source */
                auto const LoopStart = bufferListItem->mLoopStart;
                auto const LoopEnd = bufferListItem->mLoopEnd;
                if(auto DataPosUInt = gsl::narrow_cast<unsigned>(bufPosInt); DataPosUInt >= LoopEnd)
                {
                    assert_check(LoopEnd > LoopStart);
                    DataPosUInt = ((DataPosUInt-LoopStart)%(LoopEnd-LoopStart)) + LoopStart;
                    bufPosInt = gsl::narrow_cast<int>(DataPosUInt);
                }
            }
            else
            {
                /* Handle non-looping static source */
                if(gsl::narrow_cast<unsigned>(bufPosInt) >= bufferListItem->mSampleLen)
                    bufferListItem = nullptr;
            }
        }
        else if(mFlags.test(VoiceFlag::IsCallback))
        {
            /* Handle callback buffer source */
            auto const endOffset = mCallbackBlockOffset
                + std::min(samplesDone, gsl::narrow_cast<unsigned>(bufPosInt));
            auto const blocksDone = endOffset / mSamplesPerBlock;
            if(blocksDone == 0)
                mCallbackBlockOffset = endOffset;
            else if(blocksDone < mNumCallbackBlocks)
            {
                auto const byteOffset = blocksDone * std::size_t{mBytesPerBlock};
                auto const byteEnd = mNumCallbackBlocks * std::size_t{mBytesPerBlock};
                auto const data = IGNORE_FUNCTION_EFFECTS(std::visit([](auto &splspan)
                { return std::as_writable_bytes(splspan); }, bufferListItem->mSamples));
                std::ranges::copy(data | std::views::take(byteEnd) | std::views::drop(byteOffset),
                    data.begin());
                mNumCallbackBlocks -= blocksDone;
                mCallbackBlockOffset = endOffset - blocksDone*mSamplesPerBlock;
            }
            else
            {
                bufferListItem = nullptr;
                mNumCallbackBlocks = 0;
                mCallbackBlockOffset = 0;
            }
        }
        else
        {
            /* Handle streaming source */
            do {
                if(bufferListItem->mSampleLen > gsl::narrow_cast<unsigned>(bufPosInt))
                    break;

                bufPosInt -= gsl::narrow_cast<int>(bufferListItem->mSampleLen);

                ++buffers_done;
                bufferListItem = bufferListItem->mNext.load(std::memory_order_relaxed);
                if(!bufferListItem) bufferListItem = bufferLoopItem;
            } while(bufferListItem);
        }
    }

    /* Capture the source ID in case it gets reset for stopping. */
    auto const sourceID = mSourceID.load(std::memory_order_relaxed);

    /* Update voice info */
    mPosition.store(bufPosInt, std::memory_order_relaxed);
    mPositionFrac.store(bufPosFrac, std::memory_order_relaxed);
    mCurrentBuffer.store(bufferListItem, std::memory_order_release);
    if(!bufferListItem)
    {
        mLoopBuffer.store(nullptr, std::memory_order_relaxed);
        mSourceID.store(0u, std::memory_order_release);
    }

    /* Send any events now, after the position/buffer info was updated. */
    auto const enabledevt = context.mEnabledEvts.load(std::memory_order_acquire);
    if(buffers_done > 0 && enabledevt.test(AsyncEnableBits::BufferCompleted))
    {
        auto& ring = *context.mAsyncEvents;
        if(auto const evt_vec = ring.getWriteVector(); !evt_vec[0].empty())
        {
            auto& evt = InitAsyncEvent<AsyncBufferCompleteEvent>(evt_vec[0].front());
            evt.mId = sourceID;
            evt.mCount = buffers_done;
            ring.writeAdvance(1);
        }
    }

    if(!bufferListItem)
    {
        /* If the voice just ended, set it to Stopping so the next render
         * ensures any residual noise fades to 0 amplitude.
         */
        mPlayState.store(Stopping, std::memory_order_release);
        if(enabledevt.test(AsyncEnableBits::SourceState))
            SendSourceStoppedEvent(context, sourceID);
    }
}

void Voice::prepare(DeviceBase *device)
{
    /* Mono can need 2 mixing channels when panning is enabled, which can be
     * done dynamically.
     *
     * UHJ2 and SuperStereo need 3 mixing channels, despite having only 2
     * buffer channels.
     *
     * Even if storing really high order ambisonics, we only mix channels for
     * orders up to the device order. The rest are simply dropped.
     */
    auto num_channels = (mFmtChannels == FmtChannels::Mono) ? 2u
        : (mFmtChannels == FmtChannels::UHJ2 || mFmtChannels == FmtChannels::SuperStereo) ? 3u
        : ChannelsFromFmt(mFmtChannels, std::min(mAmbiOrder, device->mAmbiOrder));
    if(num_channels > device->MixerChannelsMax) [[unlikely]]
    {
        ERR("Unexpected channel count: {} (limit: {}, {} : {})", num_channels,
            device->MixerChannelsMax, NameFromFormat(mFmtChannels), mAmbiOrder);
        num_channels = device->MixerChannelsMax;
    }
    if(mChans.capacity() > 2 && num_channels < mChans.capacity())
    {
        decltype(mChans){}.swap(mChans);
        decltype(mPrevSamples){}.swap(mPrevSamples);
    }
    mChans.resize(num_channels);
    mPrevSamples.resize(num_channels);

    mDecoder = nullptr;
    mDecoderPadding = 0;
    static constexpr auto init_decoder = []<typename T>(T arg [[maybe_unused]])
        -> std::pair<std::unique_ptr<DecoderBase>, unsigned>
    {
        using decoder_t = T::decoder_t;
        return {std::make_unique<decoder_t>(), unsigned{decoder_t::sInputPadding}};
    };
    if(mFmtChannels == FmtChannels::SuperStereo)
    {
        switch(UhjDecodeQuality)
        {
        case UhjQualityType::IIR:
            std::tie(mDecoder, mDecoderPadding) = init_decoder(UhjStereoDecoderIIR::Tag{});
            break;
        case UhjQualityType::FIR256:
            std::tie(mDecoder, mDecoderPadding) = init_decoder(UhjStereoDecoder256::Tag{});
            break;
        case UhjQualityType::FIR512:
            std::tie(mDecoder, mDecoderPadding) = init_decoder(UhjStereoDecoder512::Tag{});
            break;
        }
    }
    else if(IsUHJ(mFmtChannels))
    {
        switch(UhjDecodeQuality)
        {
        case UhjQualityType::IIR:
            std::tie(mDecoder, mDecoderPadding) = init_decoder(UhjDecoderIIR::Tag{});
            break;
        case UhjQualityType::FIR256:
            std::tie(mDecoder, mDecoderPadding) = init_decoder(UhjDecoder256::Tag{});
            break;
        case UhjQualityType::FIR512:
            std::tie(mDecoder, mDecoderPadding) = init_decoder(UhjDecoder512::Tag{});
            break;
        }
    }

    /* Clear the stepping value explicitly so the mixer knows not to mix this
     * until the update gets applied.
     */
    mStep = 0;

    /* Make sure the sample history is cleared. */
    std::ranges::fill(mPrevSamples | std::views::join, 0.0f);

    if(mFmtChannels == FmtChannels::UHJ2
        && !std::holds_alternative<UhjPostProcess>(device->mPostProcess))
    {
        /* 2-channel UHJ needs different shelf filters. However, we can't just
         * use different shelf filters after mixing it, given any old speaker
         * setup the user has. To make this work, we apply the expected shelf
         * filters for decoding UHJ2 to quad (only needs LF scaling), and act
         * as if those 4 quad channels are encoded right back into B-Format.
         *
         * This isn't perfect, but without an entirely separate and limited
         * UHJ2 path, it's better than nothing.
         *
         * Note this isn't needed with UHJ output (UHJ2->B-Format->UHJ2 is
         * identity, so don't mess with it).
         */
        const auto splitter = BandSplitter{device->mXOverFreq
            / gsl::narrow_cast<float>(device->mSampleRate)};
        std::ranges::for_each(mChans, [splitter,device](ChannelData &chandata)
        {
            chandata.mAmbiHFScale = 1.0f;
            chandata.mAmbiLFScale = 1.0f;
            chandata.mAmbiSplitter = splitter;
            chandata.mDryParams = DirectParams{};
            chandata.mDryParams.NFCtrlFilter = device->mNFCtrlFilter;
            std::ranges::fill(chandata.mWetParams | std::views::take(device->NumAuxSends),
                SendParams{});
        });
        mChans[0].mAmbiLFScale = DecoderBase::sWLFScale;
        mChans[1].mAmbiLFScale = DecoderBase::sXYLFScale;
        mChans[2].mAmbiLFScale = DecoderBase::sXYLFScale;
        mFlags.set(VoiceFlag::IsAmbisonic);
    }
    /* Don't need to set the VoiceIsAmbisonic flag if the device is not higher
     * order than the voice. No HF scaling is necessary to mix it.
     */
    else if(mAmbiOrder && device->mAmbiOrder > mAmbiOrder)
    {
        const auto ordersSpan = Is2DAmbisonic(mFmtChannels)
            ? std::span<std::uint8_t const>{AmbiIndex::OrderFrom2DChannel}
            : std::span<std::uint8_t const>{AmbiIndex::OrderFromChannel};
        const auto scales = AmbiScale::GetHFOrderScales(mAmbiOrder, device->mAmbiOrder,
            device->m2DMixing);

        const auto splitter = BandSplitter{device->mXOverFreq
            / gsl::narrow_cast<float>(device->mSampleRate)};
        std::ignore = std::ranges::mismatch(mChans, ordersSpan,
            [&scales,splitter,device](ChannelData &chandata, std::uint8_t const scaleidx)
        {
            chandata.mAmbiHFScale = scales[scaleidx];
            chandata.mAmbiLFScale = 1.0f;
            chandata.mAmbiSplitter = splitter;
            chandata.mDryParams = DirectParams{};
            chandata.mDryParams.NFCtrlFilter = device->mNFCtrlFilter;
            std::ranges::fill(chandata.mWetParams | std::views::take(device->NumAuxSends),
                SendParams{});
            return true;
        });
        mFlags.set(VoiceFlag::IsAmbisonic);
    }
    else
    {
        std::ranges::for_each(mChans, [device](ChannelData &chandata)
        {
            chandata.mDryParams = DirectParams{};
            chandata.mDryParams.NFCtrlFilter = device->mNFCtrlFilter;
            std::ranges::fill(chandata.mWetParams | std::views::take(device->NumAuxSends),
                SendParams{});
        });
        mFlags.reset(VoiceFlag::IsAmbisonic);
    }
}
