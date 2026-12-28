/*
 * HRTF utility for producing and demonstrating the process of creating an
 * OpenAL Soft compatible HRIR data set.
 *
 * Copyright (C) 2011-2019  Christopher Fitzgerald
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Or visit:  http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 *
 * --------------------------------------------------------------------------
 *
 * A big thanks goes out to all those whose work done in the field of
 * binaural sound synthesis using measured HRTFs makes this utility and the
 * OpenAL Soft implementation possible.
 *
 * The algorithm for diffuse-field equalization was adapted from the work
 * done by Rio Emmanuel and Larcher Veronique of IRCAM and Bill Gardner of
 * MIT Media Laboratory.  It operates as follows:
 *
 *  1.  Take the FFT of each HRIR and only keep the magnitude responses.
 *  2.  Calculate the diffuse-field power-average of all HRIRs weighted by
 *      their contribution to the total surface area covered by their
 *      measurement. This has since been modified to use coverage volume for
 *      multi-field HRIR data sets.
 *  3.  Take the diffuse-field average and limit its magnitude range.
 *  4.  Equalize the responses by using the inverse of the diffuse-field
 *      average.
 *  5.  Reconstruct the minimum-phase responses.
 *  5.  Zero the DC component.
 *  6.  IFFT the result and truncate to the desired-length minimum-phase FIR.
 *
 * The spherical head algorithm for calculating propagation delay was adapted
 * from the paper:
 *
 *  Modeling Interaural Time Difference Assuming a Spherical Head
 *  Joel David Miller
 *  Music 150, Musical Acoustics, Stanford University
 *  December 2, 2001
 *
 * The formulae for calculating the Kaiser window metrics are from the
 * the textbook:
 *
 *  Discrete-Time Signal Processing
 *  Alan V. Oppenheim and Ronald W. Schafer
 *  Prentice-Hall Signal Processing Series
 *  1999
 */

#define _UNICODE /* NOLINT(bugprone-reserved-identifier) */
#include "config.h"

#include "win_main_utf8.h"

#if HAVE_CXXMODULES
import common.std;
import common.stdext;
import makemhr;

import alcomplex;
import alstring;
import fmtlib;
import gsl;
#include "opthelper_macros.hpp"

#else

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <ranges>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

#include "alcomplex.hpp"
#include "alformatzsv.hpp"
#include "alstring.h"
#include "filesystem.h"
#include "fmt/base.h"
#include "fmt/ostream.h"
#include "gsl/gsl"
#include "loaddef.h"
#include "loadsofa.h"
#include "makemhr.h"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif


namespace {

using namespace std::string_view_literals;

// The epsilon used to maintain signal stability.
constexpr auto Epsilon = 1e-9;

// The limits to the FFT window size override on the command line.
constexpr auto MinFftSize = 65536u;
constexpr auto MaxFftSize = 131072u;

// The limits to the equalization range limit on the command line.
constexpr auto MinLimit = 2.0;
constexpr auto MaxLimit = 120.0;

// The limits to the truncation window size on the command line.
constexpr auto MinTruncSize = 16u;
constexpr auto MaxTruncSize = 128u;

// The limits to the custom head radius on the command line.
constexpr auto MinCustomRadius = 0.05;
constexpr auto MaxCustomRadius = 0.15;

// The maximum propagation delay value supported by OpenAL Soft.
constexpr auto MaxHrtd = 63.0;

// The OpenAL Soft HRTF format marker.  It stands for minimum-phase head
// response protocol 03.
constexpr auto GetMHRMarker() noexcept { return "MinPHR03"sv; }


// Head model used for calculating the impulse delays.
enum HeadModelT {
    HM_None,
    HM_Dataset, // Measure the onset from the dataset.
    HM_Sphere,   // Calculate the onset using a spherical head model.

    HM_Default = HM_Dataset
};


// The defaults for the command line options.
constexpr auto DefaultFftSize = 65536u;
constexpr auto DefaultEqualize = true;
constexpr auto DefaultSurface = true;
constexpr auto DefaultLimit = 24.0;
constexpr auto DefaultTruncSize = 64u;
constexpr auto DefaultCustomRadius = 0.0;


/* Performs a string substitution.  Any case-insensitive occurrences of the
 * pattern string are replaced with the replacement string.  The result is
 * truncated if necessary.
 */
auto StrSubst(std::string_view in, const std::string_view pat, const std::string_view rep) -> std::string
{
    std::string ret;
    ret.reserve(in.size() + pat.size());

    while(in.size() >= pat.size())
    {
        if(in.starts_with(pat))
        {
            in = in.substr(pat.size());
            ret += rep;
        }
        else
        {
            auto endpos = std::size_t{1};
            while(endpos < in.size() && std::toupper(in[endpos]) != std::toupper(pat.front()))
                ++endpos;
            ret += in.substr(0, endpos);
            in = in.substr(endpos);
        }
    }
    ret += in;

    return ret;
}


/*********************
 *** Math routines ***
 *********************/

inline auto dither_rng(unsigned *seed) -> unsigned
{
    *seed = *seed * 96314165 + 907633515;
    return *seed;
}

// Performs a triangular probability density function dither. The input samples
// should be normalized (-1 to +1).
void TpdfDither(const std::span<double> out, const std::span<const double> in, const double scale,
    const std::size_t channel, const std::size_t step, unsigned *seed)
{
    static constexpr auto PRNG_SCALE = 1.0 / std::numeric_limits<unsigned>::max();
    assert_check(channel < step);

    for(auto i=std::size_t{0};i < in.size();++i)
    {
        const auto prn0 = dither_rng(seed);
        const auto prn1 = dither_rng(seed);
        out[i*step + channel] = std::round(in[i]*scale + (prn0*PRNG_SCALE - prn1*PRNG_SCALE));
    }
}

/* Apply a range limit (in dB) to the given magnitude response.  This is used
 * to adjust the effects of the diffuse-field average on the equalization
 * process.
 */
void LimitMagnitudeResponse(const unsigned n, const unsigned m, const double limit,
    const std::span<double> inout)
{
    auto const halfLim = limit / 2.0;

    // Convert the response to dB.
    std::ranges::transform(inout | std::views::take(m), inout.begin(), [](double const d) -> double
    { return 20.0 * std::log10(d); });

    // Use six octaves to calculate the average magnitude of the signal.
    auto const lower = static_cast<unsigned>(std::ceil(n / std::pow(2.0, 8.0))) - 1u;
    auto const upper = static_cast<unsigned>(std::floor(n / std::pow(2.0, 2.0))) - 1u;
    auto const subrange = inout | std::views::take(upper+1) | std::views::drop(lower);
    auto const ave = std::accumulate(subrange.begin(), subrange.end(), 0.0) / (upper-lower+1);

    // Keep the response within range of the average magnitude.
    std::ranges::transform(inout | std::views::take(m), inout.begin(),
        [minval=ave-halfLim, maxval=ave+halfLim](double const d) -> double
    { return std::clamp(d, minval, maxval); });

    // Convert the response back to linear magnitude.
    std::ranges::transform(inout | std::views::take(m), inout.begin(), [](double const d) -> double
    { return std::pow(10.0, d / 20.0); });
}

/* Reconstructs the minimum-phase component for the given magnitude response
 * of a signal.  This is equivalent to phase recomposition, sans the missing
 * residuals (which were discarded).  The mirrored half of the response is
 * reconstructed.
 */
void MinimumPhase(const std::span<double> mags, const std::span<complex_d> out)
{
    assert_check(mags.size() == out.size());
    auto const m = std::size_t{mags.size()/2 + 1};

    auto i = std::size_t{};
    for(i = 0;i < m;i++)
        out[i] = std::log(mags[i]);
    for(;i < mags.size();++i)
    {
        mags[i] = mags[mags.size() - i];
        out[i] = out[mags.size() - i];
    }
    complex_hilbert(out);
    // Remove any DC offset the filter has.
    mags[0] = Epsilon;
    for(i = 0;i < mags.size();++i)
        out[i] = std::polar(mags[i], out[i].imag());
}


/***************************
 *** File storage output ***
 ***************************/

// Write an ASCII string to a file.
auto WriteAscii(const std::string_view out, std::ostream &ostream, const std::string_view filename) -> int
{
    /* NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage) */
    if(!ostream.write(out.data(), std::ssize(out)) || ostream.bad())
    {
        fmt::println(std::cerr, "\nError: Bad write to file '{}'.", filename);
        return 0;
    }
    return 1;
}

// Write a binary value of the given byte order and byte size to a file,
// loading it from a 32-bit unsigned integer.
auto WriteBin4(unsigned const bytes, std::uint32_t const in, std::ostream &ostream,
    std::string_view const filename) -> int
{
    auto out = std::array<char,4>{};
    for(auto i=0u;i < bytes;i++)
        out[i] = static_cast<char>((in>>(i*8)) & 0x000000FF);

    if(!ostream.write(out.data(), gsl::narrow<std::streamsize>(bytes)) || ostream.bad())
    {
        fmt::println(std::cerr, "\nError: Bad write to file '{}'.", filename);
        return 0;
    }
    return 1;
}

// Store the OpenAL Soft HRTF data set.
auto StoreMhr(const HrirDataT *hData, const std::string_view filename) -> bool
{
    auto const channels = (hData->mChannelType == ChannelTypeT::Stereo) ? 2u : 1u;
    auto const n = hData->mIrPoints;
    auto dither_seed = 22222u;

    auto ostream = fs::ofstream{fs::path(al::char_as_u8(filename)), std::ios::binary};
    if(!ostream.is_open())
    {
        fmt::println(std::cerr, "\nError: Could not open MHR file '{}'.", filename);
        return false;
    }
    if(!WriteAscii(GetMHRMarker(), ostream, filename))
        return false;
    if(!WriteBin4(4, hData->mIrRate, ostream, filename))
        return false;
    if(!WriteBin4(1, static_cast<std::uint32_t>(hData->mChannelType), ostream, filename))
        return false;
    if(!WriteBin4(1, hData->mIrPoints, ostream, filename))
        return false;
    if(!WriteBin4(1, static_cast<unsigned>(hData->mFds.size()), ostream, filename))
        return false;
    for(auto fi=hData->mFds.size()-1;fi < hData->mFds.size();--fi)
    {
        auto const fdist = al::saturating_round<std::uint32_t>(1000.0 * hData->mFds[fi].mDistance);
        if(!WriteBin4(2, fdist, ostream, filename))
            return false;
        if(!WriteBin4(1, static_cast<std::uint32_t>(hData->mFds[fi].mEvs.size()), ostream,
            filename))
            return false;
        for(auto ei=std::size_t{0};ei < hData->mFds[fi].mEvs.size();++ei)
        {
            const auto &elev = hData->mFds[fi].mEvs[ei];
            if(!WriteBin4(1, static_cast<std::uint32_t>(elev.mAzs.size()), ostream, filename))
                return false;
        }
    }

    for(auto fi=hData->mFds.size()-1;fi < hData->mFds.size();--fi)
    {
        static constexpr auto scale = 8388607.0;
        static constexpr auto bps = 3u;

        for(const auto &evd : hData->mFds[fi].mEvs)
        {
            for(const auto &azd : evd.mAzs)
            {
                std::array<double,MaxTruncSize*std::size_t{2}> out{};

                TpdfDither(out, azd.mIrs[0].first(n), scale, 0, channels, &dither_seed);
                if(hData->mChannelType == ChannelTypeT::Stereo)
                    TpdfDither(out, azd.mIrs[1].first(n), scale, 1, channels, &dither_seed);
                auto const numsamples= std::size_t{channels} * n;
                for(auto i=std::size_t{0};i < numsamples;++i)
                {
                    const auto v = static_cast<int>(std::clamp(out[i], -scale-1.0, scale));
                    if(!WriteBin4(bps, static_cast<std::uint32_t>(v), ostream, filename))
                        return false;
                }
            }
        }
    }
    for(auto fi=hData->mFds.size()-1;fi < hData->mFds.size();--fi)
    {
        /* Delay storage has 2 bits of extra precision. */
        static constexpr double DelayPrecScale{4.0};
        for(const auto &evd : hData->mFds[fi].mEvs)
        {
            for(const auto &azd : evd.mAzs)
            {
                auto v = static_cast<unsigned>(std::round(azd.mDelays[0]*DelayPrecScale));
                if(!WriteBin4(1, v, ostream, filename)) return false;
                if(hData->mChannelType == ChannelTypeT::Stereo)
                {
                    v = static_cast<unsigned>(std::round(azd.mDelays[1]*DelayPrecScale));
                    if(!WriteBin4(1, v, ostream, filename)) return false;
                }
            }
        }
    }
    return true;
}


/***********************
 *** HRTF processing ***
 ***********************/

/* Balances the maximum HRIR magnitudes of multi-field data sets by
 * independently normalizing each field in relation to the overall maximum.
 * This is done to ignore distance attenuation.
 */
void BalanceFieldMagnitudes(HrirDataT const *hData, unsigned const channels, unsigned const m)
{
    std::array<double,MAX_FD_COUNT> maxMags{};
    double maxMag{0.0};

    for(auto fi=std::size_t{0};fi < hData->mFds.size();++fi)
    {
        for(auto ei=std::size_t{hData->mFds[fi].mEvStart};ei < hData->mFds[fi].mEvs.size();++ei)
        {
            for(const auto &azd : hData->mFds[fi].mEvs[ei].mAzs)
            {
                for(auto ti=std::size_t{0};ti < channels;++ti)
                {
                    for(auto i=std::size_t{0};i < m;++i)
                        maxMags[fi] = std::max(azd.mIrs[ti][i], maxMags[fi]);
                }
            }
        }

        maxMag = std::max(maxMags[fi], maxMag);
    }

    for(auto fi=std::size_t{0};fi < hData->mFds.size();++fi)
    {
        const double magFactor{maxMag / maxMags[fi]};

        for(auto ei=std::size_t{hData->mFds[fi].mEvStart};ei < hData->mFds[fi].mEvs.size();++ei)
        {
            for(const auto &azd : hData->mFds[fi].mEvs[ei].mAzs)
            {
                for(auto ti=std::size_t{0};ti < channels;++ti)
                {
                    for(auto i=std::size_t{0};i < m;++i)
                        azd.mIrs[ti][i] *= magFactor;
                }
            }
        }
    }
}

/* Calculate the contribution of each HRIR to the diffuse-field average based
 * on its coverage volume.  All volumes are centered at the spherical HRIR
 * coordinates and measured by extruded solid angle.
 */
void CalculateDfWeights(const HrirDataT *hData, const std::span<double> weights)
{
    auto sum = 0.0;
    // The head radius acts as the limit for the inner radius.
    auto innerRa = hData->mRadius;
    for(auto fi = 0_uz;fi < hData->mFds.size();++fi)
    {
        auto outerRa = 10.0;
        // Each volume ends half way between progressive field measurements.
        if((fi + 1) < hData->mFds.size())
            outerRa = 0.5f * (hData->mFds[fi].mDistance + hData->mFds[fi + 1].mDistance);
        // The final volume has its limit extended to some practical value.
        // This is done to emphasize the far-field responses in the average.
        else
            outerRa = 10.0f;

        const double raPowDiff{std::pow(outerRa, 3.0) - std::pow(innerRa, 3.0)};
        const auto evs = std::numbers::pi/2.0/static_cast<double>(hData->mFds[fi].mEvs.size() - 1);
        for(auto ei = hData->mFds[fi].mEvStart;ei < hData->mFds[fi].mEvs.size();++ei)
        {
            const auto &elev = hData->mFds[fi].mEvs[ei];
            // For each elevation, calculate the upper and lower limits of
            // the patch band.
            auto ev = elev.mElevation;
            auto lowerEv = std::max(-std::numbers::pi / 2.0, ev - evs);
            auto upperEv = std::min(std::numbers::pi / 2.0, ev + evs);
            // Calculate the surface area of the patch band.
            auto solidAngle = 2.0 * std::numbers::pi * (std::sin(upperEv) - std::sin(lowerEv));
            // Then the volume of the extruded patch band.
            auto solidVolume = solidAngle * raPowDiff / 3.0;
            // Each weight is the volume of one extruded patch.
            weights[(fi*MAX_EV_COUNT) + ei] = solidVolume / static_cast<double>(elev.mAzs.size());
            // Sum the total coverage volume of the HRIRs for all fields.
            sum += solidAngle;
        }

        innerRa = outerRa;
    }

    for(auto fi = 0u;fi < hData->mFds.size();++fi)
    {
        // Normalize the weights given the total surface coverage for all
        // fields.
        for(auto ei = hData->mFds[fi].mEvStart;ei < hData->mFds[fi].mEvs.size();++ei)
            weights[(fi * MAX_EV_COUNT) + ei] /= sum;
    }
}

/* Calculate the diffuse-field average from the given magnitude responses of
 * the HRIR set.  Weighting can be applied to compensate for the varying
 * coverage of each HRIR.  The final average can then be limited by the
 * specified magnitude range (in positive dB; 0.0 to skip).
 */
void CalculateDiffuseFieldAverage(HrirDataT const *hData, unsigned const channels,
    unsigned const m, bool const weighted, double const limit, std::span<double> const dfa)
{
    auto weights = std::vector(hData->mFds.size() * MAX_EV_COUNT, double{});

    if(weighted)
    {
        // Use coverage weighting to calculate the average.
        CalculateDfWeights(hData, weights);
    }
    else
    {
        // If coverage weighting is not used, the weights still need to be
        // averaged by the number of existing HRIRs.
        auto count = hData->mIrCount;
        for(auto fi=0_uz;fi < hData->mFds.size();++fi)
        {
            for(auto ei=0_uz;ei < hData->mFds[fi].mEvStart;++ei)
                count -= static_cast<unsigned>(hData->mFds[fi].mEvs[ei].mAzs.size());
        }
        auto const weight = 1.0 / count;

        for(auto fi=0_uz;fi < hData->mFds.size();++fi)
        {
            for(auto ei=std::size_t{hData->mFds[fi].mEvStart};ei < hData->mFds[fi].mEvs.size();++ei)
                weights[(fi * MAX_EV_COUNT) + ei] = weight;
        }
    }
    for(auto ti=0_uz;ti < channels;++ti)
    {
        for(auto i=0_uz;i < m;++i)
            dfa[(ti * m) + i] = 0.0;
        for(auto fi=0_uz;fi < hData->mFds.size();++fi)
        {
            for(auto ei=std::size_t{hData->mFds[fi].mEvStart};ei < hData->mFds[fi].mEvs.size();++ei)
            {
                for(auto ai=0_uz;ai < hData->mFds[fi].mEvs[ei].mAzs.size();++ai)
                {
                    HrirAzT *azd = &hData->mFds[fi].mEvs[ei].mAzs[ai];
                    // Get the weight for this HRIR's contribution.
                    const auto weight = weights[(fi * MAX_EV_COUNT) + ei];

                    // Add this HRIR's weighted power average to the total.
                    for(auto i=0_uz;i < m;++i)
                        dfa[(ti * m) + i] += weight * azd->mIrs[ti][i] * azd->mIrs[ti][i];
                }
            }
        }
        // Finish the average calculation and keep it from being too small.
        for(auto i=0_uz;i < m;++i)
            dfa[(ti * m) + i] = std::max(std::sqrt(dfa[(ti * m) + i]), Epsilon);
        // Apply a limit to the magnitude range of the diffuse-field average
        // if desired.
        if(limit > 0.0)
            LimitMagnitudeResponse(hData->mFftSize, m, limit, dfa.subspan(ti * m));
    }
}

// Perform diffuse-field equalization on the magnitude responses of the HRIR
// set using the given average response.
void DiffuseFieldEqualize(unsigned const channels, unsigned const m,
    std::span<const double> const dfa, HrirDataT const *hData)
{
    for(auto fi=0_uz;fi < hData->mFds.size();++fi)
    {
        for(auto ei=std::size_t{hData->mFds[fi].mEvStart};ei < hData->mFds[fi].mEvs.size();++ei)
        {
            for(auto &azd : hData->mFds[fi].mEvs[ei].mAzs)
            {
                for(auto ti=0_uz;ti < channels;++ti)
                {
                    for(auto i=0_uz;i < m;++i)
                        azd.mIrs[ti][i] /= dfa[(ti * m) + i];
                }
            }
        }
    }
}

/* Given field and elevation indices and an azimuth, calculate the indices of
 * the two HRIRs that bound the coordinate along with a factor for
 * calculating the continuous HRIR using interpolation.
 */
void CalcAzIndices(const HrirEvT &elev, const double az, unsigned *a0, unsigned *a1, double *af)
{
    auto f = (std::numbers::inv_pi*0.5*az + 1.0) * static_cast<double>(elev.mAzs.size());
    const auto fact = std::modf(f, &f);

    const auto i = static_cast<unsigned>(f) % static_cast<unsigned>(elev.mAzs.size());
    *a0 = i;
    *a1 = (i+1) % static_cast<unsigned>(elev.mAzs.size());
    *af = fact;
}

/* Synthesize any missing onset timings at the bottom elevations of each field.
 * This just mirrors some top elevations for the bottom, and blends the
 * remaining elevations (not an accurate model).
 */
void SynthesizeOnsets(HrirDataT *hData)
{
    const auto channels = (hData->mChannelType == ChannelTypeT::Stereo) ? 2u : 1u;

    auto proc_field = [channels](HrirFdT &field) -> void
    {
        /* Get the starting elevation from the measurements, and use it as the
         * upper elevation limit for what needs to be calculated.
         */
        auto const upperElevReal = field.mEvStart;
        if(upperElevReal <= 0) return;

        /* Get the lowest half of the missing elevations' delays by mirroring
         * the top elevation delays. The responses are on a spherical grid
         * centered between the ears, so these should align.
         */
        auto ei = unsigned{};
        if(channels > 1)
        {
            /* Take the polar opposite position of the desired measurement and
             * swap the ears.
             */
            field.mEvs[0].mAzs[0].mDelays[0] = field.mEvs[field.mEvs.size()-1].mAzs[0].mDelays[1];
            field.mEvs[0].mAzs[0].mDelays[1] = field.mEvs[field.mEvs.size()-1].mAzs[0].mDelays[0];
            for(ei = 1u;ei < (upperElevReal+1)/2;++ei)
            {
                const auto topElev = static_cast<unsigned>(field.mEvs.size()-ei-1);

                for(auto ai=0_uz;ai < field.mEvs[ei].mAzs.size();++ai)
                {
                    auto a0 = unsigned{};
                    auto a1 = unsigned{};
                    auto af = double{};

                    /* Rotate this current azimuth by a half-circle, and lookup
                     * the mirrored elevation to find the indices for the polar
                     * opposite position (may need blending).
                     */
                    auto const az = field.mEvs[ei].mAzs[ai].mAzimuth + std::numbers::pi;
                    CalcAzIndices(field.mEvs[topElev], az, &a0, &a1, &af);

                    /* Blend the delays, and again, swap the ears. */
                    field.mEvs[ei].mAzs[ai].mDelays[0] = std::lerp(
                        field.mEvs[topElev].mAzs[a0].mDelays[1],
                        field.mEvs[topElev].mAzs[a1].mDelays[1], af);
                    field.mEvs[ei].mAzs[ai].mDelays[1] = std::lerp(
                        field.mEvs[topElev].mAzs[a0].mDelays[0],
                        field.mEvs[topElev].mAzs[a1].mDelays[0], af);
                }
            }
        }
        else
        {
            field.mEvs[0].mAzs[0].mDelays[0] = field.mEvs[field.mEvs.size()-1].mAzs[0].mDelays[0];
            for(ei = 1u;ei < (upperElevReal+1)/2;++ei)
            {
                auto const topElev = static_cast<unsigned>(field.mEvs.size()-ei-1);

                for(auto ai=0u;ai < field.mEvs[ei].mAzs.size();++ai)
                {
                    auto a0 = unsigned{};
                    auto a1 = unsigned{};
                    auto af = double{};

                    /* For mono data sets, mirror the azimuth front<->back
                     * since the other ear is a mirror of what we have (e.g.
                     * the left ear's back-left is simulated with the right
                     * ear's front-right, which uses the left ear's front-left
                     * measurement).
                     */
                    auto az = field.mEvs[ei].mAzs[ai].mAzimuth;
                    if(az <= std::numbers::pi) az = std::numbers::pi - az;
                    else az = (std::numbers::pi*2.0)-az + std::numbers::pi;
                    CalcAzIndices(field.mEvs[topElev], az, &a0, &a1, &af);

                    field.mEvs[ei].mAzs[ai].mDelays[0] = std::lerp(
                        field.mEvs[topElev].mAzs[a0].mDelays[0],
                        field.mEvs[topElev].mAzs[a1].mDelays[0], af);
                }
            }
        }
        /* Record the lowest elevation filled in with the mirrored top. */
        auto const lowerElevFake = ei-1u;

        /* Fill in the remaining delays using bilinear interpolation. This
         * helps smooth the transition back to the real delays.
         */
        for(;ei < upperElevReal;++ei)
        {
            auto const ef = (field.mEvs[upperElevReal].mElevation - field.mEvs[ei].mElevation) /
                (field.mEvs[upperElevReal].mElevation - field.mEvs[lowerElevFake].mElevation);

            for(auto ai=0u;ai < field.mEvs[ei].mAzs.size();ai++)
            {
                auto a0 = unsigned{};
                auto a1 = unsigned{};
                auto a2 = unsigned{};
                auto a3 = unsigned{};
                auto af0 = double{};
                auto af1 = double{};

                const auto az = field.mEvs[ei].mAzs[ai].mAzimuth;
                CalcAzIndices(field.mEvs[upperElevReal], az, &a0, &a1, &af0);
                CalcAzIndices(field.mEvs[lowerElevFake], az, &a2, &a3, &af1);
                auto blend = std::array{
                    (1.0-ef) * (1.0-af0),
                    (1.0-ef) * (    af0),
                    (    ef) * (1.0-af1),
                    (    ef) * (    af1)
                };

                for(auto ti=0u;ti < channels;++ti)
                {
                    field.mEvs[ei].mAzs[ai].mDelays[ti] =
                        field.mEvs[upperElevReal].mAzs[a0].mDelays[ti]*blend[0] +
                        field.mEvs[upperElevReal].mAzs[a1].mDelays[ti]*blend[1] +
                        field.mEvs[lowerElevFake].mAzs[a2].mDelays[ti]*blend[2] +
                        field.mEvs[lowerElevFake].mAzs[a3].mDelays[ti]*blend[3];
                }
            }
        }
    };
    std::ranges::for_each(hData->mFds, proc_field);
}

/* Attempt to synthesize any missing HRIRs at the bottom elevations of each
 * field.  Right now this just blends the lowest elevation HRIRs together and
 * applies a low-pass filter to simulate body occlusion.  It is a simple, if
 * inaccurate model.
 */
void SynthesizeHrirs(HrirDataT *hData)
{
    auto const channels = (hData->mChannelType == ChannelTypeT::Stereo) ? 2u : 1u;
    auto htemp = std::vector<complex_d>(hData->mFftSize);
    auto const m = hData->mFftSize/2u + 1u;
    auto filter = std::vector<double>(m);
    auto const beta = 3.5e-6 * hData->mIrRate;

    auto proc_field = [channels,m,beta,&htemp,&filter](HrirFdT &field) -> void
    {
        auto const oi = field.mEvStart;
        if(oi <= 0) return;

        for(auto ti=0u;ti < channels;++ti)
        {
            auto a0 = unsigned{};
            auto a1 = unsigned{};
            auto af = double{};

            /* Use the lowest immediate-left response for the left ear and
             * lowest immediate-right response for the right ear. Given no comb
             * effects as a result of the left response reaching the right ear
             * and vice versa, this produces a decent phantom-center response
             * underneath the head.
             */
            CalcAzIndices(field.mEvs[oi], std::numbers::pi/((ti==0) ? -2.0 : 2.0), &a0, &a1, &af);
            for(auto i=0u;i < m;++i)
            {
                field.mEvs[0].mAzs[0].mIrs[ti][i] = std::lerp(field.mEvs[oi].mAzs[a0].mIrs[ti][i],
                    field.mEvs[oi].mAzs[a1].mIrs[ti][i], af);
            }
        }

        for(auto ei=1u;ei < field.mEvStart;++ei)
        {
            auto const of = static_cast<double>(ei) / field.mEvStart;
            auto const b = (1.0 - of) * beta;
            auto lp = std::array<double,4>{};

            /* Calculate a low-pass filter to simulate body occlusion. */
            lp[0] = std::lerp(1.0, lp[0], b);
            lp[1] = std::lerp(lp[0], lp[1], b);
            lp[2] = std::lerp(lp[1], lp[2], b);
            lp[3] = std::lerp(lp[2], lp[3], b);
            htemp[0] = lp[3];
            for(auto i=1_uz;i < htemp.size();++i)
            {
                lp[0] = std::lerp(0.0, lp[0], b);
                lp[1] = std::lerp(lp[0], lp[1], b);
                lp[2] = std::lerp(lp[1], lp[2], b);
                lp[3] = std::lerp(lp[2], lp[3], b);
                htemp[i] = lp[3];
            }
            /* Get the filter's frequency-domain response and extract the
             * frequency magnitudes (phase will be reconstructed later)).
             */
            FftForward(static_cast<unsigned>(htemp.size()), htemp.data());
            std::ranges::transform(htemp | std::views::take(m), filter.begin(),
                [](const complex_d c) -> double { return std::abs(c); });

            for(auto ai=0u;ai < field.mEvs[ei].mAzs.size();++ai)
            {
                auto a0 = unsigned{};
                auto a1 = unsigned{};
                auto af = double{};

                CalcAzIndices(field.mEvs[oi], field.mEvs[ei].mAzs[ai].mAzimuth, &a0, &a1, &af);
                for(auto ti=0u;ti < channels;++ti)
                {
                    for(auto i=0u;i < m;++i)
                    {
                        /* Blend the two defined HRIRs closest to this azimuth,
                         * then blend that with the synthesized -90 elevation.
                         */
                        const auto s1 = std::lerp(field.mEvs[oi].mAzs[a0].mIrs[ti][i],
                            field.mEvs[oi].mAzs[a1].mIrs[ti][i], af);
                        const auto s = std::lerp(field.mEvs[0].mAzs[0].mIrs[ti][i], s1, of);
                        field.mEvs[ei].mAzs[ai].mIrs[ti][i] = s * filter[i];
                    }
                }
            }
        }
        auto const b = beta;
        auto lp = std::array<double,4>{};
        lp[0] = std::lerp(1.0, lp[0], b);
        lp[1] = std::lerp(lp[0], lp[1], b);
        lp[2] = std::lerp(lp[1], lp[2], b);
        lp[3] = std::lerp(lp[2], lp[3], b);
        htemp[0] = lp[3];
        for(auto i=1_uz;i < htemp.size();++i)
        {
            lp[0] = std::lerp(0.0, lp[0], b);
            lp[1] = std::lerp(lp[0], lp[1], b);
            lp[2] = std::lerp(lp[1], lp[2], b);
            lp[3] = std::lerp(lp[2], lp[3], b);
            htemp[i] = lp[3];
        }
        FftForward(static_cast<unsigned>(htemp.size()), htemp.data());
        std::ranges::transform(htemp | std::views::take(m), filter.begin(),
            [](const complex_d c) -> double { return std::abs(c); });

        for(auto &irs : field.mEvs[0].mAzs[0].mIrs | std::views::take(channels))
        {
            std::ranges::transform(irs | std::views::take(m), filter, irs.begin(),
                std::multiplies{});
        }
    };
    std::ranges::for_each(hData->mFds, proc_field);
}

// The following routines assume a full set of HRIRs for all elevations.

/* Perform minimum-phase reconstruction using the magnitude responses of the
 * HRIR set. Work is delegated to this struct, which runs asynchronously on one
 * or more threads (sharing the same reconstructor object).
 */
struct HrirReconstructor {
    std::vector<std::span<double>> mIrs;
    std::atomic<std::size_t> mCurrent;
    std::atomic<std::size_t> mDone;
    unsigned mFftSize{};
    unsigned mIrPoints{};

    void Worker()
    {
        auto h = std::vector<complex_d>(mFftSize);
        auto mags = std::vector<double>(mFftSize);
        const auto m = std::size_t{mFftSize/2} + 1;

        while(true)
        {
            /* Load the current index to process. */
            auto idx = mCurrent.load();
            do {
                /* If the index is at the end, we're done. */
                if(idx >= mIrs.size())
                    return;
                /* Otherwise, increment the current index atomically so other
                 * threads know to go to the next one. If this call fails, the
                 * current index was just changed by another thread and the new
                 * value is loaded into idx, which we'll recheck.
                 */
            } while(!mCurrent.compare_exchange_weak(idx, idx+1, std::memory_order_relaxed));

            /* Now do the reconstruction, and apply the inverse FFT to get the
             * time-domain response.
             */
            for(auto i=0_uz;i < m;++i)
                mags[i] = std::max(mIrs[idx][i], Epsilon);
            MinimumPhase(mags, h);
            FftInverse(mFftSize, h.data());
            for(auto i=0_uz;i < mIrPoints;++i)
                mIrs[idx][i] = h[i].real();

            /* Increment the number of IRs done. */
            mDone.fetch_add(1);
        }
    }
};

void ReconstructHrirs(HrirDataT const *hData, unsigned const numThreads)
{
    auto const channels = (hData->mChannelType == ChannelTypeT::Stereo) ? 2u : 1u;

    /* Set up the reconstructor with the needed size info and pointers to the
     * IRs to process.
     */
    HrirReconstructor reconstructor;
    reconstructor.mCurrent.store(0, std::memory_order_relaxed);
    reconstructor.mDone.store(0, std::memory_order_relaxed);
    reconstructor.mFftSize = hData->mFftSize;
    reconstructor.mIrPoints = hData->mIrPoints;
    for(const auto &field : hData->mFds)
    {
        for(auto &elev : field.mEvs)
        {
            for(const auto &azd : elev.mAzs)
            {
                for(auto ti=0u;ti < channels;++ti)
                    reconstructor.mIrs.push_back(azd.mIrs[ti]);
            }
        }
    }

    /* Launch threads to work on reconstruction. */
    std::vector<std::thread> thrds;
    thrds.reserve(numThreads);
    for(auto i=0u;i < numThreads;++i)
        thrds.emplace_back(&HrirReconstructor::Worker, &reconstructor);

    /* Keep track of the number of IRs done, periodically reporting it. */
    auto count = std::size_t{};
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds{50});

        count = reconstructor.mDone.load();
        auto const pcdone = std::size_t{count} * 100 / reconstructor.mIrs.size();

        fmt::print("\r{:3}% done ({} of {})", pcdone, count, reconstructor.mIrs.size());
        std::cout.flush();
    } while(count < reconstructor.mIrs.size());
    fmt::println("");

    for(auto &thrd : thrds)
    {
        if(thrd.joinable())
            thrd.join();
    }
}

// Normalize the HRIR set and slightly attenuate the result.
void NormalizeHrirs(HrirDataT *hData)
{
    auto const channels = (hData->mChannelType == ChannelTypeT::Stereo) ? 2u : 1u;
    auto const irSize = hData->mIrPoints;

    /* Find the maximum amplitude and RMS out of all the IRs. */
    struct LevelPair { double amp, rms; };
    auto mesasure_channel = [irSize](const LevelPair levels, std::span<const double> ir)
    {
        /* Calculate the peak amplitude and RMS of this IR. */
        ir = ir.first(irSize);
        auto current = std::accumulate(ir.begin(), ir.end(), LevelPair{0.0, 0.0},
            [](const LevelPair cur, const double impulse)
            {
                return LevelPair{std::max(std::abs(impulse), cur.amp), cur.rms + impulse*impulse};
            });
        current.rms = std::sqrt(current.rms / irSize);

        /* Accumulate levels by taking the maximum amplitude and RMS. */
        return LevelPair{std::max(current.amp, levels.amp), std::max(current.rms, levels.rms)};
    };
    auto measure_azi = [channels,mesasure_channel](const LevelPair levels, const HrirAzT &azi)
    { return std::accumulate(azi.mIrs.begin(), azi.mIrs.begin()+channels, levels, mesasure_channel); };
    auto measure_elev = [measure_azi](const LevelPair levels, const HrirEvT &elev)
    { return std::accumulate(elev.mAzs.begin(), elev.mAzs.end(), levels, measure_azi); };
    auto measure_field = [measure_elev](const LevelPair levels, const HrirFdT &field)
    { return std::accumulate(field.mEvs.begin(), field.mEvs.end(), levels, measure_elev); };

    const auto maxlev = std::accumulate(hData->mFds.begin(), hData->mFds.end(),
        LevelPair{0.0, 0.0}, measure_field);

    /* Normalize using the maximum RMS of the HRIRs. The RMS measure for the
     * non-filtered signal is of an impulse with equal length (to the filter):
     *
     * rms_impulse = sqrt(sum([ 1^2, 0^2, 0^2, ... ]) / n)
     *             = sqrt(1 / n)
     *
     * This helps keep a more consistent volume between the non-filtered signal
     * and various data sets.
     */
    double factor{std::sqrt(1.0 / irSize) / maxlev.rms};

    /* Also ensure the samples themselves won't clip. */
    factor = std::min(factor, 0.99/maxlev.amp);

    /* Now scale all IRs by the given factor. */
    auto proc_channel = [irSize,factor](std::span<double> ir)
    {
        std::ranges::transform(ir.first(irSize), ir.begin(),
            [factor](const double s) noexcept { return s*factor; });
    };
    auto proc_azi = [channels,proc_channel](HrirAzT &azi)
    { std::ranges::for_each(azi.mIrs | std::views::take(channels), proc_channel); };
    auto proc_elev = [proc_azi](HrirEvT &elev)
    { std::ranges::for_each(elev.mAzs, proc_azi); };
    auto proc1_field = [proc_elev](HrirFdT &field)
    { std::ranges::for_each(field.mEvs, proc_elev); };

    std::ranges::for_each(hData->mFds, proc1_field);
}

// Calculate the left-ear time delay using a spherical head model.
double CalcLTD(const double ev, const double az, const double rad, const double dist)
{
    auto const azp = std::cos(ev) * std::sin(az);
    auto dlp = std::sqrt(dist*dist + rad*rad + 2.0*dist*rad*azp);
    auto const l = std::sqrt(dist*dist - rad*rad);
    auto const al = 0.5*std::numbers::pi + std::asin(azp);
    if(dlp > l)
        dlp = l + rad*(al - std::acos(rad / dist));
    return dlp / 343.3;
}

// Calculate the effective head-related time delays for each minimum-phase
// HRIR. This is done per-field since distance delay is ignored.
void CalculateHrtds(const HeadModelT model, const double radius, HrirDataT *hData)
{
    const auto channels = (hData->mChannelType == ChannelTypeT::Stereo) ? 2u : 1u;
    const auto customRatio = radius / hData->mRadius;
    auto ti = unsigned{};

    if(model == HM_Sphere)
    {
        for(auto &field : hData->mFds)
        {
            for(auto &elev : field.mEvs)
            {
                for(auto &azd : elev.mAzs)
                {
                    for(ti = 0;ti < channels;ti++)
                        azd.mDelays[ti] = CalcLTD(elev.mElevation, azd.mAzimuth, radius, field.mDistance);
                }
            }
        }
    }
    else if(customRatio != 1.0)
    {
        for(auto &field : hData->mFds)
        {
            for(auto &elev : field.mEvs)
            {
                for(auto &azd : elev.mAzs)
                {
                    for(ti = 0;ti < channels;ti++)
                        azd.mDelays[ti] *= customRatio;
                }
            }
        }
    }

    double maxHrtd{0.0};
    for(auto &field : hData->mFds)
    {
        double minHrtd{std::numeric_limits<double>::infinity()};
        for(auto &elev : field.mEvs)
        {
            for(auto &azd : elev.mAzs)
            {
                for(ti = 0;ti < channels;ti++)
                    minHrtd = std::min(azd.mDelays[ti], minHrtd);
            }
        }

        for(auto &elev : field.mEvs)
        {
            for(auto &azd : elev.mAzs)
            {
                for(ti = 0;ti < channels;ti++)
                {
                    azd.mDelays[ti] = (azd.mDelays[ti]-minHrtd) * hData->mIrRate;
                    maxHrtd = std::max(maxHrtd, azd.mDelays[ti]);
                }
            }
        }
    }
    if(maxHrtd > MaxHrtd)
    {
        fmt::println("  Scaling for max delay of {:f} samples to {:f}\n...", maxHrtd, MaxHrtd);
        const double scale{MaxHrtd / maxHrtd};
        for(auto &field : hData->mFds)
        {
            for(auto &elev : field.mEvs)
            {
                for(auto &azd : elev.mAzs)
                {
                    for(ti = 0;ti < channels;ti++)
                        azd.mDelays[ti] *= scale;
                }
            }
        }
    }
}

} // namespace

// Allocate and configure dynamic HRIR structures.
bool PrepareHrirData(const std::span<const double> distances,
    const std::span<unsigned const, MAX_FD_COUNT> evCounts,
    const std::span<std::array<unsigned, MAX_EV_COUNT> const, MAX_FD_COUNT> azCounts,
    HrirDataT *hData)
{
    auto evTotal = 0u;
    auto azTotal = 0u;

    for(auto fi=std::size_t{0};fi < distances.size();++fi)
    {
        evTotal += evCounts[fi];
        for(auto ei=std::size_t{0};ei < evCounts[fi];++ei)
            azTotal += azCounts[fi][ei];
    }
    if(!evTotal || !azTotal)
        return false;

    hData->mEvsBase.resize(evTotal);
    hData->mAzsBase.resize(azTotal);
    hData->mFds.resize(distances.size());
    hData->mIrCount = azTotal;
    evTotal = 0;
    azTotal = 0;
    for(auto fi=std::size_t{0};fi < distances.size();++fi)
    {
        hData->mFds[fi].mDistance = distances[fi];
        hData->mFds[fi].mEvStart = 0;
        hData->mFds[fi].mEvs = std::span{hData->mEvsBase}.subspan(evTotal, evCounts[fi]);
        evTotal += evCounts[fi];
        for(auto ei=0u;ei < evCounts[fi];++ei)
        {
            const auto azCount = azCounts[fi][ei];

            hData->mFds[fi].mEvs[ei].mElevation = -std::numbers::pi / 2.0 + std::numbers::pi * ei
                / (evCounts[fi] - 1);
            hData->mFds[fi].mEvs[ei].mAzs = std::span{hData->mAzsBase}.subspan(azTotal, azCount);
            for(auto ai=0u;ai < azCount;ai++)
            {
                hData->mFds[fi].mEvs[ei].mAzs[ai].mAzimuth = 2.0 * std::numbers::pi * ai / azCount;
                hData->mFds[fi].mEvs[ei].mAzs[ai].mIndex = azTotal + ai;
                hData->mFds[fi].mEvs[ei].mAzs[ai].mDelays[0] = 0.0;
                hData->mFds[fi].mEvs[ei].mAzs[ai].mDelays[1] = 0.0;
                hData->mFds[fi].mEvs[ei].mAzs[ai].mIrs[0] = {};
                hData->mFds[fi].mEvs[ei].mAzs[ai].mIrs[1] = {};
            }
            azTotal += azCount;
        }
    }
    return true;
}


namespace {

/* Parse the data set definition and process the source data, storing the
 * resulting data set as desired.  If the input name is NULL it will read
 * from standard input.
 */
auto ProcessDefinition(std::string_view inName, unsigned const outRate,
    ChannelModeT const chanMode, bool const farfield, unsigned const numThreads,
    unsigned const fftSize, bool const equalize, bool const surface, double const limit,
    unsigned const truncSize, HeadModelT const model, double const radius,
    std::string_view const outName) -> bool
{
    auto hData = HrirDataT{};

    fmt::println("Using {} thread{}.", numThreads, (numThreads==1)?"":"s");
    if(inName.empty() || inName == "-"sv)
    {
        inName = "stdin"sv;
        fmt::println("Reading HRIR definition from {}...", inName);
        if(!LoadDefInput(std::cin, {}, inName, fftSize, truncSize, outRate, chanMode, &hData))
            return false;
    }
    else
    {
        auto input = std::make_unique<fs::ifstream>(fs::path(al::char_as_u8(inName)));
        if(!input->is_open())
        {
            fmt::println(std::cerr, "Error: Could not open input file '{}'", inName);
            return false;
        }

        std::array<char,4> startbytes{};
        input->read(startbytes.data(), startbytes.size());
        if(std::cmp_not_equal(input->gcount(), startbytes.size()) || !input->good())
        {
            fmt::println(std::cerr, "Error: Could not read input file '{}'", inName);
            return false;
        }

        if(startbytes[0] == '\x89' && startbytes[1] == 'H' && startbytes[2] == 'D'
            && startbytes[3] == 'F')
        {
            input = nullptr;
            fmt::println("Reading HRTF data from {}...", inName);
            if(!LoadSofaFile(inName, numThreads, fftSize, truncSize, outRate, chanMode, &hData))
                return false;
        }
        else
        {
            fmt::println("Reading HRIR definition from {}...", inName);
            if(!LoadDefInput(*input, startbytes, inName, fftSize, truncSize, outRate, chanMode,
                &hData))
                return false;
        }
    }

    if(equalize)
    {
        const auto c = (hData.mChannelType == ChannelTypeT::Stereo) ? 2u : 1u;
        const auto m = hData.mFftSize/2u + 1u;
        auto dfa = std::vector<double>(std::size_t{c} * m);

        if(hData.mFds.size() > 1)
        {
            fmt::println("Balancing field magnitudes...");
            BalanceFieldMagnitudes(&hData, c, m);
        }
        fmt::println("Calculating diffuse-field average...");
        CalculateDiffuseFieldAverage(&hData, c, m, surface, limit, dfa);
        fmt::println("Performing diffuse-field equalization...");
        DiffuseFieldEqualize(c, m, dfa, &hData);
    }
    if(hData.mFds.size() > 1)
    {
        fmt::println("Sorting {} fields...", hData.mFds.size());
        std::ranges::sort(hData.mFds, std::less{}, &HrirFdT::mDistance);
        if(farfield)
        {
            fmt::println("Clearing {} near field{}...", hData.mFds.size()-1,
                (hData.mFds.size()-1 != 1) ? "s" : "");
            hData.mFds.erase(hData.mFds.cbegin(), hData.mFds.cend()-1);
        }
    }
    fmt::println("Synthesizing missing elevations...");
    if(model == HM_Dataset)
        SynthesizeOnsets(&hData);
    SynthesizeHrirs(&hData);
    fmt::println("Performing minimum phase reconstruction...");
    ReconstructHrirs(&hData, numThreads);
    fmt::println("Truncating minimum-phase HRIRs...");
    hData.mIrPoints = truncSize;
    fmt::println("Normalizing final HRIRs...");
    NormalizeHrirs(&hData);
    fmt::println("Calculating impulse delays...");
    CalculateHrtds(model, (radius > DefaultCustomRadius) ? radius : hData.mRadius, &hData);

    const auto rateStr = std::to_string(hData.mIrRate);
    const auto expName = StrSubst(outName, "%r"sv, rateStr);
    fmt::println("Creating MHR data set {}...", expName);
    return StoreMhr(&hData, expName);
}

void PrintHelp(const std::string_view argv0, std::ostream &ofile)
{
    fmt::println(ofile, "Usage:  {} [<option>...]\n", argv0);
    fmt::println(ofile, "Options:");
    fmt::println(ofile, " -r <rate>       Change the data set sample rate to the specified value and");
    fmt::println(ofile, "                 resample the HRIRs accordingly.");
    fmt::println(ofile, " -m              Change the data set to mono, mirroring the left ear for the");
    fmt::println(ofile, "                 right ear.");
    fmt::println(ofile, " -a              Change the data set to single field, using the farthest field.");
    fmt::println(ofile, " -j <threads>    Number of threads used to process HRIRs (default: 2).");
    fmt::println(ofile, " -f <points>     Override the FFT window size (default: {}).", DefaultFftSize);
    fmt::println(ofile, " -e {{on|off}}     Toggle diffuse-field equalization (default: {}).", (DefaultEqualize ? "on" : "off"));
    fmt::println(ofile, " -s {{on|off}}     Toggle surface-weighted diffuse-field average (default: {}).", (DefaultSurface ? "on" : "off"));
    fmt::println(ofile, " -l {{<dB>|none}}  Specify a limit to the magnitude range of the diffuse-field");
    fmt::println(ofile, "                 average (default: {:.2f}).", DefaultLimit);
    fmt::println(ofile, " -w <points>     Specify the size of the truncation window that's applied");
    fmt::println(ofile, "                 after minimum-phase reconstruction (default: {}).", DefaultTruncSize);
    fmt::println(ofile, " -d {{dataset|    Specify the model used for calculating the head-delay timing");
    fmt::println(ofile, "     sphere}}     values (default: {}).", ((HM_Default == HM_Dataset) ? "dataset" : "sphere"));
    fmt::println(ofile, " -c <radius>     Use a customized head radius measured to-ear in meters.");
    fmt::println(ofile, " -i <filename>   Specify an HRIR definition file to use (defaults to stdin).");
    fmt::println(ofile, " -o <filename>   Specify an output file. Use of '%r' will be substituted with");
    fmt::println(ofile, "                 the data set sample rate.");
}

// Standard command line dispatch.
auto main(std::span<al::zstring_view> args) -> int
{
    if(args.size() < 2)
    {
        fmt::println("HRTF Processing and Composition Utility\n");
        PrintHelp(args[0], std::cout);
        std::exit(0);
    }

    auto outName = "./oalsoft_hrtf_%r.mhr"sv;
    auto outRate = 0u;
    auto chanMode = ChannelModeT::AllowStereo;
    auto fftSize = DefaultFftSize;
    auto equalize = DefaultEqualize;
    auto surface = DefaultSurface;
    auto limit = DefaultLimit;
    auto numThreads = 2u;
    auto truncSize = DefaultTruncSize;
    auto model = HM_Default;
    auto radius = DefaultCustomRadius;
    auto farfield = false;
    auto inName = std::string_view{};

    constexpr auto optlist = "r:maj:f:e:s:l:w:d:c:e:i:o:h"sv;
    const auto arg0 = args[0];
    args = args.subspan(1);
    auto optarg = std::string_view{};
    auto argplace = std::size_t{0};

    auto getarg = [&args,&argplace,&optarg,optlist]
    {
        while(!args.empty() && argplace >= args[0].size())
        {
            argplace = 0;
            args = args.subspan(1);
        }
        if(args.empty())
            return 0;

        if(argplace == 0)
        {
            if(args[0] == "--"sv)
                return 0;

            if(args[0][0] != '-' || args[0].size() == 1)
            {
                fmt::println(std::cerr, "Invalid argument: {}", args[0]);
                return -1;
            }
            ++argplace;
        }

        const auto nextopt = args[0][argplace];
        const auto listidx = optlist.find(nextopt);
        if(listidx >= optlist.size())
        {
            fmt::println(std::cerr, "Unknown argument: -{:c}", nextopt);
            return -1;
        }
        const auto needsarg = listidx+1 < optlist.size() && optlist[listidx+1] == ':';
        if(needsarg && (argplace+1 < args[0].size() || args.size() < 2))
        {
            fmt::println(std::cerr, "Missing parameter for argument: -{:c}", nextopt);
            return -1;
        }
        if(++argplace == args[0].size())
        {
            if(needsarg)
                optarg = args[1];
            argplace = 0;
            args = args.subspan(1u + needsarg);
        }

        return int{nextopt};
    };

    while(auto opt = getarg())
    {
        auto endpos = std::size_t{};
        switch(opt)
        {
        case 'r':
            outRate = static_cast<unsigned>(std::stoul(std::string{optarg}, &endpos, 10));
            if(endpos != optarg.size() || outRate < MIN_RATE || outRate > MAX_RATE)
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected between {} to {}.",
                    optarg, opt, MIN_RATE, MAX_RATE);
                std::exit(1);
            }
            break;

        case 'm':
            chanMode = ChannelModeT::ForceMono;
            break;

        case 'a':
            farfield = true;
            break;

        case 'j':
            numThreads = static_cast<unsigned>(std::stoul(std::string{optarg}, &endpos, 10));
            if(endpos != optarg.size() || numThreads > 64)
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected between {} to {}.",
                    optarg, opt, 0, 64);
                std::exit(1);
            }
            if(numThreads == 0)
                numThreads = std::thread::hardware_concurrency();
            break;

        case 'f':
            fftSize = static_cast<unsigned>(std::stoul(std::string{optarg}, &endpos, 10));
            if(endpos != optarg.size() || (fftSize&(fftSize-1)) || fftSize < MinFftSize
                || fftSize > MaxFftSize)
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected a power-of-two between {} to {}.",
                    optarg, opt, MinFftSize, MaxFftSize);
                std::exit(1);
            }
            break;

        case 'e':
            if(optarg == "on"sv)
                equalize = true;
            else if(optarg == "off"sv)
                equalize = false;
            else
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected on or off.",
                    optarg, opt);
                std::exit(1);
            }
            break;

        case 's':
            if(optarg == "on"sv)
                surface = true;
            else if(optarg == "off"sv)
                surface = false;
            else
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected on or off.",
                    optarg, opt);
                std::exit(1);
            }
            break;

        case 'l':
            if(optarg == "none"sv)
                limit = 0.0;
            else
            {
                limit = std::stod(std::string{optarg}, &endpos);
                if(endpos != optarg.size() || limit < MinLimit || limit > MaxLimit)
                {
                    fmt::println(std::cerr,
                        "\nError: Got unexpected value \"{}\" for option -{:c}, expected between {:.0f} to {:.0f}.",
                        optarg, opt, MinLimit, MaxLimit);
                    std::exit(1);
                }
            }
            break;

        case 'w':
            truncSize = static_cast<unsigned>(std::stoul(std::string{optarg}, &endpos, 10));
            if(endpos != optarg.size() || truncSize < MinTruncSize || truncSize > MaxTruncSize)
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected between {} to {}.",
                    optarg, opt, MinTruncSize, MaxTruncSize);
                std::exit(1);
            }
            break;

        case 'd':
            if(optarg == "dataset"sv)
                model = HM_Dataset;
            else if(optarg == "sphere"sv)
                model = HM_Sphere;
            else
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected dataset or sphere.",
                    optarg, opt);
                std::exit(1);
            }
            break;

        case 'c':
            radius = std::stod(std::string{optarg}, &endpos);
            if(endpos != optarg.size() || radius < MinCustomRadius || radius > MaxCustomRadius)
            {
                fmt::println(std::cerr,
                    "\nError: Got unexpected value \"{}\" for option -{:c}, expected between {:.2f} to {:.2f}.",
                    optarg, opt, MinCustomRadius, MaxCustomRadius);
                std::exit(1);
            }
            break;

        case 'i':
            inName = optarg;
            break;

        case 'o':
            outName = optarg;
            break;

        case 'h':
            PrintHelp(arg0, std::cout);
            std::exit(0);

        default: /* '?' */
            PrintHelp(arg0, std::cerr);
            std::exit(1);
        }
    }

    const auto ret = ProcessDefinition(inName, outRate, chanMode, farfield, numThreads, fftSize,
        equalize, surface, limit, truncSize, model, radius, outName);
    if(!ret) return -1;
    fmt::println("Operation completed.");

    return 0;
}

} /* namespace */

auto main(int const argc, char**const argv) -> int
{
    auto args = std::vector<al::zstring_view>(gsl::narrow<unsigned>(argc));
    std::copy_n(argv, args.size(), args.begin());
    return main(std::span{args});
}
