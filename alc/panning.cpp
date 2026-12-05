/**
 * OpenAL cross platform audio library
 * Copyright (C) 1999-2010 by authors.
 * This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 *  License along with this library; if not, write to the
 *  Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 * Or go to http://www.gnu.org/copyleft/lgpl.html
 */

#include "config.h"

#include <charconv>

#include "core/filters/nfc.h"
#include "core/filters/splitter.h"

#if HAVE_CXXMODULES
/* HACK: GCC 16 seems to have an issue when trying to use the StereoEncoding
 * enum in an optional when it's defined through the module. Including the
 * header to directly define it seems to work around it.
 */
#if !defined(__INTEL_COMPILER) && !defined(__clang__) && defined(__GNUC__) && __GNUC__ == 16
#include "alc/device.h"
#endif
import common.std;
import openal;

import alc.alconfig;
import alc.alu;
import alc.context;
import alc.device;
import alstring;
import core.ambdec;
import core.ambi_utils;
import core.bformatdec;
import core.bs2b;
import core.devformat;
import core.effectslot;
import core.front_stablizer;
import core.hrtf;
import core.hrtfstore;
import core.logging;
import core.mixer.hrtfdefs;
import core.mixparams;
import core.tsmefilter;
import core.uhjfilter;
import gsl;
import numeric;
import opthelpers;
import zudl;
#include "gsl_macros.hpp"

#else

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "AL/alext.h"

#include "alc/alconfig.hpp"
#include "alc/alu.hpp"
#include "alc/context.hpp"
#include "alc/device.h"
#include "alstring.h"
#include "core/ambdec.hpp"
#include "core/ambi_utils.hpp"
#include "core/bformatdec.hpp"
#include "core/bs2b.hpp"
#include "core/devformat.hpp"
#include "core/effectslot.h"
#include "core/front_stablizer.hpp"
#include "core/hrtf.hpp"
#include "core/hrtfstore.hpp"
#include "core/logging.h"
#include "core/mixer/hrtfdefs.hpp"
#include "core/mixparams.hpp"
#include "core/tsmefilter.hpp"
#include "core/uhjfilter.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif


namespace {

using namespace std::string_view_literals;
using std::chrono::seconds;
using std::chrono::nanoseconds;

[[nodiscard]]
auto GetLabelFromChannel(Channel const channel) -> std::string_view
{
    switch(channel)
    {
    case Channel::FrontLeft: return "front-left"sv;
    case Channel::FrontRight: return "front-right"sv;
    case Channel::FrontCenter: return "front-center"sv;
    case Channel::LFE: return "lfe"sv;
    case Channel::BackLeft: return "back-left"sv;
    case Channel::BackRight: return "back-right"sv;
    case Channel::BackCenter: return "back-center"sv;
    case Channel::SideLeft: return "side-left"sv;
    case Channel::SideRight: return "side-right"sv;

    case Channel::TopFrontLeft: return "top-front-left"sv;
    case Channel::TopFrontCenter: return "top-front-center"sv;
    case Channel::TopFrontRight: return "top-front-right"sv;
    case Channel::TopCenter: return "top-center"sv;
    case Channel::TopBackLeft: return "top-back-left"sv;
    case Channel::TopBackCenter: return "top-back-center"sv;
    case Channel::TopBackRight: return "top-back-right"sv;

    case Channel::BottomFrontLeft: return "bottom-front-left"sv;
    case Channel::BottomFrontRight: return "bottom-front-right"sv;
    case Channel::BottomBackLeft: return "bottom-back-left"sv;
    case Channel::BottomBackRight: return "bottom-back-right"sv;

    case Channel::Aux0: return "Aux0"sv;
    case Channel::Aux1: return "Aux1"sv;
    case Channel::Aux2: return "Aux2"sv;
    case Channel::Aux3: return "Aux3"sv;
    case Channel::Aux4: return "Aux4"sv;
    case Channel::Aux5: return "Aux5"sv;
    case Channel::Aux6: return "Aux6"sv;
    case Channel::Aux7: return "Aux7"sv;
    case Channel::Aux8: return "Aux8"sv;
    case Channel::Aux9: return "Aux9"sv;
    case Channel::Aux10: return "Aux10"sv;
    case Channel::Aux11: return "Aux11"sv;
    case Channel::Aux12: return "Aux12"sv;
    case Channel::Aux13: return "Aux13"sv;
    case Channel::Aux14: return "Aux14"sv;
    case Channel::Aux15: return "Aux15"sv;
    }
    return "(unknown)"sv;
}

[[nodiscard]]
auto GetLayoutName(DevAmbiLayout const layout) noexcept -> std::string_view
{
    switch(layout)
    {
    case DevAmbiLayout::FuMa: return "FuMa"sv;
    case DevAmbiLayout::ACN: return "ACN"sv;
    }
    return "<unknown layout enum>"sv;
}

[[nodiscard]]
auto GetScalingName(DevAmbiScaling const scaling) noexcept -> std::string_view
{
    switch(scaling)
    {
    case DevAmbiScaling::FuMa: return "FuMa"sv;
    case DevAmbiScaling::SN3D: return "SN3D"sv;
    case DevAmbiScaling::N3D: return "N3D"sv;
    }
    return "<unknown scaling enum>"sv;
}


[[nodiscard]]
auto CreateStablizer(std::size_t const outchans, unsigned const srate)
    -> std::unique_ptr<FrontStablizer>
{
    auto stablizer = FrontStablizer::Create(outchans);

    /* Initialize band-splitting filter for the mid signal, with a crossover at
     * 5khz (could be higher).
     */
    stablizer->MidFilter.init(5000.0f / gsl::narrow_cast<float>(srate));
    std::ranges::fill(stablizer->ChannelFilters, stablizer->MidFilter);

    return stablizer;
}

void AllocChannels(al::Device& device, std::size_t const main_chans, std::size_t const real_chans)
{
    TRACE("Channel config, Main: {}, Real: {}", main_chans, real_chans);

    /* Allocate extra channels for any post-filter output. */
    const auto num_chans = main_chans + real_chans;

    TRACE("Allocating {} channels, {} bytes", num_chans, num_chans*sizeof(device.MixBuffer[0]));
    device.MixBuffer.resize(num_chans);
    auto const buffer = std::span{device.MixBuffer};

    device.Dry.Buffer = buffer.first(main_chans);
    if(real_chans != 0)
        device.RealOut.Buffer = buffer.subspan(main_chans, real_chans);
    else
        device.RealOut.Buffer = device.Dry.Buffer;
}


using ChannelCoeffs = std::array<float, MaxAmbiChannels>;
enum DecoderMode : bool {
    SingleBand, DualBand
};
enum SpatialMode : bool {
    Pantaphonic, /* 2D */
    Periphonic /* 3D */
};

template<DecoderMode Mode, std::size_t N>
struct DecoderConfig;

template<std::size_t N>
struct DecoderConfig<SingleBand, N> {
    std::uint8_t mOrder{};
    SpatialMode m3DMode{};
    std::array<Channel, N> mChannels{};
    DevAmbiScaling mScaling{};
    std::array<float, MaxAmbiOrder+1> mOrderGain{};
    std::array<ChannelCoeffs, N> mCoeffs{};
};

template<std::size_t N>
struct DecoderConfig<DualBand, N> {
    std::uint8_t mOrder{};
    SpatialMode m3DMode{};
    std::array<Channel, N> mChannels{};
    DevAmbiScaling mScaling{};
    std::array<float, MaxAmbiOrder+1> mOrderGainHF{};
    std::array<ChannelCoeffs, N> mCoeffsHF{};
    std::array<float, MaxAmbiOrder+1> mOrderGainLF{};
    std::array<ChannelCoeffs, N> mCoeffsLF{};
};

template<>
struct DecoderConfig<DualBand, 0> {
    std::uint8_t mOrder{};
    SpatialMode m3DMode{};
    std::span<Channel const> mChannels{};
    DevAmbiScaling mScaling{};
    std::span<float const> mOrderGain{};
    std::span<ChannelCoeffs const> mCoeffs{};
    std::span<float const> mOrderGainLF{};
    std::span<ChannelCoeffs const> mCoeffsLF{};

    template<std::size_t N>
    auto operator=(const DecoderConfig<SingleBand,N> &rhs) & noexcept -> DecoderConfig&
    {
        mOrder = rhs.mOrder;
        m3DMode = rhs.m3DMode;
        mChannels = rhs.mChannels;
        mScaling = rhs.mScaling;
        mOrderGain = rhs.mOrderGain;
        mCoeffs = rhs.mCoeffs;
        mOrderGainLF = {};
        mCoeffsLF = {};
        return *this;
    }

    template<std::size_t N>
    auto operator=(const DecoderConfig<DualBand,N> &rhs) & noexcept -> DecoderConfig&
    {
        mOrder = rhs.mOrder;
        m3DMode = rhs.m3DMode;
        mChannels = rhs.mChannels;
        mScaling = rhs.mScaling;
        mOrderGain = rhs.mOrderGainHF;
        mCoeffs = rhs.mCoeffsHF;
        mOrderGainLF = rhs.mOrderGainLF;
        mCoeffsLF = rhs.mCoeffsLF;
        return *this;
    }

    explicit operator bool() const noexcept { return !mChannels.empty(); }
};
using DecoderView = DecoderConfig<DualBand, 0>;


void InitNearFieldCtrl(al::Device& device, float const ctrl_dist, unsigned const order,
    SpatialMode const mode)
{
    static constexpr auto chans_per_order2d = std::array{1u, 2u, 2u, 2u, 2u};
    static constexpr auto chans_per_order3d = std::array{1u, 3u, 5u, 7u, 9u};

    static_assert(chans_per_order2d.size() == MaxAmbiOrder+1);
    static_assert(chans_per_order3d.size() == MaxAmbiOrder+1);

    /* NFC is only used when AvgSpeakerDist is greater than 0. */
    if(!device.configValue<bool>("decoder", "nfc").value_or(false) || !(ctrl_dist > 0.0f))
        return;

    device.AvgSpeakerDist = std::clamp(ctrl_dist, 0.1f, 10.0f);
    TRACE("Using near-field reference distance: {:.2f} meters", device.AvgSpeakerDist);

    const auto w1 = SpeedOfSoundMetersPerSec / device.AvgSpeakerDist
        / gsl::narrow_cast<float>(device.mSampleRate);
    device.mNFCtrlFilter.init(w1);

    std::ranges::fill(device.NumChannelsPerOrder, 0u);
    std::ranges::copy(((mode == Periphonic) ? chans_per_order3d : chans_per_order2d)
        | std::views::take(order+1u), device.NumChannelsPerOrder.begin());
}

void InitDistanceComp(al::Device& device, std::span<Channel const> const channels,
    const std::span<float const, MaxOutputChannels> dists)
{
    const auto maxdist = std::ranges::max(dists);

    if(!device.configValue<bool>("decoder", "distance-comp").value_or(true) || !(maxdist > 0.0f))
        return;

    const auto distSampleScale = gsl::narrow_cast<float>(device.mSampleRate)
        / SpeedOfSoundMetersPerSec;

    struct DistCoeffs { unsigned Length{0u}; float Gain{1.0f}; };
    auto ChanDelay = std::vector<DistCoeffs>{};
    ChanDelay.reserve(device.RealOut.Buffer.size());

    auto total = 0_uz;
    for(auto chidx = 0_uz;chidx < channels.size();++chidx)
    {
        const auto ch = channels[chidx];
        const auto idx = std::size_t{device.RealOut.IndexFor(ch)};
        if(idx == InvalidChannelIndex)
            continue;

        const auto distance = dists[chidx];

        /* Distance compensation only delays in steps of the sample rate. This
         * is a bit less accurate since the delay time falls to the nearest
         * sample time, but it's far simpler as it doesn't have to deal with
         * phase offsets. This means at 48khz, for instance, the distance delay
         * will be in steps of about 7 millimeters.
         */
        auto delay = std::round((maxdist-distance) * distSampleScale);
        if(delay > float{DistanceComp::MaxDelay-1})
        {
            ERR("Delay for channel {} ({}) exceeds buffer length ({} > {})", idx,
                GetLabelFromChannel(ch), delay, DistanceComp::MaxDelay-1);
            delay = float{DistanceComp::MaxDelay-1};
        }

        ChanDelay.resize(std::max(ChanDelay.size(), idx+1_uz));
        if(distance > 0.0f)
        {
            ChanDelay[idx].Length = al::saturating_cast<unsigned>(delay);
            ChanDelay[idx].Gain = distance / maxdist;
        }
        TRACE("Channel {} distance comp: {} samples, {:f} gain", GetLabelFromChannel(ch),
            ChanDelay[idx].Length, ChanDelay[idx].Gain);

        /* Round up to the next 4th sample, so each channel buffer starts
         * 16-byte aligned.
         */
        total += RoundFromZero(ChanDelay[idx].Length, 4);
    }

    if(total > 0)
    {
        auto chandelays = DistanceComp::Create(total);
        auto chanbuffer = chandelays->mSamples.begin();

        std::ranges::transform(ChanDelay, chandelays->mChannels.begin(),
            [&chanbuffer](DistCoeffs const &data)
        {
            auto const ret = DistanceComp::ChanData{
                .Buffer = std::span{chanbuffer, data.Length},
                .Gain = data.Gain};
            std::advance(chanbuffer, RoundFromZero(data.Length, 4));
            return ret;
        });
        device.ChannelDelays = std::move(chandelays);
    }
}


constexpr auto GetAmbiScales(DevAmbiScaling const scaletype) noexcept
{
    switch(scaletype)
    {
        case DevAmbiScaling::FuMa: return std::span{AmbiScale::FromFuMa};
        case DevAmbiScaling::SN3D: return std::span{AmbiScale::FromSN3D};
        case DevAmbiScaling::N3D: break;
    }
    return std::span{AmbiScale::FromN3D};
}

constexpr auto GetAmbiLayout(DevAmbiLayout const layouttype) noexcept
{
    switch(layouttype)
    {
        case DevAmbiLayout::FuMa: return std::span{AmbiIndex::FromFuMa};
        case DevAmbiLayout::ACN: break;
    }
    return std::span{AmbiIndex::FromACN};
}


auto MakeDecoderView(al::Device const& device, AmbDecConf const *const conf,
    DecoderConfig<DualBand,MaxOutputChannels> &decoder) -> DecoderView
{
    auto ret = DecoderView{};

    decoder.mOrder = (conf->ChanMask > Ambi3OrderMask) ? std::uint8_t{4} :
        (conf->ChanMask > Ambi2OrderMask) ? std::uint8_t{3} :
        (conf->ChanMask > Ambi1OrderMask) ? std::uint8_t{2} : std::uint8_t{1};
    decoder.m3DMode = (conf->ChanMask&AmbiPeriphonicMask) ? Periphonic : Pantaphonic;

    switch(conf->CoeffScale)
    {
    case AmbDecScale::N3D: decoder.mScaling = DevAmbiScaling::N3D; break;
    case AmbDecScale::SN3D: decoder.mScaling = DevAmbiScaling::SN3D; break;
    case AmbDecScale::FuMa: decoder.mScaling = DevAmbiScaling::FuMa; break;
    }

    std::ranges::copy(conf->HFOrderGain | std::views::take(decoder.mOrderGainHF.size()),
        decoder.mOrderGainHF.begin());
    std::ranges::copy(conf->LFOrderGain | std::views::take(decoder.mOrderGainLF.size()),
        decoder.mOrderGainLF.begin());

    const auto num_coeffs = (decoder.m3DMode==Periphonic) ? AmbiChannelsFromOrder(decoder.mOrder)
        : Ambi2DChannelsFromOrder(decoder.mOrder);
    const auto idx_map = (decoder.m3DMode == Periphonic)
        ? std::span<std::uint8_t const>{AmbiIndex::FromACN}
        : std::span<std::uint8_t const>{AmbiIndex::FromACN2D};
    const auto hfmatrix = conf->HFMatrix;
    const auto lfmatrix = conf->LFMatrix;

    auto chan_count = 0u;
    for(const auto &speaker : conf->Speakers)
    {
        /* NOTE: AmbDec does not define any standard speaker names, however
         * for this to work we have to by able to find the output channel
         * the speaker definition corresponds to. Therefore, OpenAL Soft
         * requires these channel labels to be recognized:
         *
         * LF = Front left
         * RF = Front right
         * LS = Side left
         * RS = Side right
         * LB = Back left
         * RB = Back right
         * CE = Front center
         * CB = Back center
         * LFT = Top front left
         * RFT = Top front right
         * LBT = Top back left
         * RBT = Top back right
         * LFB = Bottom front left
         * RFB = Bottom front right
         * LBB = Bottom back left
         * RBB = Bottom back right
         *
         * Additionally, surround51 will acknowledge back speakers for side
         * channels, to avoid issues with an ambdec expecting 5.1 to use the
         * back channels.
         */
        auto ch = Channel{};
        if(speaker.Name == "LF"sv)
            ch = Channel::FrontLeft;
        else if(speaker.Name == "RF"sv)
            ch = Channel::FrontRight;
        else if(speaker.Name == "CE"sv)
            ch = Channel::FrontCenter;
        else if(speaker.Name == "LS"sv)
            ch = Channel::SideLeft;
        else if(speaker.Name == "RS"sv)
            ch = Channel::SideRight;
        else if(speaker.Name == "LB"sv)
            ch = (device.FmtChans==DevFmtChannels::X51) ? Channel::SideLeft : Channel::BackLeft;
        else if(speaker.Name == "RB"sv)
            ch = (device.FmtChans==DevFmtChannels::X51) ? Channel::SideRight : Channel::BackRight;
        else if(speaker.Name == "CB"sv)
            ch = Channel::BackCenter;
        else if(speaker.Name == "LFT"sv)
            ch = Channel::TopFrontLeft;
        else if(speaker.Name == "RFT"sv)
            ch = Channel::TopFrontRight;
        else if(speaker.Name == "LBT"sv)
            ch = Channel::TopBackLeft;
        else if(speaker.Name == "RBT"sv)
            ch = Channel::TopBackRight;
        else if(speaker.Name == "LFB"sv)
            ch = Channel::BottomFrontLeft;
        else if(speaker.Name == "RFB"sv)
            ch = Channel::BottomFrontRight;
        else if(speaker.Name == "LBB"sv)
            ch = Channel::BottomBackLeft;
        else if(speaker.Name == "RBB"sv)
            ch = Channel::BottomBackRight;
        else
        {
            auto idx = std::numeric_limits<unsigned>::max();
            if(speaker.Name.size() > 3 && speaker.Name.starts_with("AUX"sv))
            {
                const auto res = std::from_chars(std::to_address(speaker.Name.begin()+3),
                    std::to_address(speaker.Name.end()), idx);
                if(res.ptr != std::to_address(speaker.Name.end()))
                    idx = std::numeric_limits<unsigned>::max();
            }

            if(idx >= al::countof<Channel>() - unsigned{al::to_underlying(Channel::Aux0)})
            {
                ERR("AmbDec speaker label \"{}\" not recognized", speaker.Name);
                continue;
            }
            ch = static_cast<Channel>(unsigned{al::to_underlying(Channel::Aux0)} + idx);
        }

        decoder.mChannels[chan_count] = ch;
        for(auto const dst : std::views::iota(0_uz, num_coeffs))
            decoder.mCoeffsHF[chan_count][dst] = hfmatrix[chan_count][idx_map[dst]];
        if(conf->FreqBands > 1)
        {
            for(auto const dst : std::views::iota(0_uz, num_coeffs))
                decoder.mCoeffsLF[chan_count][dst] = lfmatrix[chan_count][idx_map[dst]];
        }
        ++chan_count;
    }

    if(chan_count > 0)
    {
        ret.mOrder = decoder.mOrder;
        ret.m3DMode = decoder.m3DMode;
        ret.mScaling = decoder.mScaling;
        ret.mChannels = std::span{decoder.mChannels}.first(chan_count);
        ret.mOrderGain = decoder.mOrderGainHF;
        ret.mCoeffs = std::span{decoder.mCoeffsHF}.first(chan_count);
        if(conf->FreqBands > 1)
        {
            ret.mOrderGainLF = decoder.mOrderGainLF;
            ret.mCoeffsLF = std::span{decoder.mCoeffsLF}.first(chan_count);
        }
    }
    return ret;
}

constexpr auto MonoConfig = DecoderConfig<SingleBand, 1>{
    .mOrder = 0,
    .m3DMode = Pantaphonic,
    .mChannels = {Channel::FrontCenter},
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGain = {1.0f},
    .mCoeffs = std::to_array<ChannelCoeffs>({{1.0f}})
};
constexpr auto StereoConfig = DecoderConfig<SingleBand, 2>{
    .mOrder = 1,
    .m3DMode = Pantaphonic,
    .mChannels = {Channel::FrontLeft, Channel::FrontRight},
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGain = {1.0f, 1.0f},
    .mCoeffs = std::to_array<ChannelCoeffs>({
        {5.00000000e-1f,  2.88675135e-1f,  5.52305643e-2f},
        {5.00000000e-1f, -2.88675135e-1f,  5.52305643e-2f},
    })
};
constexpr auto QuadConfig = DecoderConfig<DualBand, 4>{
    .mOrder = 1,
    .m3DMode = Pantaphonic,
    .mChannels = {Channel::BackLeft, Channel::FrontLeft, Channel::FrontRight, Channel::BackRight},
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGainHF = {1.41421356e+0f, 1.00000000e+0f},
    .mCoeffsHF = std::to_array<ChannelCoeffs>({
        {2.50000000e-1f,  2.04124145e-1f, -2.04124145e-1f},
        {2.50000000e-1f,  2.04124145e-1f,  2.04124145e-1f},
        {2.50000000e-1f, -2.04124145e-1f,  2.04124145e-1f},
        {2.50000000e-1f, -2.04124145e-1f, -2.04124145e-1f},
    }),
    .mOrderGainLF = {1.00000000e+0f, 1.00000000e+0f},
    .mCoeffsLF = std::to_array<ChannelCoeffs>({
        {2.50000000e-1f,  2.04124145e-1f, -2.04124145e-1f},
        {2.50000000e-1f,  2.04124145e-1f,  2.04124145e-1f},
        {2.50000000e-1f, -2.04124145e-1f,  2.04124145e-1f},
        {2.50000000e-1f, -2.04124145e-1f, -2.04124145e-1f},
    })
};
constexpr auto X51Config = DecoderConfig<DualBand, 5>{
    .mOrder = 2,
    .m3DMode = Pantaphonic,
    .mChannels = {Channel::SideLeft, Channel::FrontLeft, Channel::FrontCenter, Channel::FrontRight,
        Channel::SideRight},
    .mScaling = DevAmbiScaling::FuMa,
    .mOrderGainHF = {1.00000000e+0f, 1.00000000e+0f, 1.00000000e+0f},
    .mCoeffsHF = std::to_array<ChannelCoeffs>({
        {5.67316000e-1f,  4.22920000e-1f, -3.15495000e-1f, -6.34490000e-2f, -2.92380000e-2f},
        {3.68584000e-1f,  2.72349000e-1f,  3.21616000e-1f,  1.92645000e-1f,  4.82600000e-2f},
        {1.83579000e-1f,  0.00000000e+0f,  1.99588000e-1f,  0.00000000e+0f,  9.62820000e-2f},
        {3.68584000e-1f, -2.72349000e-1f,  3.21616000e-1f, -1.92645000e-1f,  4.82600000e-2f},
        {5.67316000e-1f, -4.22920000e-1f, -3.15495000e-1f,  6.34490000e-2f, -2.92380000e-2f},
    }),
    .mOrderGainLF = {1.00000000e+0f, 1.00000000e+0f, 1.00000000e+0f},
    .mCoeffsLF = std::to_array<ChannelCoeffs>({
        {4.90109850e-1f,  3.77305010e-1f, -3.73106990e-1f, -1.25914530e-1f,  1.45133000e-2f},
        {1.49085730e-1f,  3.03561680e-1f,  1.53290060e-1f,  2.45112480e-1f, -1.50753130e-1f},
        {1.37654920e-1f,  0.00000000e+0f,  4.49417940e-1f,  0.00000000e+0f,  2.57844070e-1f},
        {1.49085730e-1f, -3.03561680e-1f,  1.53290060e-1f, -2.45112480e-1f, -1.50753130e-1f},
        {4.90109850e-1f, -3.77305010e-1f, -3.73106990e-1f,  1.25914530e-1f,  1.45133000e-2f},
    })
};
constexpr auto X61Config = DecoderConfig<SingleBand, 5>{
    .mOrder = 2,
    .m3DMode = Pantaphonic,
    .mChannels = {Channel::SideLeft, Channel::FrontLeft, Channel::FrontRight, Channel::SideRight,
        Channel::BackCenter},
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGain = {1.0f, 1.0f, 1.0f},
    .mCoeffs = std::to_array<ChannelCoeffs>({
        {2.04460341e-1f,  2.17177926e-1f, -4.39996780e-2f, -2.60790269e-2f, -6.87239792e-2f},
        {1.58923161e-1f,  9.21772680e-2f,  1.59658796e-1f,  6.66278083e-2f,  3.84686854e-2f},
        {1.58923161e-1f, -9.21772680e-2f,  1.59658796e-1f, -6.66278083e-2f,  3.84686854e-2f},
        {2.04460341e-1f, -2.17177926e-1f, -4.39996780e-2f,  2.60790269e-2f, -6.87239792e-2f},
        {2.50001688e-1f,  0.00000000e+0f, -2.50000094e-1f,  0.00000000e+0f,  6.05133395e-2f},
    })
};
constexpr auto X71Config = DecoderConfig<DualBand, 6>{
    .mOrder = 2,
    .m3DMode = Pantaphonic,
    .mChannels = {Channel::BackLeft, Channel::SideLeft, Channel::FrontLeft, Channel::FrontRight,
        Channel::SideRight, Channel::BackRight},
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGainHF = {1.41421356e+0f, 1.22474487e+0f, 7.07106781e-1f},
    .mCoeffsHF = std::to_array<ChannelCoeffs>({
        {1.66666667e-1f,  9.62250449e-2f, -1.66666667e-1f, -1.49071198e-1f,  8.60662966e-2f},
        {1.66666667e-1f,  1.92450090e-1f,  0.00000000e+0f,  0.00000000e+0f, -1.72132593e-1f},
        {1.66666667e-1f,  9.62250449e-2f,  1.66666667e-1f,  1.49071198e-1f,  8.60662966e-2f},
        {1.66666667e-1f, -9.62250449e-2f,  1.66666667e-1f, -1.49071198e-1f,  8.60662966e-2f},
        {1.66666667e-1f, -1.92450090e-1f,  0.00000000e+0f,  0.00000000e+0f, -1.72132593e-1f},
        {1.66666667e-1f, -9.62250449e-2f, -1.66666667e-1f,  1.49071198e-1f,  8.60662966e-2f},
    }),
    .mOrderGainLF = {1.00000000e+0f, 1.00000000e+0f, 1.00000000e+0f},
    .mCoeffsLF = std::to_array<ChannelCoeffs>({
        {1.66666667e-1f,  9.62250449e-2f, -1.66666667e-1f, -1.49071198e-1f,  8.60662966e-2f},
        {1.66666667e-1f,  1.92450090e-1f,  0.00000000e+0f,  0.00000000e+0f, -1.72132593e-1f},
        {1.66666667e-1f,  9.62250449e-2f,  1.66666667e-1f,  1.49071198e-1f,  8.60662966e-2f},
        {1.66666667e-1f, -9.62250449e-2f,  1.66666667e-1f, -1.49071198e-1f,  8.60662966e-2f},
        {1.66666667e-1f, -1.92450090e-1f,  0.00000000e+0f,  0.00000000e+0f, -1.72132593e-1f},
        {1.66666667e-1f, -9.62250449e-2f, -1.66666667e-1f,  1.49071198e-1f,  8.60662966e-2f},
    })
};
constexpr auto X3D71Config = DecoderConfig<DualBand, 6>{
    .mOrder = 1,
    .m3DMode = Periphonic,
    .mChannels = {Channel::Aux0, Channel::SideLeft, Channel::FrontLeft, Channel::FrontRight,
        Channel::SideRight, Channel::Aux1},
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGainHF = {1.73205081e+0f, 1.00000000e+0f},
    .mCoeffsHF = std::to_array<ChannelCoeffs>({
        {1.666666667e-01f,  0.000000000e+00f,  2.356640879e-01f, -1.667265410e-01f},
        {1.666666667e-01f,  2.033043281e-01f, -1.175581508e-01f, -1.678904388e-01f},
        {1.666666667e-01f,  2.033043281e-01f,  1.175581508e-01f,  1.678904388e-01f},
        {1.666666667e-01f, -2.033043281e-01f,  1.175581508e-01f,  1.678904388e-01f},
        {1.666666667e-01f, -2.033043281e-01f, -1.175581508e-01f, -1.678904388e-01f},
        {1.666666667e-01f,  0.000000000e+00f, -2.356640879e-01f,  1.667265410e-01f},
    }),
    .mOrderGainLF = {1.00000000e+0f, 1.00000000e+0f},
    .mCoeffsLF = std::to_array<ChannelCoeffs>({
        {1.666666667e-01f,  0.000000000e+00f,  2.356640879e-01f, -1.667265410e-01f},
        {1.666666667e-01f,  2.033043281e-01f, -1.175581508e-01f, -1.678904388e-01f},
        {1.666666667e-01f,  2.033043281e-01f,  1.175581508e-01f,  1.678904388e-01f},
        {1.666666667e-01f, -2.033043281e-01f,  1.175581508e-01f,  1.678904388e-01f},
        {1.666666667e-01f, -2.033043281e-01f, -1.175581508e-01f, -1.678904388e-01f},
        {1.666666667e-01f,  0.000000000e+00f, -2.356640879e-01f,  1.667265410e-01f},
    })
};
constexpr auto X714Config = DecoderConfig<SingleBand, 10>{
    .mOrder = 1,
    .m3DMode = Periphonic,
    .mChannels = {Channel::FrontLeft, Channel::FrontRight, Channel::SideLeft, Channel::SideRight,
        Channel::BackLeft, Channel::BackRight, Channel::TopFrontLeft, Channel::TopFrontRight,
        Channel::TopBackLeft, Channel::TopBackRight },
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGain = {1.00000000e+0f, 1.00000000e+0f, 1.00000000e+0f},
    .mCoeffs = std::to_array<ChannelCoeffs>({
        {1.27149251e-01f,  7.63047539e-02f, -3.64373750e-02f,  1.59700680e-01f},
        {1.07005418e-01f, -7.67638760e-02f, -4.92129762e-02f,  1.29012797e-01f},
        {1.26400196e-01f,  1.77494694e-01f, -3.71203389e-02f,  0.00000000e+00f},
        {1.26396516e-01f, -1.77488059e-01f, -3.71297878e-02f,  0.00000000e+00f},
        {1.06996956e-01f,  7.67615256e-02f, -4.92166307e-02f, -1.29001640e-01f},
        {1.27145671e-01f, -7.63003471e-02f, -3.64353304e-02f, -1.59697510e-01f},
        {8.80919747e-02f,  7.48940670e-02f,  9.08786244e-02f,  6.22527183e-02f},
        {1.57880745e-01f, -7.28755272e-02f,  1.82364187e-01f,  8.74240284e-02f},
        {1.57892225e-01f,  7.28944768e-02f,  1.82363474e-01f, -8.74301086e-02f},
        {8.80892603e-02f, -7.48948724e-02f,  9.08779842e-02f, -6.22480443e-02f},
    })
};
constexpr auto X7144Config = DecoderConfig<DualBand, 14>{
    .mOrder = 1,
    .m3DMode = Periphonic,
    .mChannels = {Channel::BackLeft, Channel::SideLeft, Channel::FrontLeft, Channel::FrontRight,
        Channel::SideRight, Channel::BackRight, Channel::TopBackLeft, Channel::TopFrontLeft,
        Channel::TopFrontRight, Channel::TopBackRight, Channel::BottomBackLeft,
        Channel::BottomFrontLeft, Channel::BottomFrontRight, Channel::BottomBackRight},
    .mScaling = DevAmbiScaling::N3D,
    .mOrderGainHF = {2.64575131e+0f, 1.52752523e+0f},
    .mCoeffsHF = std::to_array<ChannelCoeffs>({
        {7.14285714e-02f,  5.09426708e-02f,  0.00000000e+00f, -8.82352941e-02f},
        {7.14285714e-02f,  1.01885342e-01f,  0.00000000e+00f,  0.00000000e+00f},
        {7.14285714e-02f,  5.09426708e-02f,  0.00000000e+00f,  8.82352941e-02f},
        {7.14285714e-02f, -5.09426708e-02f,  0.00000000e+00f,  8.82352941e-02f},
        {7.14285714e-02f, -1.01885342e-01f,  0.00000000e+00f,  0.00000000e+00f},
        {7.14285714e-02f, -5.09426708e-02f,  0.00000000e+00f, -8.82352941e-02f},
        {7.14285714e-02f,  5.88235294e-02f,  1.25000000e-01f, -5.88235294e-02f},
        {7.14285714e-02f,  5.88235294e-02f,  1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f,  1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f,  1.25000000e-01f, -5.88235294e-02f},
        {7.14285714e-02f,  5.88235294e-02f, -1.25000000e-01f, -5.88235294e-02f},
        {7.14285714e-02f,  5.88235294e-02f, -1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f, -1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f, -1.25000000e-01f, -5.88235294e-02f},
    }),
    .mOrderGainLF = {1.00000000e+0f, 1.00000000e+0f},
    .mCoeffsLF = std::to_array<ChannelCoeffs>({
        {7.14285714e-02f,  5.09426708e-02f,  0.00000000e+00f, -8.82352941e-02f},
        {7.14285714e-02f,  1.01885342e-01f,  0.00000000e+00f,  0.00000000e+00f},
        {7.14285714e-02f,  5.09426708e-02f,  0.00000000e+00f,  8.82352941e-02f},
        {7.14285714e-02f, -5.09426708e-02f,  0.00000000e+00f,  8.82352941e-02f},
        {7.14285714e-02f, -1.01885342e-01f,  0.00000000e+00f,  0.00000000e+00f},
        {7.14285714e-02f, -5.09426708e-02f,  0.00000000e+00f, -8.82352941e-02f},
        {7.14285714e-02f,  5.88235294e-02f,  1.25000000e-01f, -5.88235294e-02f},
        {7.14285714e-02f,  5.88235294e-02f,  1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f,  1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f,  1.25000000e-01f, -5.88235294e-02f},
        {7.14285714e-02f,  5.88235294e-02f, -1.25000000e-01f, -5.88235294e-02f},
        {7.14285714e-02f,  5.88235294e-02f, -1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f, -1.25000000e-01f,  5.88235294e-02f},
        {7.14285714e-02f, -5.88235294e-02f, -1.25000000e-01f, -5.88235294e-02f},
    })
};


struct PanningProc {
    std::unique_ptr<BFormatDec> decoder{};
    std::unique_ptr<FrontStablizer> stablizer{};
};

[[nodiscard]]
auto InitPanning(al::Device& device, bool const hqdec=false, bool const stablize=false,
    DecoderView decoder={}) -> PanningProc
{
    if(!decoder)
    {
        switch(device.FmtChans)
        {
        case DevFmtChannels::Mono: decoder = MonoConfig; break;
        case DevFmtChannels::Stereo: decoder = StereoConfig; break;
        case DevFmtChannels::Quad: decoder = QuadConfig; break;
        case DevFmtChannels::X51: decoder = X51Config; break;
        case DevFmtChannels::X61: decoder = X61Config; break;
        case DevFmtChannels::X71: decoder = X71Config; break;
        case DevFmtChannels::X714: decoder = X714Config; break;
        case DevFmtChannels::X7144: decoder = X7144Config; break;
        case DevFmtChannels::X3D71: decoder = X3D71Config; break;
        case DevFmtChannels::Ambi3D:
            /* For Ambi3D, the ambisonic order is already set. */
            const auto count = AmbiChannelsFromOrder(device.mAmbiOrder);
            const auto acnmap = GetAmbiLayout(device.mAmbiLayout).first(count);
            const auto n3dscale = GetAmbiScales(device.mAmbiScale);

            std::ranges::transform(acnmap, device.Dry.AmbiMap.begin(),
                [n3dscale](std::uint8_t const acn) noexcept -> BFChannelConfig
            { return BFChannelConfig{1.0f/n3dscale[acn], acn}; });
            AllocChannels(device, count, 0);
            device.m2DMixing = false;

            auto avg_dist = float{};
            if(auto const distopt = device.configValue<float>("decoder", "speaker-dist"))
                avg_dist = *distopt;
            else if(auto const delayopt = device.configValue<float>("decoder", "nfc-ref-delay"))
            {
                WARN("nfc-ref-delay is deprecated, use speaker-dist instead");
                avg_dist = *delayopt * SpeedOfSoundMetersPerSec;
            }

            TRACE("{}{} order ambisonic output ({} layout, {} scaling)", device.mAmbiOrder,
                GetCounterSuffix(device.mAmbiOrder), GetLayoutName(device.mAmbiLayout),
                GetScalingName(device.mAmbiScale));
            InitNearFieldCtrl(device, avg_dist, device.mAmbiOrder, Periphonic);
            return {};
        }
    }

    const auto ambicount = (decoder.m3DMode == Periphonic)
        ? AmbiChannelsFromOrder(decoder.mOrder)
        : Ambi2DChannelsFromOrder(decoder.mOrder);
    const auto dual_band = hqdec && !decoder.mCoeffsLF.empty();
    auto chancoeffs = std::vector<ChannelDec>{};
    auto chancoeffslf = std::vector<ChannelDec>{};
    for(const auto i : std::views::iota(0_uz, decoder.mChannels.size()))
    {
        const auto idx = std::size_t{device.RealOut.IndexFor(decoder.mChannels[i])};
        if(idx == InvalidChannelIndex)
        {
            ERR("Failed to find {} channel in device",
                GetLabelFromChannel(decoder.mChannels[i]));
            continue;
        }

        const auto ordermap = (decoder.m3DMode == Periphonic)
            ? std::span<std::uint8_t const>{AmbiIndex::OrderFromChannel}
            : std::span<std::uint8_t const>{AmbiIndex::OrderFrom2DChannel};

        chancoeffs.resize(std::max(chancoeffs.size(), idx+1_zu), ChannelDec{});
        std::ranges::transform(decoder.mCoeffs[i] | std::views::take(ambicount), ordermap,
            chancoeffs[idx].begin(),
            [&decoder](float const coeff, std::uint8_t const order) -> float
        { return coeff * decoder.mOrderGain[order]; });

        if(!dual_band)
            continue;

        chancoeffslf.resize(std::max(chancoeffslf.size(), idx+1_zu), ChannelDec{});
        std::ranges::transform(decoder.mCoeffsLF[i] | std::views::take(ambicount), ordermap,
            chancoeffslf[idx].begin(),
            [&decoder](float const coeff, std::uint8_t const order) -> float
        { return coeff * decoder.mOrderGainLF[order]; });
    }

    /* For non-Ambi3D, set the ambisonic order. */
    device.mAmbiOrder = decoder.mOrder;
    device.m2DMixing = decoder.m3DMode == Pantaphonic;

    const auto acnmap = (decoder.m3DMode == Periphonic)
        ? std::span{AmbiIndex::FromACN}.first(ambicount)
        : std::span{AmbiIndex::FromACN2D}.first(ambicount);
    const auto coeffscale = GetAmbiScales(decoder.mScaling);
    std::ranges::transform(acnmap, device.Dry.AmbiMap.begin(),
        [coeffscale](std::uint8_t const acn) noexcept
    { return BFChannelConfig{1.0f/coeffscale[acn], acn}; });
    AllocChannels(device, ambicount, device.channelsFromFmt());

    auto stablizer = std::unique_ptr<FrontStablizer>{};
    if(stablize)
    {
        /* Only enable the stablizer if the decoder does not output to the
         * front-center channel.
         */
        const auto cidx = std::size_t{device.RealOut.IndexFor(Channel::FrontCenter)};
        auto hasfc = false;
        if(cidx < chancoeffs.size())
        {
            for(const auto &coeff : chancoeffs[cidx])
                hasfc |= coeff != 0.0f;
        }
        if(!hasfc && cidx < chancoeffslf.size())
        {
            for(const auto &coeff : chancoeffslf[cidx])
                hasfc |= coeff != 0.0f;
        }
        if(!hasfc)
        {
            stablizer = CreateStablizer(device.channelsFromFmt(), device.mSampleRate);
            TRACE("Front stablizer enabled");
        }
    }

    TRACE("Enabling {}-band {}-order{} ambisonic decoder", !dual_band ? "single" : "dual",
        (decoder.mOrder > 3) ? "fourth" :
        (decoder.mOrder > 2) ? "third" :
        (decoder.mOrder > 1) ? "second" : "first",
        (decoder.m3DMode == Periphonic) ? " periphonic" : "");
    auto bformatdec = std::make_unique<BFormatDec>(ambicount, chancoeffs, chancoeffslf,
        device.mXOverFreq / gsl::narrow_cast<float>(device.mSampleRate));
    return {.decoder=std::move(bformatdec), .stablizer=std::move(stablizer)};
}

[[nodiscard]]
auto InitHrtfPanning(al::Device& device) -> std::unique_ptr<DirectHrtfState>
{
    static constexpr auto Deg180 = std::numbers::pi_v<float>;
    static constexpr auto Deg_90 = Deg180 / 2.0f /* 90 degrees*/;
    static constexpr auto Deg_45 = Deg_90 / 2.0f /* 45 degrees*/;
    static constexpr auto Deg135 = Deg_45 * 3.0f /*135 degrees*/;
    static constexpr auto Deg_21 = 3.648638281e-01f /* 20~ 21 degrees*/;
    static constexpr auto Deg_32 = 5.535743589e-01f /* 31~ 32 degrees*/;
    static constexpr auto Deg_35 = 6.154797087e-01f /* 35~ 36 degrees*/;
    static constexpr auto Deg_58 = 1.017221968e+00f /* 58~ 59 degrees*/;
    static constexpr auto Deg_69 = 1.205932499e+00f /* 69~ 70 degrees*/;
    static constexpr auto Deg111 = 1.935660155e+00f /*110~111 degrees*/;
    static constexpr auto Deg122 = 2.124370686e+00f /*121~122 degrees*/;
    static constexpr auto Deg148 = 2.588018295e+00f /*148~149 degrees*/;
    static constexpr auto AmbiPoints1O = std::to_array<AngularPoint>({
        {EvRadians{ Deg_35}, AzRadians{-Deg_45}},
        {EvRadians{ Deg_35}, AzRadians{-Deg135}},
        {EvRadians{ Deg_35}, AzRadians{ Deg_45}},
        {EvRadians{ Deg_35}, AzRadians{ Deg135}},
        {EvRadians{-Deg_35}, AzRadians{-Deg_45}},
        {EvRadians{-Deg_35}, AzRadians{-Deg135}},
        {EvRadians{-Deg_35}, AzRadians{ Deg_45}},
        {EvRadians{-Deg_35}, AzRadians{ Deg135}},
    });
    static constexpr auto AmbiPoints2O = std::to_array<AngularPoint>({
        {EvRadians{-Deg_32}, AzRadians{   0.0f}},
        {EvRadians{   0.0f}, AzRadians{ Deg_58}},
        {EvRadians{ Deg_58}, AzRadians{ Deg_90}},
        {EvRadians{ Deg_32}, AzRadians{   0.0f}},
        {EvRadians{   0.0f}, AzRadians{ Deg122}},
        {EvRadians{-Deg_58}, AzRadians{-Deg_90}},
        {EvRadians{-Deg_32}, AzRadians{ Deg180}},
        {EvRadians{   0.0f}, AzRadians{-Deg122}},
        {EvRadians{ Deg_58}, AzRadians{-Deg_90}},
        {EvRadians{ Deg_32}, AzRadians{ Deg180}},
        {EvRadians{   0.0f}, AzRadians{-Deg_58}},
        {EvRadians{-Deg_58}, AzRadians{ Deg_90}},
    });
    static constexpr auto AmbiPoints3O = std::to_array<AngularPoint>({
        {EvRadians{ Deg_69}, AzRadians{-Deg_90}},
        {EvRadians{ Deg_69}, AzRadians{ Deg_90}},
        {EvRadians{-Deg_69}, AzRadians{-Deg_90}},
        {EvRadians{-Deg_69}, AzRadians{ Deg_90}},
        {EvRadians{   0.0f}, AzRadians{-Deg_69}},
        {EvRadians{   0.0f}, AzRadians{-Deg111}},
        {EvRadians{   0.0f}, AzRadians{ Deg_69}},
        {EvRadians{   0.0f}, AzRadians{ Deg111}},
        {EvRadians{ Deg_21}, AzRadians{   0.0f}},
        {EvRadians{ Deg_21}, AzRadians{ Deg180}},
        {EvRadians{-Deg_21}, AzRadians{   0.0f}},
        {EvRadians{-Deg_21}, AzRadians{ Deg180}},
        {EvRadians{ Deg_35}, AzRadians{-Deg_45}},
        {EvRadians{ Deg_35}, AzRadians{-Deg135}},
        {EvRadians{ Deg_35}, AzRadians{ Deg_45}},
        {EvRadians{ Deg_35}, AzRadians{ Deg135}},
        {EvRadians{-Deg_35}, AzRadians{-Deg_45}},
        {EvRadians{-Deg_35}, AzRadians{-Deg135}},
        {EvRadians{-Deg_35}, AzRadians{ Deg_45}},
        {EvRadians{-Deg_35}, AzRadians{ Deg135}},
    });
    static constexpr auto AmbiPoints4O = std::to_array<AngularPoint>({
        {EvRadians{ Deg_69}, AzRadians{ Deg_90}},
        {EvRadians{ Deg_69}, AzRadians{-Deg_90}},
        {EvRadians{ Deg_58}, AzRadians{   0.0f}},
        {EvRadians{ Deg_58}, AzRadians{ Deg180}},
        {EvRadians{ Deg_35}, AzRadians{ Deg_45}},
        {EvRadians{ Deg_35}, AzRadians{ Deg135}},
        {EvRadians{ Deg_35}, AzRadians{-Deg_45}},
        {EvRadians{ Deg_35}, AzRadians{-Deg135}},
        {EvRadians{ Deg_32}, AzRadians{ Deg_90}},
        {EvRadians{ Deg_32}, AzRadians{-Deg_90}},
        {EvRadians{ Deg_21}, AzRadians{   0.0f}},
        {EvRadians{ Deg_21}, AzRadians{ Deg180}},
        {EvRadians{   0.0f}, AzRadians{ Deg_32}},
        {EvRadians{   0.0f}, AzRadians{ Deg148}},
        {EvRadians{   0.0f}, AzRadians{-Deg_32}},
        {EvRadians{   0.0f}, AzRadians{-Deg148}},
        {EvRadians{   0.0f}, AzRadians{ Deg_69}},
        {EvRadians{   0.0f}, AzRadians{-Deg_69}},
        {EvRadians{   0.0f}, AzRadians{ Deg111}},
        {EvRadians{   0.0f}, AzRadians{-Deg111}},
        {EvRadians{-Deg_21}, AzRadians{   0.0f}},
        {EvRadians{-Deg_21}, AzRadians{ Deg180}},
        {EvRadians{-Deg_32}, AzRadians{ Deg_90}},
        {EvRadians{-Deg_32}, AzRadians{-Deg_90}},
        {EvRadians{-Deg_35}, AzRadians{ Deg_45}},
        {EvRadians{-Deg_35}, AzRadians{ Deg135}},
        {EvRadians{-Deg_35}, AzRadians{-Deg_45}},
        {EvRadians{-Deg_35}, AzRadians{-Deg135}},
        {EvRadians{-Deg_58}, AzRadians{   0.0f}},
        {EvRadians{-Deg_58}, AzRadians{ Deg180}},
        {EvRadians{-Deg_69}, AzRadians{ Deg_90}},
        {EvRadians{-Deg_69}, AzRadians{-Deg_90}},
    });
    static constexpr auto AmbiMatrix1O = std::to_array<ChannelCoeffs>({
        {1.250000000e-01f,  1.250000000e-01f,  1.250000000e-01f,  1.250000000e-01f},
        {1.250000000e-01f,  1.250000000e-01f,  1.250000000e-01f, -1.250000000e-01f},
        {1.250000000e-01f, -1.250000000e-01f,  1.250000000e-01f,  1.250000000e-01f},
        {1.250000000e-01f, -1.250000000e-01f,  1.250000000e-01f, -1.250000000e-01f},
        {1.250000000e-01f,  1.250000000e-01f, -1.250000000e-01f,  1.250000000e-01f},
        {1.250000000e-01f,  1.250000000e-01f, -1.250000000e-01f, -1.250000000e-01f},
        {1.250000000e-01f, -1.250000000e-01f, -1.250000000e-01f,  1.250000000e-01f},
        {1.250000000e-01f, -1.250000000e-01f, -1.250000000e-01f, -1.250000000e-01f},
    });
    static constexpr auto AmbiMatrix2O = std::to_array<ChannelCoeffs>({
        {8.333333333e-02f,  0.000000000e+00f, -7.588274978e-02f,  1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f, -1.591525047e-02f, -1.443375673e-01f,  1.167715449e-01f},
        {8.333333333e-02f, -1.227808683e-01f,  0.000000000e+00f,  7.588274978e-02f, -1.443375673e-01f,  0.000000000e+00f, -9.316949906e-02f,  0.000000000e+00f, -7.216878365e-02f},
        {8.333333333e-02f, -7.588274978e-02f,  1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f, -1.443375673e-01f,  1.090847495e-01f,  0.000000000e+00f, -4.460276122e-02f},
        {8.333333333e-02f,  0.000000000e+00f,  7.588274978e-02f,  1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f, -1.591525047e-02f,  1.443375673e-01f,  1.167715449e-01f},
        {8.333333333e-02f, -1.227808683e-01f,  0.000000000e+00f, -7.588274978e-02f,  1.443375673e-01f,  0.000000000e+00f, -9.316949906e-02f,  0.000000000e+00f, -7.216878365e-02f},
        {8.333333333e-02f,  7.588274978e-02f, -1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f, -1.443375673e-01f,  1.090847495e-01f,  0.000000000e+00f, -4.460276122e-02f},
        {8.333333333e-02f,  0.000000000e+00f, -7.588274978e-02f, -1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f, -1.591525047e-02f,  1.443375673e-01f,  1.167715449e-01f},
        {8.333333333e-02f,  1.227808683e-01f,  0.000000000e+00f, -7.588274978e-02f, -1.443375673e-01f,  0.000000000e+00f, -9.316949906e-02f,  0.000000000e+00f, -7.216878365e-02f},
        {8.333333333e-02f,  7.588274978e-02f,  1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f,  1.443375673e-01f,  1.090847495e-01f,  0.000000000e+00f, -4.460276122e-02f},
        {8.333333333e-02f,  0.000000000e+00f,  7.588274978e-02f, -1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f, -1.591525047e-02f, -1.443375673e-01f,  1.167715449e-01f},
        {8.333333333e-02f,  1.227808683e-01f,  0.000000000e+00f,  7.588274978e-02f,  1.443375673e-01f,  0.000000000e+00f, -9.316949906e-02f,  0.000000000e+00f, -7.216878365e-02f},
        {8.333333333e-02f, -7.588274978e-02f, -1.227808683e-01f,  0.000000000e+00f,  0.000000000e+00f,  1.443375673e-01f,  1.090847495e-01f,  0.000000000e+00f, -4.460276122e-02f},
    });
    static constexpr auto AmbiMatrix3O = std::to_array<ChannelCoeffs>({
        {5.000000000e-02f,  3.090169944e-02f,  8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f,  6.454972244e-02f,  9.045084972e-02f,  0.000000000e+00f, -1.232790000e-02f, -1.256118221e-01f,  0.000000000e+00f,  1.126112056e-01f,  7.944389175e-02f,  0.000000000e+00f,  2.421151497e-02f,  0.000000000e+00f},
        {5.000000000e-02f, -3.090169944e-02f,  8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f, -6.454972244e-02f,  9.045084972e-02f,  0.000000000e+00f, -1.232790000e-02f,  1.256118221e-01f,  0.000000000e+00f, -1.126112056e-01f,  7.944389175e-02f,  0.000000000e+00f,  2.421151497e-02f,  0.000000000e+00f},
        {5.000000000e-02f,  3.090169944e-02f, -8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f, -6.454972244e-02f,  9.045084972e-02f,  0.000000000e+00f, -1.232790000e-02f, -1.256118221e-01f,  0.000000000e+00f,  1.126112056e-01f, -7.944389175e-02f,  0.000000000e+00f, -2.421151497e-02f,  0.000000000e+00f},
        {5.000000000e-02f, -3.090169944e-02f, -8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f,  6.454972244e-02f,  9.045084972e-02f,  0.000000000e+00f, -1.232790000e-02f,  1.256118221e-01f,  0.000000000e+00f, -1.126112056e-01f, -7.944389175e-02f,  0.000000000e+00f, -2.421151497e-02f,  0.000000000e+00f},
        {5.000000000e-02f,  8.090169944e-02f,  0.000000000e+00f,  3.090169944e-02f,  6.454972244e-02f,  0.000000000e+00f, -5.590169944e-02f,  0.000000000e+00f, -7.216878365e-02f, -7.763237543e-02f,  0.000000000e+00f, -2.950836627e-02f,  0.000000000e+00f, -1.497759251e-01f,  0.000000000e+00f, -7.763237543e-02f},
        {5.000000000e-02f,  8.090169944e-02f,  0.000000000e+00f, -3.090169944e-02f, -6.454972244e-02f,  0.000000000e+00f, -5.590169944e-02f,  0.000000000e+00f, -7.216878365e-02f, -7.763237543e-02f,  0.000000000e+00f, -2.950836627e-02f,  0.000000000e+00f,  1.497759251e-01f,  0.000000000e+00f,  7.763237543e-02f},
        {5.000000000e-02f, -8.090169944e-02f,  0.000000000e+00f,  3.090169944e-02f, -6.454972244e-02f,  0.000000000e+00f, -5.590169944e-02f,  0.000000000e+00f, -7.216878365e-02f,  7.763237543e-02f,  0.000000000e+00f,  2.950836627e-02f,  0.000000000e+00f, -1.497759251e-01f,  0.000000000e+00f, -7.763237543e-02f},
        {5.000000000e-02f, -8.090169944e-02f,  0.000000000e+00f, -3.090169944e-02f,  6.454972244e-02f,  0.000000000e+00f, -5.590169944e-02f,  0.000000000e+00f, -7.216878365e-02f,  7.763237543e-02f,  0.000000000e+00f,  2.950836627e-02f,  0.000000000e+00f,  1.497759251e-01f,  0.000000000e+00f,  7.763237543e-02f},
        {5.000000000e-02f,  0.000000000e+00f,  3.090169944e-02f,  8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f, -3.454915028e-02f,  6.454972244e-02f,  8.449668365e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  3.034486645e-02f, -6.779013272e-02f,  1.659481923e-01f,  4.797944664e-02f},
        {5.000000000e-02f,  0.000000000e+00f,  3.090169944e-02f, -8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f, -3.454915028e-02f, -6.454972244e-02f,  8.449668365e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  3.034486645e-02f,  6.779013272e-02f,  1.659481923e-01f, -4.797944664e-02f},
        {5.000000000e-02f,  0.000000000e+00f, -3.090169944e-02f,  8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f, -3.454915028e-02f, -6.454972244e-02f,  8.449668365e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.034486645e-02f, -6.779013272e-02f, -1.659481923e-01f,  4.797944664e-02f},
        {5.000000000e-02f,  0.000000000e+00f, -3.090169944e-02f, -8.090169944e-02f,  0.000000000e+00f,  0.000000000e+00f, -3.454915028e-02f,  6.454972244e-02f,  8.449668365e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.034486645e-02f,  6.779013272e-02f, -1.659481923e-01f, -4.797944664e-02f},
        {5.000000000e-02f,  5.000000000e-02f,  5.000000000e-02f,  5.000000000e-02f,  6.454972244e-02f,  6.454972244e-02f,  0.000000000e+00f,  6.454972244e-02f,  0.000000000e+00f,  1.016220987e-01f,  6.338656910e-02f, -1.092600649e-02f, -7.364853795e-02f,  1.011266756e-01f, -7.086833869e-02f, -1.482646439e-02f},
        {5.000000000e-02f,  5.000000000e-02f,  5.000000000e-02f, -5.000000000e-02f, -6.454972244e-02f,  6.454972244e-02f,  0.000000000e+00f, -6.454972244e-02f,  0.000000000e+00f,  1.016220987e-01f, -6.338656910e-02f, -1.092600649e-02f, -7.364853795e-02f, -1.011266756e-01f, -7.086833869e-02f,  1.482646439e-02f},
        {5.000000000e-02f, -5.000000000e-02f,  5.000000000e-02f,  5.000000000e-02f, -6.454972244e-02f, -6.454972244e-02f,  0.000000000e+00f,  6.454972244e-02f,  0.000000000e+00f, -1.016220987e-01f, -6.338656910e-02f,  1.092600649e-02f, -7.364853795e-02f,  1.011266756e-01f, -7.086833869e-02f, -1.482646439e-02f},
        {5.000000000e-02f, -5.000000000e-02f,  5.000000000e-02f, -5.000000000e-02f,  6.454972244e-02f, -6.454972244e-02f,  0.000000000e+00f, -6.454972244e-02f,  0.000000000e+00f, -1.016220987e-01f,  6.338656910e-02f,  1.092600649e-02f, -7.364853795e-02f, -1.011266756e-01f, -7.086833869e-02f,  1.482646439e-02f},
        {5.000000000e-02f,  5.000000000e-02f, -5.000000000e-02f,  5.000000000e-02f,  6.454972244e-02f, -6.454972244e-02f,  0.000000000e+00f, -6.454972244e-02f,  0.000000000e+00f,  1.016220987e-01f, -6.338656910e-02f, -1.092600649e-02f,  7.364853795e-02f,  1.011266756e-01f,  7.086833869e-02f, -1.482646439e-02f},
        {5.000000000e-02f,  5.000000000e-02f, -5.000000000e-02f, -5.000000000e-02f, -6.454972244e-02f, -6.454972244e-02f,  0.000000000e+00f,  6.454972244e-02f,  0.000000000e+00f,  1.016220987e-01f,  6.338656910e-02f, -1.092600649e-02f,  7.364853795e-02f, -1.011266756e-01f,  7.086833869e-02f,  1.482646439e-02f},
        {5.000000000e-02f, -5.000000000e-02f, -5.000000000e-02f,  5.000000000e-02f, -6.454972244e-02f,  6.454972244e-02f,  0.000000000e+00f, -6.454972244e-02f,  0.000000000e+00f, -1.016220987e-01f,  6.338656910e-02f,  1.092600649e-02f,  7.364853795e-02f,  1.011266756e-01f,  7.086833869e-02f, -1.482646439e-02f},
        {5.000000000e-02f, -5.000000000e-02f, -5.000000000e-02f, -5.000000000e-02f,  6.454972244e-02f,  6.454972244e-02f,  0.000000000e+00f,  6.454972244e-02f,  0.000000000e+00f, -1.016220987e-01f, -6.338656910e-02f,  1.092600649e-02f,  7.364853795e-02f, -1.011266756e-01f,  7.086833869e-02f,  1.482646439e-02f},
    });
    static constexpr auto AmbiMatrix4O = std::to_array<ChannelCoeffs>({
        {3.125000000e-02f, -1.931356215e-02f,  5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f, -4.149625014e-02f,  5.814697482e-02f,  0.000000000e+00f, -7.925078574e-03f,  1.522452112e-03f,  0.000000000e+00f, -6.187332918e-02f,  5.384041069e-02f,  0.000000000e+00f, -2.013501509e-02f,  0.000000000e+00f,  0.000000000e+00f,  8.560063208e-03f,  0.000000000e+00f, -7.899684062e-02f,  4.188014710e-02f,  0.000000000e+00f, -3.506295521e-02f,  0.000000000e+00f,  1.155996975e-03f},
        {3.125000000e-02f,  1.931356215e-02f,  5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f,  4.149625014e-02f,  5.814697482e-02f,  0.000000000e+00f, -7.925078574e-03f, -1.522452112e-03f,  0.000000000e+00f,  6.187332918e-02f,  5.384041069e-02f,  0.000000000e+00f, -2.013501509e-02f,  0.000000000e+00f,  0.000000000e+00f, -8.560063208e-03f,  0.000000000e+00f,  7.899684062e-02f,  4.188014710e-02f,  0.000000000e+00f, -3.506295521e-02f,  0.000000000e+00f,  1.155996975e-03f},
        {3.125000000e-02f,  0.000000000e+00f,  4.604282561e-02f,  2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f,  3.895883912e-02f,  5.154913118e-02f,  1.592955758e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  2.095745091e-02f,  6.719846732e-02f,  3.629936978e-02f,  9.158741881e-03f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -4.263013518e-03f,  6.519422195e-02f,  5.608172276e-02f,  2.308412203e-02f,  5.044065618e-03f},
        {3.125000000e-02f,  0.000000000e+00f,  4.604282561e-02f, -2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f,  3.895883912e-02f, -5.154913118e-02f,  1.592955758e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  2.095745091e-02f, -6.719846732e-02f,  3.629936978e-02f, -9.158741881e-03f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -4.263013518e-03f, -6.519422195e-02f,  5.608172276e-02f, -2.308412203e-02f,  5.044065618e-03f},
        {3.125000000e-02f, -3.125000000e-02f,  3.125000000e-02f,  3.125000000e-02f, -4.149625014e-02f, -4.149625014e-02f,  0.000000000e+00f,  4.149625014e-02f,  0.000000000e+00f, -2.493065047e-02f, -6.338656910e-02f, -2.043172564e-02f, -3.222123536e-02f,  1.903106711e-02f,  8.858542336e-04f, -2.601559590e-02f,  0.000000000e+00f, -4.482107285e-02f, -4.791574237e-02f,  1.694077318e-02f, -3.750000000e-02f, -1.694077318e-02f,  0.000000000e+00f, -4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f, -3.125000000e-02f,  3.125000000e-02f, -3.125000000e-02f,  4.149625014e-02f, -4.149625014e-02f,  0.000000000e+00f, -4.149625014e-02f,  0.000000000e+00f, -2.493065047e-02f,  6.338656910e-02f, -2.043172564e-02f, -3.222123536e-02f, -1.903106711e-02f,  8.858542336e-04f,  2.601559590e-02f,  0.000000000e+00f, -4.482107285e-02f,  4.791574237e-02f,  1.694077318e-02f, -3.750000000e-02f,  1.694077318e-02f,  0.000000000e+00f,  4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f,  3.125000000e-02f,  3.125000000e-02f,  3.125000000e-02f,  4.149625014e-02f,  4.149625014e-02f,  0.000000000e+00f,  4.149625014e-02f,  0.000000000e+00f,  2.493065047e-02f,  6.338656910e-02f,  2.043172564e-02f, -3.222123536e-02f,  1.903106711e-02f,  8.858542336e-04f, -2.601559590e-02f,  0.000000000e+00f,  4.482107285e-02f,  4.791574237e-02f, -1.694077318e-02f, -3.750000000e-02f, -1.694077318e-02f,  0.000000000e+00f, -4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f,  3.125000000e-02f,  3.125000000e-02f, -3.125000000e-02f, -4.149625014e-02f,  4.149625014e-02f,  0.000000000e+00f, -4.149625014e-02f,  0.000000000e+00f,  2.493065047e-02f, -6.338656910e-02f,  2.043172564e-02f, -3.222123536e-02f, -1.903106711e-02f,  8.858542336e-04f,  2.601559590e-02f,  0.000000000e+00f,  4.482107285e-02f, -4.791574237e-02f, -1.694077318e-02f, -3.750000000e-02f,  1.694077318e-02f,  0.000000000e+00f,  4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f, -4.604282561e-02f,  2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f, -5.154913118e-02f, -5.684018025e-03f,  0.000000000e+00f, -4.170412317e-02f,  3.879705320e-02f,  0.000000000e+00f, -1.586340627e-02f, -3.390986790e-02f,  0.000000000e+00f, -5.873361407e-02f,  0.000000000e+00f,  0.000000000e+00f,  6.043501607e-02f,  0.000000000e+00f,  3.362695493e-02f, -2.921912934e-02f,  0.000000000e+00f, -3.376029419e-02f,  0.000000000e+00f,  3.457254007e-02f},
        {3.125000000e-02f,  4.604282561e-02f,  2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f,  5.154913118e-02f, -5.684018025e-03f,  0.000000000e+00f, -4.170412317e-02f, -3.879705320e-02f,  0.000000000e+00f,  1.586340627e-02f, -3.390986790e-02f,  0.000000000e+00f, -5.873361407e-02f,  0.000000000e+00f,  0.000000000e+00f, -6.043501607e-02f,  0.000000000e+00f, -3.362695493e-02f, -2.921912934e-02f,  0.000000000e+00f, -3.376029419e-02f,  0.000000000e+00f,  3.457254007e-02f},
        {3.125000000e-02f,  0.000000000e+00f,  1.931356215e-02f,  5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f, -2.221016804e-02f,  4.149625014e-02f,  5.431929663e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.668591722e-02f, -1.705225633e-02f,  4.984746936e-02f,  5.489471022e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.040861381e-03f, -5.358568085e-02f, -5.115616222e-03f,  5.867154607e-02f,  5.430725099e-02f},
        {3.125000000e-02f,  0.000000000e+00f,  1.931356215e-02f, -5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f, -2.221016804e-02f, -4.149625014e-02f,  5.431929663e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.668591722e-02f,  1.705225633e-02f,  4.984746936e-02f, -5.489471022e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.040861381e-03f,  5.358568085e-02f, -5.115616222e-03f, -5.867154607e-02f,  5.430725099e-02f},
        {3.125000000e-02f, -2.845603117e-02f,  0.000000000e+00f,  4.604282561e-02f, -5.154913118e-02f,  0.000000000e+00f, -3.327482109e-02f,  0.000000000e+00f,  2.577456559e-02f, -6.277495073e-02f,  0.000000000e+00f,  2.566753052e-02f,  0.000000000e+00f, -4.153093679e-02f,  0.000000000e+00f, -5.660413777e-03f, -5.282214092e-02f,  0.000000000e+00f,  4.464285714e-02f,  0.000000000e+00f,  3.348214286e-02f,  0.000000000e+00f, -2.232142857e-02f,  0.000000000e+00f, -3.961660569e-02f},
        {3.125000000e-02f, -2.845603117e-02f,  0.000000000e+00f, -4.604282561e-02f,  5.154913118e-02f,  0.000000000e+00f, -3.327482109e-02f,  0.000000000e+00f,  2.577456559e-02f, -6.277495073e-02f,  0.000000000e+00f,  2.566753052e-02f,  0.000000000e+00f,  4.153093679e-02f,  0.000000000e+00f,  5.660413777e-03f,  5.282214092e-02f,  0.000000000e+00f, -4.464285714e-02f,  0.000000000e+00f,  3.348214286e-02f,  0.000000000e+00f, -2.232142857e-02f,  0.000000000e+00f, -3.961660569e-02f},
        {3.125000000e-02f,  2.845603117e-02f,  0.000000000e+00f,  4.604282561e-02f,  5.154913118e-02f,  0.000000000e+00f, -3.327482109e-02f,  0.000000000e+00f,  2.577456559e-02f,  6.277495073e-02f,  0.000000000e+00f, -2.566753052e-02f,  0.000000000e+00f, -4.153093679e-02f,  0.000000000e+00f, -5.660413777e-03f,  5.282214092e-02f,  0.000000000e+00f, -4.464285714e-02f,  0.000000000e+00f,  3.348214286e-02f,  0.000000000e+00f, -2.232142857e-02f,  0.000000000e+00f, -3.961660569e-02f},
        {3.125000000e-02f,  2.845603117e-02f,  0.000000000e+00f, -4.604282561e-02f, -5.154913118e-02f,  0.000000000e+00f, -3.327482109e-02f,  0.000000000e+00f,  2.577456559e-02f,  6.277495073e-02f,  0.000000000e+00f, -2.566753052e-02f,  0.000000000e+00f,  4.153093679e-02f,  0.000000000e+00f,  5.660413777e-03f, -5.282214092e-02f,  0.000000000e+00f,  4.464285714e-02f,  0.000000000e+00f,  3.348214286e-02f,  0.000000000e+00f, -2.232142857e-02f,  0.000000000e+00f, -3.961660569e-02f},
        {3.125000000e-02f, -5.056356215e-02f,  0.000000000e+00f,  1.931356215e-02f, -4.149625014e-02f,  0.000000000e+00f, -3.593680678e-02f,  0.000000000e+00f, -4.639421806e-02f,  3.023445375e-02f,  0.000000000e+00f,  4.888851054e-02f,  0.000000000e+00f, -1.694244021e-02f,  0.000000000e+00f, -5.952798034e-02f,  7.086833869e-02f,  0.000000000e+00f,  3.593680678e-02f,  0.000000000e+00f,  3.616071429e-02f,  0.000000000e+00f,  4.017857143e-02f,  0.000000000e+00f,  7.923321138e-03f},
        {3.125000000e-02f,  5.056356215e-02f,  0.000000000e+00f,  1.931356215e-02f,  4.149625014e-02f,  0.000000000e+00f, -3.593680678e-02f,  0.000000000e+00f, -4.639421806e-02f, -3.023445375e-02f,  0.000000000e+00f, -4.888851054e-02f,  0.000000000e+00f, -1.694244021e-02f,  0.000000000e+00f, -5.952798034e-02f, -7.086833869e-02f,  0.000000000e+00f, -3.593680678e-02f,  0.000000000e+00f,  3.616071429e-02f,  0.000000000e+00f,  4.017857143e-02f,  0.000000000e+00f,  7.923321138e-03f},
        {3.125000000e-02f, -5.056356215e-02f,  0.000000000e+00f, -1.931356215e-02f,  4.149625014e-02f,  0.000000000e+00f, -3.593680678e-02f,  0.000000000e+00f, -4.639421806e-02f,  3.023445375e-02f,  0.000000000e+00f,  4.888851054e-02f,  0.000000000e+00f,  1.694244021e-02f,  0.000000000e+00f,  5.952798034e-02f, -7.086833869e-02f,  0.000000000e+00f, -3.593680678e-02f,  0.000000000e+00f,  3.616071429e-02f,  0.000000000e+00f,  4.017857143e-02f,  0.000000000e+00f,  7.923321138e-03f},
        {3.125000000e-02f,  5.056356215e-02f,  0.000000000e+00f, -1.931356215e-02f, -4.149625014e-02f,  0.000000000e+00f, -3.593680678e-02f,  0.000000000e+00f, -4.639421806e-02f, -3.023445375e-02f,  0.000000000e+00f, -4.888851054e-02f,  0.000000000e+00f,  1.694244021e-02f,  0.000000000e+00f,  5.952798034e-02f,  7.086833869e-02f,  0.000000000e+00f,  3.593680678e-02f,  0.000000000e+00f,  3.616071429e-02f,  0.000000000e+00f,  4.017857143e-02f,  0.000000000e+00f,  7.923321138e-03f},
        {3.125000000e-02f,  0.000000000e+00f, -1.931356215e-02f,  5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f, -2.221016804e-02f, -4.149625014e-02f,  5.431929663e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  3.668591722e-02f, -1.705225633e-02f, -4.984746936e-02f,  5.489471022e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.040861381e-03f,  5.358568085e-02f, -5.115616222e-03f, -5.867154607e-02f,  5.430725099e-02f},
        {3.125000000e-02f,  0.000000000e+00f, -1.931356215e-02f, -5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f, -2.221016804e-02f,  4.149625014e-02f,  5.431929663e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  3.668591722e-02f,  1.705225633e-02f, -4.984746936e-02f, -5.489471022e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -3.040861381e-03f, -5.358568085e-02f, -5.115616222e-03f,  5.867154607e-02f,  5.430725099e-02f},
        {3.125000000e-02f, -4.604282561e-02f, -2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f,  5.154913118e-02f, -5.684018025e-03f,  0.000000000e+00f, -4.170412317e-02f,  3.879705320e-02f,  0.000000000e+00f, -1.586340627e-02f,  3.390986790e-02f,  0.000000000e+00f,  5.873361407e-02f,  0.000000000e+00f,  0.000000000e+00f, -6.043501607e-02f,  0.000000000e+00f, -3.362695493e-02f, -2.921912934e-02f,  0.000000000e+00f, -3.376029419e-02f,  0.000000000e+00f,  3.457254007e-02f},
        {3.125000000e-02f,  4.604282561e-02f, -2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f, -5.154913118e-02f, -5.684018025e-03f,  0.000000000e+00f, -4.170412317e-02f, -3.879705320e-02f,  0.000000000e+00f,  1.586340627e-02f,  3.390986790e-02f,  0.000000000e+00f,  5.873361407e-02f,  0.000000000e+00f,  0.000000000e+00f,  6.043501607e-02f,  0.000000000e+00f,  3.362695493e-02f, -2.921912934e-02f,  0.000000000e+00f, -3.376029419e-02f,  0.000000000e+00f,  3.457254007e-02f},
        {3.125000000e-02f, -3.125000000e-02f, -3.125000000e-02f,  3.125000000e-02f, -4.149625014e-02f,  4.149625014e-02f,  0.000000000e+00f, -4.149625014e-02f,  0.000000000e+00f, -2.493065047e-02f,  6.338656910e-02f, -2.043172564e-02f,  3.222123536e-02f,  1.903106711e-02f, -8.858542336e-04f, -2.601559590e-02f,  0.000000000e+00f,  4.482107285e-02f, -4.791574237e-02f, -1.694077318e-02f, -3.750000000e-02f,  1.694077318e-02f,  0.000000000e+00f,  4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f, -3.125000000e-02f, -3.125000000e-02f, -3.125000000e-02f,  4.149625014e-02f,  4.149625014e-02f,  0.000000000e+00f,  4.149625014e-02f,  0.000000000e+00f, -2.493065047e-02f, -6.338656910e-02f, -2.043172564e-02f,  3.222123536e-02f, -1.903106711e-02f, -8.858542336e-04f,  2.601559590e-02f,  0.000000000e+00f,  4.482107285e-02f,  4.791574237e-02f, -1.694077318e-02f, -3.750000000e-02f, -1.694077318e-02f,  0.000000000e+00f, -4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f,  3.125000000e-02f, -3.125000000e-02f,  3.125000000e-02f,  4.149625014e-02f, -4.149625014e-02f,  0.000000000e+00f, -4.149625014e-02f,  0.000000000e+00f,  2.493065047e-02f, -6.338656910e-02f,  2.043172564e-02f,  3.222123536e-02f,  1.903106711e-02f, -8.858542336e-04f, -2.601559590e-02f,  0.000000000e+00f, -4.482107285e-02f,  4.791574237e-02f,  1.694077318e-02f, -3.750000000e-02f,  1.694077318e-02f,  0.000000000e+00f,  4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f,  3.125000000e-02f, -3.125000000e-02f, -3.125000000e-02f, -4.149625014e-02f, -4.149625014e-02f,  0.000000000e+00f,  4.149625014e-02f,  0.000000000e+00f,  2.493065047e-02f,  6.338656910e-02f,  2.043172564e-02f,  3.222123536e-02f, -1.903106711e-02f, -8.858542336e-04f,  2.601559590e-02f,  0.000000000e+00f, -4.482107285e-02f, -4.791574237e-02f,  1.694077318e-02f, -3.750000000e-02f, -1.694077318e-02f,  0.000000000e+00f, -4.482107285e-02f, -3.169328455e-02f},
        {3.125000000e-02f,  0.000000000e+00f, -4.604282561e-02f,  2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f,  3.895883912e-02f, -5.154913118e-02f,  1.592955758e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -2.095745091e-02f,  6.719846732e-02f, -3.629936978e-02f,  9.158741881e-03f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -4.263013518e-03f, -6.519422195e-02f,  5.608172276e-02f, -2.308412203e-02f,  5.044065618e-03f},
        {3.125000000e-02f,  0.000000000e+00f, -4.604282561e-02f, -2.845603117e-02f,  0.000000000e+00f,  0.000000000e+00f,  3.895883912e-02f,  5.154913118e-02f,  1.592955758e-02f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -2.095745091e-02f, -6.719846732e-02f, -3.629936978e-02f, -9.158741881e-03f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -4.263013518e-03f,  6.519422195e-02f,  5.608172276e-02f,  2.308412203e-02f,  5.044065618e-03f},
        {3.125000000e-02f, -1.931356215e-02f, -5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f,  4.149625014e-02f,  5.814697482e-02f,  0.000000000e+00f, -7.925078574e-03f,  1.522452112e-03f,  0.000000000e+00f, -6.187332918e-02f, -5.384041069e-02f,  0.000000000e+00f,  2.013501509e-02f,  0.000000000e+00f,  0.000000000e+00f, -8.560063208e-03f,  0.000000000e+00f,  7.899684062e-02f,  4.188014710e-02f,  0.000000000e+00f, -3.506295521e-02f,  0.000000000e+00f,  1.155996975e-03f},
        {3.125000000e-02f,  1.931356215e-02f, -5.056356215e-02f,  0.000000000e+00f,  0.000000000e+00f, -4.149625014e-02f,  5.814697482e-02f,  0.000000000e+00f, -7.925078574e-03f, -1.522452112e-03f,  0.000000000e+00f,  6.187332918e-02f, -5.384041069e-02f,  0.000000000e+00f,  2.013501509e-02f,  0.000000000e+00f,  0.000000000e+00f,  8.560063208e-03f,  0.000000000e+00f, -7.899684062e-02f,  4.188014710e-02f,  0.000000000e+00f, -3.506295521e-02f,  0.000000000e+00f,  1.155996975e-03f},
    });
    static auto constexpr AmbiOrderHFGain1O = std::array{
        /*ENRGY*/ 2.000000000e+00f, 1.154700538e+00f, 1.000000000e+00f, 1.000000000e+00f, 1.000000000e+00f
    };
    static auto constexpr AmbiOrderHFGain2O = std::array{
        /*ENRGY*/ 1.825741858e+00f, 1.414213562e+00f, 7.302967433e-01f, 1.000000000e+00f, 1.000000000e+00f
        /*AMP   1.000000000e+00f, 7.745966692e-01f, 4.000000000e-01f, 1.000000000e+00f, 1.000000000e+00f*/
        /*RMS   9.128709292e-01f, 7.071067812e-01f, 3.651483717e-01f, 1.000000000e+00f, 1.000000000e+00f*/
    };
    static auto constexpr AmbiOrderHFGain3O = std::array{
        /*ENRGY 1.865086714e+00f, 1.606093894e+00f, 1.142055301e+00f, 5.683795528e-01f, 1.000000000e+00f*/
        /*AMP*/ 1.000000000e+00f, 8.611363116e-01f, 6.123336207e-01f, 3.047469850e-01f, 1.000000000e+00f
        /*RMS   8.340921354e-01f, 7.182670250e-01f, 5.107426573e-01f, 2.541870634e-01f, 1.000000000e+00f*/
    };
    static auto constexpr AmbiOrderHFGain4O = std::array{
        /*ENRGY 1.947005434e+00f, 1.764337084e+00f, 1.424707344e+00f, 9.755104127e-01f, 4.784482742e-01f*/
        /*AMP*/ 1.000000000e+00f, 9.061798459e-01f, 7.317428698e-01f, 5.010311710e-01f, 2.457354591e-01f
        /*RMS   7.696214736e-01f, 6.974154684e-01f, 5.631650257e-01f, 3.856043482e-01f, 1.891232861e-01f*/
    };

    static_assert(AmbiPoints1O.size() == AmbiMatrix1O.size(), "First-Order Ambisonic HRTF mismatch");
    static_assert(AmbiPoints2O.size() == AmbiMatrix2O.size(), "Second-Order Ambisonic HRTF mismatch");
    static_assert(AmbiPoints3O.size() == AmbiMatrix3O.size(), "Third-Order Ambisonic HRTF mismatch");
    static_assert(AmbiPoints4O.size() == AmbiMatrix4O.size(), "Fourth-Order Ambisonic HRTF mismatch");

    /* A 700hz crossover frequency provides tighter sound imaging at the sweet
     * spot with ambisonic decoding, as the distance between the ears is closer
     * to half this frequency wavelength, which is the optimal point where the
     * response should change between optimizing phase vs volume. Normally this
     * tighter imaging is at the cost of a smaller sweet spot, but since the
     * listener is fixed in the center of the HRTF responses for the decoder,
     * we don't have to worry about ever being out of the sweet spot.
     *
     * A better option here may be to have the head radius as part of the HRTF
     * data set and calculate the optimal crossover frequency from that.
     */
    device.mXOverFreq = 700.0f;

    /* Don't bother with HOA when using full HRTF rendering. Nothing needs it,
     * and it eases the CPU/memory load.
     */
    device.mRenderMode = RenderMode::Hrtf;
    auto ambi_order = std::uint8_t{1};
    if(auto modeopt = device.configValue<std::string>({}, "hrtf-mode"))
    {
        struct HrtfModeEntry {
            std::string_view name;
            RenderMode mode;
            std::uint8_t order;
        };
        auto constexpr hrtf_modes = std::to_array<HrtfModeEntry>({
            {.name="full"sv, .mode=RenderMode::Hrtf, .order=1},
            {.name="ambi1"sv, .mode=RenderMode::Normal, .order=1},
            {.name="ambi2"sv, .mode=RenderMode::Normal, .order=2},
            {.name="ambi3"sv, .mode=RenderMode::Normal, .order=3},
            {.name="ambi4"sv, .mode=RenderMode::Normal, .order=4},
        });

        auto mode = std::string_view{*modeopt};
        if(al::ci_equal(mode, "basic"sv))
        {
            ERR(R"(HRTF mode "{}" deprecated, substituting "{}")", *modeopt, "ambi2");
            mode = "ambi2";
        }

        auto iter = std::ranges::find_if(hrtf_modes, [mode](const HrtfModeEntry &entry) -> bool
        { return al::ci_equal(mode, entry.name); });
        if(iter == hrtf_modes.end())
            ERR("Unexpected hrtf-mode: {}", *modeopt);
        else
        {
            device.mRenderMode = iter->mode;
            ambi_order = iter->order;
        }
    }
    TRACE("{}{} order {}HRTF rendering enabled, using \"{}\"", ambi_order,
        GetCounterSuffix(ambi_order), (device.mRenderMode == RenderMode::Hrtf) ? "+ Full " : "",
        device.mHrtfName);

    auto perHrirMin = false;
    auto AmbiPoints = std::span{AmbiPoints1O}.subspan(0);
    auto AmbiMatrix = std::span{AmbiMatrix1O}.subspan(0);
    auto AmbiOrderHFGain = std::span{AmbiOrderHFGain1O};
    if(ambi_order >= 4)
    {
        perHrirMin = true;
        AmbiPoints = AmbiPoints4O;
        AmbiMatrix = AmbiMatrix4O;
        AmbiOrderHFGain = AmbiOrderHFGain4O;
    }
    else if(ambi_order == 3)
    {
        perHrirMin = true;
        AmbiPoints = AmbiPoints3O;
        AmbiMatrix = AmbiMatrix3O;
        AmbiOrderHFGain = AmbiOrderHFGain3O;
    }
    else if(ambi_order == 2)
    {
        AmbiPoints = AmbiPoints2O;
        AmbiMatrix = AmbiMatrix2O;
        AmbiOrderHFGain = AmbiOrderHFGain2O;
    }
    device.mAmbiOrder = ambi_order;
    device.m2DMixing = false;

    const auto count = AmbiChannelsFromOrder(ambi_order);
    std::ranges::transform(AmbiIndex::FromACN|std::views::take(count), device.Dry.AmbiMap.begin(),
        [](std::uint8_t const index) noexcept { return BFChannelConfig{1.0f, index}; });
    AllocChannels(device, count, device.channelsFromFmt());

    auto const *const Hrtf = device.mHrtf.get();
    auto hrtfstate = DirectHrtfState::Create(count);
    hrtfstate->build(Hrtf, device.mIrSize, perHrirMin, AmbiPoints, AmbiMatrix, device.mXOverFreq,
        AmbiOrderHFGain);

    InitNearFieldCtrl(device, Hrtf->mFields[0].distance, ambi_order, Periphonic);
    return hrtfstate;
}

void InitUhjPanning(al::Device& device)
{
    /* UHJ is always 2D first-order. */
    static constexpr auto count = Ambi2DChannelsFromOrder(1);

    device.mAmbiOrder = 1;
    device.m2DMixing = true;

    std::ranges::transform(AmbiIndex::FromFuMa2D | std::views::take(count),
        device.Dry.AmbiMap.begin(), [](std::uint8_t const acn) noexcept -> BFChannelConfig
    { return BFChannelConfig{1.0f/AmbiScale::FromN3D[acn], acn}; });
    AllocChannels(device, count, device.channelsFromFmt());

    /* TODO: Should this default to something else? This is simply a regular
     * (first-order) B-Format mix which just happens to be UHJ-encoded. As I
     * understand it, a proper first-order B-Format signal essentially has an
     * infinite control distance, which we can't really do. However, from what
     * I've read, 2 meters or so should be sufficient as the near-field effect
     * becomes inconsequential beyond that.
     */
    const auto spkr_dist = ConfigValueF32({}, "uhj"sv, "distance-ref"sv).value_or(2.0f);
    InitNearFieldCtrl(device, spkr_dist, device.mAmbiOrder, Pantaphonic);
}

void InitTsmePanning(al::Device& device)
{
    /* TSME is always 3D first-order. */
    static constexpr auto count = AmbiChannelsFromOrder(1);

    device.mAmbiOrder = 1;
    device.m2DMixing = false;

    std::ranges::transform(AmbiIndex::FromACN | std::views::take(count),
        device.Dry.AmbiMap.begin(), [](std::uint8_t const acn) noexcept -> BFChannelConfig
    { return BFChannelConfig{1.0f/AmbiScale::FromN3D[acn], acn}; });
    AllocChannels(device, count, device.channelsFromFmt());
}

auto LoadAmbDecConfig(std::string_view const config, al::Device& device,
    std::unique_ptr<DecoderConfig<DualBand, MaxOutputChannels>> &decoder_store,
    DecoderView &decoder, std::span<float, MaxOutputChannels> const speakerdists) -> bool
{
    auto conf = AmbDecConf{};
    if(auto status = conf.load(config); !status)
    {
        ERR("Failed to load layout file {}", config);
        ERR("  {}", status.error());
        return false;
    }
    if(conf.Speakers.size() > MaxOutputChannels)
    {
        ERR("Unsupported decoder speaker count {} (max {})", conf.Speakers.size(),
            MaxOutputChannels);
        return false;
    }
    if(conf.ChanMask > Ambi4OrderMask)
    {
        ERR("Unsupported decoder channel mask {:#x} (max {:#x})", conf.ChanMask, Ambi4OrderMask);
        return false;
    }
    if(conf.ChanMask > Ambi3OrderMask && conf.CoeffScale == AmbDecScale::FuMa)
    {
        ERR("FuMa decoder scaling unsupported with channel mask {:#x} (max {:#x})", conf.ChanMask,
            Ambi3OrderMask);
        return false;
    }

    TRACE("Using {} decoder: \"{}\"", DevFmtChannelsString(device.FmtChans), conf.Description);
    device.mXOverFreq = std::clamp(conf.XOverFreq, 100.0f, 1000.0f);

    decoder_store = std::make_unique<DecoderConfig<DualBand,MaxOutputChannels>>();
    decoder = MakeDecoderView(device, &conf, *decoder_store);

    std::ranges::transform(conf.Speakers | std::views::take(decoder.mChannels.size()),
        speakerdists.begin(), &AmbDecConf::SpeakerConf::Distance);
    return true;
}

} // namespace

void aluInitRenderer(al::Device& device, int const hrtf_id,
    std::optional<StereoEncoding> const stereomode)
{
    /* Hold the HRTF the device last used, in case it's used again. */
    auto old_hrtf = std::move(device.mHrtf);
    device.mIrSize = 0;
    device.mHrtfName.clear();
    device.mXOverFreq = 400.0f;
    device.m2DMixing = false;
    device.mRenderMode = RenderMode::Normal;

    if(device.FmtChans != DevFmtChannels::Stereo)
    {
        old_hrtf = nullptr;
        if(stereomode && *stereomode == StereoEncoding::Hrtf)
            device.mHrtfStatus = ALC_HRTF_UNSUPPORTED_FORMAT_SOFT;

        auto layout = std::string_view{};
        switch(device.FmtChans)
        {
        case DevFmtChannels::Quad: layout = "quad"sv; break;
        case DevFmtChannels::X51: layout = "surround51"sv; break;
        case DevFmtChannels::X61: layout = "surround61"sv; break;
        case DevFmtChannels::X71: layout = "surround71"sv; break;
        case DevFmtChannels::X714: layout = "surround714"sv; break;
        case DevFmtChannels::X7144: layout = "surround7144"sv; break;
        case DevFmtChannels::X3D71: layout = "3d71"sv; break;
        /* Mono, Stereo, and Ambisonics output don't use custom decoders. */
        case DevFmtChannels::Mono:
        case DevFmtChannels::Stereo:
        case DevFmtChannels::Ambi3D:
            break;
        }

        auto decoder_store = std::unique_ptr<DecoderConfig<DualBand,MaxOutputChannels>>{};
        auto decoder = DecoderView{};
        auto speakerdists = std::array<float, MaxOutputChannels>{};
        auto usingCustom = false;
        if(!layout.empty())
        {
            auto decopt = device.configValue<std::string>("decoder", layout);
            if(!decopt && layout == "3d71"sv)
                decopt = device.configValue<std::string>("decoder", "surround3d71");
            if(decopt)
                usingCustom = LoadAmbDecConfig(*decopt, device, decoder_store, decoder,
                    speakerdists);
        }
        if(!usingCustom && device.FmtChans != DevFmtChannels::Ambi3D)
            TRACE("Using built-in {} decoder", DevFmtChannelsString(device.FmtChans));

        /* Enable the stablizer only for formats that have front-left, front-
         * right, and front-center outputs.
         */
        auto const stablize = device.RealOut.IndexFor(Channel::FrontCenter) != InvalidChannelIndex
            && device.RealOut.IndexFor(Channel::FrontLeft) != InvalidChannelIndex
            && device.RealOut.IndexFor(Channel::FrontRight) != InvalidChannelIndex
            && device.configValue<bool>({}, "front-stablizer").value_or(false);
        auto const hqdec = device.configValue<bool>("decoder", "hq-mode").value_or(true);
        auto postproc = InitPanning(device, hqdec, stablize, decoder);
        if(decoder)
        {
            auto dist_scale = 0.0f;
            const auto accum_dist = std::accumulate(speakerdists.begin(), speakerdists.end(), 0.0f,
                [&dist_scale](float const curvalue, float const dist) noexcept -> float
            {
                if(!(dist > 0.0f))
                    return curvalue;
                dist_scale += 1.0f;
                return std::lerp(curvalue, dist, 1.0f/dist_scale);
            });

            auto const avg_dist = (accum_dist > 0.0f) ? accum_dist :
                device.configValue<float>("decoder", "speaker-dist").value_or(1.0f);
            InitNearFieldCtrl(device, avg_dist, decoder.mOrder, decoder.m3DMode);

            if(accum_dist > 0.0f)
                InitDistanceComp(device, decoder.mChannels, speakerdists);
        }
        if(postproc.stablizer)
            device.mPostProcess.emplace<StablizerPostProcess>(std::move(postproc.decoder),
                std::move(postproc.stablizer));
        else if(postproc.decoder)
            device.mPostProcess.emplace<AmbiDecPostProcess>(std::move(postproc.decoder));
        return;
    }


    /* If HRTF is explicitly requested, or if there's no explicit request and
     * the device is headphones, try to enable it.
     */
    if(stereomode.value_or(StereoEncoding::Default) == StereoEncoding::Hrtf
        || (!stereomode && device.mFlags.test(DeviceFlag::DirectEar)))
    {
        if(device.mHrtfList.empty())
            device.enumerateHrtfs();

        if(hrtf_id >= 0 && std::cmp_less(hrtf_id, device.mHrtfList.size()))
        {
            const auto hrtfname = std::string_view{
                device.mHrtfList[gsl::narrow_cast<unsigned>(hrtf_id)]};
            if(auto hrtf = GetLoadedHrtf(hrtfname, device.mSampleRate))
            {
                device.mHrtf = std::move(hrtf);
                device.mHrtfName = hrtfname;
            }
        }

        if(!device.mHrtf)
        {
            for(const std::string_view hrtfname : device.mHrtfList)
            {
                if(auto hrtf = GetLoadedHrtf(hrtfname, device.mSampleRate))
                {
                    device.mHrtf = std::move(hrtf);
                    device.mHrtfName = hrtfname;
                    break;
                }
            }
        }

        if(device.mHrtf)
        {
            old_hrtf = nullptr;

            auto *hrtf = device.mHrtf.get();
            device.mIrSize = hrtf->mIrSize;
            if(auto hrtfsizeopt = device.configValue<unsigned>({}, "hrtf-size"))
            {
                if(*hrtfsizeopt > 0 && *hrtfsizeopt < device.mIrSize)
                    device.mIrSize = std::max(*hrtfsizeopt, MinIrLength);
            }

            auto proc = InitHrtfPanning(device);
            device.mPostProcess.emplace<HrtfPostProcess>(std::move(proc));
            device.mHrtfStatus = ALC_HRTF_ENABLED_SOFT;
            return;
        }
    }
    old_hrtf = nullptr;

    static constexpr auto init_encoder = []<typename T>(T arg [[maybe_unused]])
        -> std::pair<std::unique_ptr<EncoderBase>, std::string_view>
    {
        using encoder_t = T::encoder_t;
        return {std::make_unique<encoder_t>(), encoder_t::TypeName()};
    };
    switch(stereomode.value_or(StereoEncoding::Default))
    {
    case StereoEncoding::Basic:
    case StereoEncoding::Hrtf:
        break;

    case StereoEncoding::Uhj:
        {
            auto proc = std::unique_ptr<EncoderBase>{};
            auto ftype = std::string_view{};
            switch(UhjEncodeQuality)
            {
            case UhjQualityType::IIR:
                std::tie(proc, ftype) = init_encoder(UhjEncoderIIR::Tag{});
                break;
            case UhjQualityType::FIR256:
                std::tie(proc, ftype) = init_encoder(UhjEncoder256::Tag{});
                break;
            case UhjQualityType::FIR512:
                std::tie(proc, ftype) = init_encoder(UhjEncoder512::Tag{});
                break;
            }
            Ensures(proc != nullptr);

            TRACE("UHJ enabled ({} encoder)", ftype);
            InitUhjPanning(device);
            device.mPostProcess.emplace<UhjPostProcess>(std::move(proc));
            return;
        }
    case StereoEncoding::Tsme:
        {
            auto proc = std::unique_ptr<EncoderBase>{};
            auto ftype = std::string_view{};
            switch(TsmeEncodeQuality)
            {
                case TsmeQualityType::IIR:
                    std::tie(proc, ftype) = init_encoder(TsmeEncoderIIR::Tag{});
                    break;
                case TsmeQualityType::FIR256:
                    std::tie(proc, ftype) = init_encoder(TsmeEncoder256::Tag{});
                    break;
                case TsmeQualityType::FIR512:
                    std::tie(proc, ftype) = init_encoder(TsmeEncoder512::Tag{});
                    break;
            }
            Ensures(proc != nullptr);

            TRACE("Tetraphonic surround matrix encoding enabled ({} encoder)", ftype);
            InitTsmePanning(device);
            device.mPostProcess.emplace<TsmePostProcess>(std::move(proc));
            return;
        }
    }

    device.mRenderMode = RenderMode::Pairwise;
    if(device.Type != DeviceType::Loopback)
    {
        if(auto cflevopt = device.configValue<int>({}, "cf_level");
            cflevopt && *cflevopt > 0 && *cflevopt <= 6)
        {
            auto bs2b = std::make_unique<Bs2b::bs2b>();
            bs2b->set_params(*cflevopt, gsl::narrow_cast<int>(device.mSampleRate));
            TRACE("BS2B enabled");
            auto proc = InitPanning(device);
            device.mPostProcess.emplace<Bs2bPostProcess>(std::move(proc.decoder),std::move(bs2b));
            return;
        }
    }

    TRACE("Stereo rendering");
    auto proc = InitPanning(device);
    device.mPostProcess.emplace<AmbiDecPostProcess>(std::move(proc.decoder));
}


void aluInitEffectPanning(EffectSlotBase& slot, unsigned const ambi_order)
{
    auto const count = AmbiChannelsFromOrder(ambi_order);

    slot.mWetBuffer.resize(count);

    slot.Wet.AmbiMap.fill(BFChannelConfig{});
    std::ranges::transform(AmbiIndex::FromACN | std::views::take(count), slot.Wet.AmbiMap.begin(),
        [](std::uint8_t const acn) noexcept { return BFChannelConfig{1.0f, acn}; });
    slot.Wet.Buffer = slot.mWetBuffer;
}
