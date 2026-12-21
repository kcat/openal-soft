
#include "config.h"

#include "core/hrtf_loader.hpp"

#if HAVE_CXXMODULES
import common.std;
import common.stdext;

import core.hrtf;
import core.hrtfstore;
import core.logging;
import core.mixer.hrtfdefs;
import fmtlib;
import gsl;
import opthelpers;
#include "opthelper_macros.hpp"

#else

#include <algorithm>
#include <bit>
#include <cstdint>
#include <istream>
#include <iterator>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "alformat.hpp"
#include "core/hrtf.hpp"
#include "core/hrtfstore.hpp"
#include "core/mixer/hrtfdefs.hpp"
#include "fmt/format.h"
#include "fmt/ranges.h"
#include "gsl/gsl"
#include "logging.h"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif


namespace {

using namespace std::string_view_literals;

/* Data set limits must be the same as or more flexible than those defined in
 * the makemhr utility.
 */
constexpr auto MinFdCount = 1u;
constexpr auto MaxFdCount = 16u;

constexpr auto MinFdDistance = 50u;
constexpr auto MaxFdDistance = 2500u;

constexpr auto MinEvCount = 5u;
constexpr auto MaxEvCount = 181u;

constexpr auto MinAzCount = 1u;
constexpr auto MaxAzCount = 255u;

static_assert(MaxHrirDelay*HrirDelayFracOne < 256, "MaxHrirDelay or HrirDelayFracOne too large");

constexpr auto HeaderMarkerSize = 8_uz;
[[nodiscard]] constexpr auto GetMarker00Name() noexcept { return "MinPHR00"sv; }
[[nodiscard]] constexpr auto GetMarker01Name() noexcept { return "MinPHR01"sv; }
[[nodiscard]] constexpr auto GetMarker02Name() noexcept { return "MinPHR02"sv; }
[[nodiscard]] constexpr auto GetMarker03Name() noexcept { return "MinPHR03"sv; }

static_assert(GetMarker00Name().size() == HeaderMarkerSize);
static_assert(GetMarker01Name().size() == HeaderMarkerSize);
static_assert(GetMarker02Name().size() == HeaderMarkerSize);
static_assert(GetMarker03Name().size() == HeaderMarkerSize);


auto CreateHrtfStore(std::uint32_t const rate, std::uint8_t const irSize,
    std::span<HrtfStore::Field const> const fields,
    std::span<HrtfStore::Elevation const> const elevs, std::span<HrirArray const> const coeffs,
    std::span<u8x2 const> const delays) -> std::unique_ptr<HrtfStore>
{
    static_assert(16 <= alignof(HrtfStore));
    static_assert(alignof(HrtfStore::Field) <= alignof(HrtfStore));
    static_assert(alignof(HrtfStore::Elevation) <= alignof(HrtfStore::Field));

    if(rate > MaxHrtfSampleRate)
        throw std::runtime_error{al::format("Sample rate is too large (max: {}hz)",
            MaxHrtfSampleRate)};

    auto const irCount = std::size_t{elevs.back().azCount} + elevs.back().irOffset;
    auto total = sizeof(HrtfStore);
    total  = RoundFromZero(total, alignof(HrtfStore::Field)); /* Align for field infos */
    total += fields.size_bytes();
    total  = RoundFromZero(total, alignof(HrtfStore::Elevation)); /* Align for elevation infos */
    total += elevs.size_bytes();
    total  = RoundFromZero(total, 16); /* Align for coefficients using SIMD */
    total += coeffs.size_bytes();
    total += delays.size_bytes();

    static constexpr auto AlignVal = std::align_val_t{alignof(HrtfStore)};
    auto Hrtf = std::unique_ptr<HrtfStore>{::new(::operator new[](total, AlignVal)) HrtfStore{}};
    Hrtf->mRef.store(1u, std::memory_order_relaxed);
    Hrtf->mSampleRate = rate & 0xff'ff'ffu;
    Hrtf->mIrSize = irSize;

    /* NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
     * Set up pointers to storage following the main HRTF struct.
     */
    const auto storage = std::span{reinterpret_cast<char*>(std::to_address(Hrtf)), total};
    const auto base = storage.begin();
    auto storeiter = base;
    std::advance(storeiter, sizeof(HrtfStore));

    auto field_ = std::span{reinterpret_cast<HrtfStore::Field*>(std::to_address(storeiter)),
        fields.size()};
    std::advance(storeiter, fields.size_bytes());

    static_assert(alignof(HrtfStore::Field) >= alignof(HrtfStore::Elevation));
    auto elev_ = std::span{reinterpret_cast<HrtfStore::Elevation*>(std::to_address(storeiter)),
        elevs.size()};
    std::advance(storeiter, elevs.size_bytes());

    storeiter = RoundFromZero(storeiter-base, 16)+base; /* Align for coefficients using SIMD */
    auto coeffs_ = std::span{reinterpret_cast<HrirArray*>(std::to_address(storeiter)), irCount};
    std::advance(storeiter, coeffs.size_bytes());

    auto delays_ = std::span{reinterpret_cast<u8x2*>(std::to_address(storeiter)), irCount};
    std::advance(storeiter, delays.size_bytes());
    /* NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast) */

    if(std::cmp_not_equal(std::distance(base, storeiter), total))
        throw std::runtime_error{"HrtfStore allocation size mismatch"};

    /* Copy input data to storage. */
    std::ranges::uninitialized_copy(fields, field_);
    std::ranges::uninitialized_copy(elevs, elev_);
    std::ranges::uninitialized_copy(coeffs, coeffs_);
    std::ranges::uninitialized_copy(delays, delays_);

    /* Finally, assign the storage pointers. */
    Hrtf->mFields = field_;
    Hrtf->mElev = elev_;
    Hrtf->mCoeffs = coeffs_;
    Hrtf->mDelays = delays_;

    return Hrtf;
}

void MirrorLeftHrirs(std::span<HrtfStore::Elevation const> const elevs,
    std::span<HrirArray> coeffs, std::span<u8x2> delays)
{
    for(const auto &elev : elevs)
    {
        const auto evoffset = std::size_t{elev.irOffset};
        const auto azcount = std::size_t{elev.azCount};
        for(const auto j : std::views::iota(0_uz, azcount))
        {
            const auto lidx = evoffset + j;
            const auto ridx = evoffset + ((azcount-j) % azcount);

            std::ranges::copy(coeffs[lidx] | std::views::elements<0>,
                (coeffs[ridx] | std::views::elements<1>).begin());
            delays[ridx][1] = delays[lidx][0];
        }
    }
}


template<size_t num_bits, typename T>
constexpr auto fixsign(T value) noexcept -> T
{
    if constexpr(std::is_signed_v<T> && num_bits < sizeof(T)*8)
    {
        constexpr auto signbit = gsl::narrow<T>(1u << (num_bits-1));
        return gsl::narrow<T>((value^signbit) - signbit);
    }
    else
        return value;
}

template<typename T, size_t num_bits=sizeof(T)*8>
auto readle(std::istream& data) -> T
{
    static_assert((num_bits&7) == 0, "num_bits must be a multiple of 8");
    static_assert(num_bits <= sizeof(T)*8, "num_bits is too large for the type");

    alignas(T) auto ret = std::array<char,sizeof(T)>{};
    if(!data.read(ret.data(), num_bits/8))
        return static_cast<T>(std::istream::traits_type::eof());
    if constexpr(std::endian::native == std::endian::big)
        std::reverse(ret.begin(), ret.end());

    return fixsign<num_bits>(std::bit_cast<T>(ret));
}

template<>
auto readle<std::uint8_t,8>(std::istream &data) -> std::uint8_t
{ return static_cast<std::uint8_t>(data.get()); }


auto LoadHrtf00(std::istream &data) -> std::unique_ptr<HrtfStore>
{
    const auto rate = readle<std::uint32_t>(data);
    const auto irCount = readle<std::uint16_t>(data);
    const auto irSize = readle<std::uint16_t>(data);
    const auto evCount = readle<std::uint8_t>(data);
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    if(irSize < MinIrLength || irSize > HrirLength)
    {
        throw std::runtime_error{al::format("Unsupported HRIR size, irSize={} ({} to {})", irSize,
            MinIrLength, HrirLength)};
    }
    if(evCount < MinEvCount || evCount > MaxEvCount)
    {
        throw std::runtime_error{al::format("Unsupported elevation count: evCount={} ({} to {})",
            evCount, MinEvCount, MaxEvCount)};
    }

    auto elevs = std::vector<HrtfStore::Elevation>(evCount);
    std::ranges::generate(elevs | std::views::transform(&HrtfStore::Elevation::irOffset),
        [&data] { return readle<std::uint16_t>(data); });
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    for(size_t i{1};i < evCount;i++)
    {
        if(elevs[i].irOffset <= elevs[i-1].irOffset)
        {
            throw std::runtime_error{al::format("Invalid evOffset: evOffset[{}]={} (last={})", i,
                elevs[i].irOffset, elevs[i-1].irOffset)};
        }
    }
    if(irCount <= elevs.back().irOffset)
    {
        throw std::runtime_error{al::format("Invalid evOffset: evOffset[{}]={} (irCount={})",
            elevs.size()-1, elevs.back().irOffset, irCount)};
    }

    for(size_t i{1};i < evCount;i++)
    {
        elevs[i-1].azCount = gsl::narrow<std::uint16_t>(elevs[i].irOffset - elevs[i-1].irOffset);
        if(elevs[i-1].azCount < MinAzCount || elevs[i-1].azCount > MaxAzCount)
        {
            throw std::runtime_error{al::format(
                "Unsupported azimuth count: azCount[{}]={} ({} to {})", i-1, elevs[i-1].azCount,
                MinAzCount, MaxAzCount)};
        }
    }
    if(al::ckd_sub(&elevs.back().azCount, irCount, elevs.back().irOffset))
    {
        throw std::runtime_error{al::format("Overflow: {} - {} = {}", irCount,
            elevs.back().irOffset, elevs.back().azCount)};
    }
    if(elevs.back().azCount < MinAzCount or elevs.back().azCount > MaxAzCount)
    {
        throw std::runtime_error{al::format(
            "Unsupported azimuth count: azCount[{}]={} ({} to {})", elevs.size()-1,
            elevs.back().azCount, MinAzCount, MaxAzCount)};
    }

    auto coeffs = std::vector(irCount, HrirArray{});
    auto delays = std::vector(irCount, u8x2{});
    std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
    {
        std::ranges::generate(hrir | std::views::take(irSize) | std::views::elements<0>,
            [&data]{ return gsl::narrow_cast<float>(readle<int16_t>(data)) / 32768.0f; });
    });
    std::ranges::generate(delays | std::views::elements<0>,
        [&data]{ return readle<std::uint8_t>(data); });
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    for(size_t i{0};i < irCount;i++)
    {
        if(delays[i][0] > MaxHrirDelay)
        {
            throw std::runtime_error{al::format("Invalid delays[{}]: {} ({})", i, delays[i][0],
                MaxHrirDelay)};
        }
        delays[i][0] <<= HrirDelayFracBits;
    }

    /* Mirror the left ear responses to the right ear. */
    MirrorLeftHrirs(elevs, coeffs, delays);

    const auto field = std::array{HrtfStore::Field{.distance=0.0f, .evCount=evCount}};
    return CreateHrtfStore(rate, gsl::narrow<std::uint8_t>(irSize), field, elevs, coeffs, delays);
}

auto LoadHrtf01(std::istream &data) -> std::unique_ptr<HrtfStore>
{
    const auto rate = readle<std::uint32_t>(data);
    const auto irSize = readle<std::uint8_t>(data);
    const auto evCount = readle<std::uint8_t>(data);
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    if(irSize < MinIrLength || irSize > HrirLength)
    {
        throw std::runtime_error{al::format("Unsupported HRIR size, irSize={} ({} to {})", irSize,
            MinIrLength, HrirLength)};
    }
    if(evCount < MinEvCount || evCount > MaxEvCount)
    {
        throw std::runtime_error{al::format("Unsupported elevation count: evCount={} ({} to {})",
            evCount, MinEvCount, MaxEvCount)};
    }

    auto elevs = std::vector<HrtfStore::Elevation>(evCount);
    std::ranges::generate(elevs | std::views::transform(&HrtfStore::Elevation::azCount),
        [&data] { return readle<std::uint8_t>(data); });
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    for(size_t i{0};i < evCount;++i)
    {
        if(elevs[i].azCount < MinAzCount || elevs[i].azCount > MaxAzCount)
        {
            throw std::runtime_error{al::format(
                "Unsupported azimuth count: azCount[{}]={} ({} to {})", i, elevs[i].azCount,
                MinAzCount, MaxAzCount)};
        }
    }

    elevs[0].irOffset = 0;
    for(size_t i{1};i < evCount;i++)
    {
        if(al::ckd_add(&elevs[i].irOffset, elevs[i-1].irOffset, elevs[i-1].azCount))
            throw std::runtime_error{al::format("irCount overflow with elevation {}: {} + {}", i,
                elevs[i-1].irOffset, elevs[i-1].azCount)};
    }
    auto const irCount = unsigned{elevs.back().irOffset} + elevs.back().azCount;

    auto coeffs = std::vector(irCount, HrirArray{});
    auto delays = std::vector(irCount, u8x2{});
    std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
    {
        std::ranges::generate(hrir | std::views::take(irSize) | std::views::elements<0>,
            [&data]{ return gsl::narrow_cast<float>(readle<int16_t>(data)) / 32768.0f; });
    });
    std::ranges::generate(delays | std::views::elements<0>,
        [&data] { return readle<std::uint8_t>(data); });
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    for(size_t i{0};i < irCount;i++)
    {
        if(delays[i][0] > MaxHrirDelay)
        {
            throw std::runtime_error{al::format("Invalid delays[{}]: {} ({})", i, delays[i][0],
                MaxHrirDelay)};
        }
        delays[i][0] <<= HrirDelayFracBits;
    }

    /* Mirror the left ear responses to the right ear. */
    MirrorLeftHrirs(elevs, coeffs, delays);

    const auto field = std::array{HrtfStore::Field{.distance=0.0f, .evCount=evCount}};
    return CreateHrtfStore(rate, irSize, field, elevs, coeffs, delays);
}

auto LoadHrtf02(std::istream &data) -> std::unique_ptr<HrtfStore>
{
    enum class SampleType : std::uint8_t {
        S16 = 0,
        S24 = 1,
    };
    enum class ChannelType : std::uint8_t {
        LeftOnly = 0,
        LeftRight = 1,
    };

    const auto rate = readle<std::uint32_t>(data);
    const auto sampleType = SampleType{readle<std::uint8_t>(data)};
    const auto channelType = ChannelType{readle<std::uint8_t>(data)};
    const auto irSize = readle<std::uint8_t>(data);
    const auto fdCount = readle<std::uint8_t>(data);
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    if(sampleType > SampleType::S24)
        throw std::runtime_error{al::format("Unsupported sample type: {}",
            al::to_underlying(sampleType))};
    if(channelType > ChannelType::LeftRight)
        throw std::runtime_error{al::format("Unsupported channel type: {}",
            al::to_underlying(channelType))};

    if(irSize < MinIrLength || irSize > HrirLength)
    {
        throw std::runtime_error{al::format("Unsupported HRIR size, irSize={} ({} to {})", irSize,
            MinIrLength, HrirLength)};
    }
    if(fdCount < 1 || fdCount > MaxFdCount)
    {
        throw std::runtime_error{al::format(
            "Unsupported number of field-depths: fdCount={} ({} to {})", fdCount, MinFdCount,
            MaxFdCount)};
    }

    auto fields = std::vector<HrtfStore::Field>(fdCount);
    auto elevs = std::vector<HrtfStore::Elevation>{};
    for(size_t f{0};f < fdCount;f++)
    {
        const auto distance = readle<std::uint16_t>(data);
        const auto evCount = readle<std::uint8_t>(data);
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        if(distance < MinFdDistance || distance > MaxFdDistance)
        {
            throw std::runtime_error{al::format(
                "Unsupported field distance[{}]={} ({} to {} millimeters)", f, distance,
                MinFdDistance, MaxFdDistance)};
        }
        if(evCount < MinEvCount || evCount > MaxEvCount)
        {
            throw std::runtime_error{al::format(
                "Unsupported elevation count: evCount[{}]={} ({} to {})", f, evCount, MinEvCount,
                MaxEvCount)};
        }

        fields[f].distance = gsl::narrow_cast<float>(distance) / 1000.0f;
        fields[f].evCount = evCount;
        if(f > 0 && !(fields[f].distance > fields[f-1].distance))
        {
            throw std::runtime_error{al::format(
                "Field distance[{}] is not after previous ({} > {})", f, fields[f].distance,
                fields[f-1].distance)};
        }

        const auto ebase = elevs.size();
        elevs.resize(ebase + evCount);

        const auto new_azs = elevs | std::views::transform(&HrtfStore::Elevation::azCount)
            | std::views::drop(ebase);
        std::ranges::generate(new_azs, [&data] { return readle<std::uint8_t>(data); });
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        const auto invazi = std::ranges::find_if_not(new_azs, [](const auto &azi) noexcept
        { return azi >= MinAzCount && azi <= MaxAzCount; });
        if(invazi != new_azs.end())
        {
            const auto idx = std::distance(new_azs.begin(), invazi);
            throw std::runtime_error{al::format(
                "Unsupported azimuth count: azCount[{}][{}]={} ({} to {})", f, idx, *invazi,
                MinAzCount, MaxAzCount)};
        }
    }

    elevs[0].irOffset = 0;
    std::partial_sum(elevs.cbegin(), elevs.cend(), elevs.begin(),
        [](HrtfStore::Elevation const& last, HrtfStore::Elevation const& cur)->HrtfStore::Elevation
    {
        auto next = cur;
        if(al::ckd_add(&next.irOffset, last.azCount, last.irOffset))
            throw std::runtime_error{al::format("irCount overflow: {} + {}", last.azCount,
                last.irOffset)};
        return next;
    });
    auto const irTotal = unsigned{elevs.back().azCount} + elevs.back().irOffset;

    auto coeffs = std::vector(irTotal, HrirArray{});
    auto delays = std::vector(irTotal, u8x2{});
    if(channelType == ChannelType::LeftOnly)
    {
        if(sampleType == SampleType::S16)
        {
            std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
            {
                std::ranges::generate(hrir | std::views::take(irSize) | std::views::elements<0>,
                    [&data]{ return gsl::narrow_cast<float>(readle<int16_t>(data)) / 32768.0f; });
            });
        }
        else if(sampleType == SampleType::S24)
        {
            std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
            {
                std::ranges::generate(hrir | std::views::take(irSize) | std::views::elements<0>,
                    [&data]{ return gsl::narrow_cast<float>(readle<int,24>(data)) / 8388608.0f; });
            });
        }

        const auto ldelays = delays | std::views::elements<0>;
        std::ranges::generate(ldelays, [&data]{ return readle<std::uint8_t>(data); });
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        auto const invdelay = std::ranges::find_if(ldelays, [](std::uint8_t const delay) noexcept
        { return delay > MaxHrirDelay; });
        if(invdelay != ldelays.end())
        {
            const auto idx = std::distance(ldelays.begin(), invdelay);
            throw std::runtime_error{al::format("Invalid delays[{}][0]: {} > {}", idx, *invdelay,
                MaxHrirDelay)};
        }

        std::ranges::transform(ldelays, ldelays.begin(), [](std::uint8_t const delay)
        { return gsl::narrow<std::uint8_t>(delay << HrirDelayFracBits); });

        /* Mirror the left ear responses to the right ear. */
        MirrorLeftHrirs(elevs, coeffs, delays);
    }
    else if(channelType == ChannelType::LeftRight)
    {
        if(sampleType == SampleType::S16)
        {
            std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
            {
                std::ranges::generate(hrir | std::views::take(irSize) | std::views::join,
                    [&data]{ return gsl::narrow_cast<float>(readle<int16_t>(data)) / 32768.0f; });
            });
        }
        else if(sampleType == SampleType::S24)
        {
            std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
            {
                std::ranges::generate(hrir | std::views::take(irSize) | std::views::join,
                    [&data]{ return gsl::narrow_cast<float>(readle<int,24>(data)) / 8388608.0f; });
            });
        }

        const auto joined_delays = delays | std::views::join;
        std::ranges::generate(joined_delays, [&data]{ return readle<std::uint8_t>(data); });
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        auto const invdelay = std::ranges::find_if(joined_delays, [](std::uint8_t const delay)
        { return delay > MaxHrirDelay; });
        if(invdelay != joined_delays.end())
        {
            const auto idx = std::distance(joined_delays.begin(), invdelay);
            throw std::runtime_error{al::format("Invalid delays[{}][{}]: {} > {}", idx>>1, idx&1,
                *invdelay, MaxHrirDelay)};
        }

        std::ranges::transform(joined_delays, joined_delays.begin(), [](std::uint8_t const delay)
        { return gsl::narrow<std::uint8_t>(delay << HrirDelayFracBits); });
    }

    if(fields.size() > 1)
    {
        auto fields_ = std::vector<HrtfStore::Field>(fields.size());
        auto elevs_ = std::vector<HrtfStore::Elevation>(elevs.size());
        auto coeffs_ = std::vector<HrirArray>(coeffs.size());
        auto delays_ = std::vector<u8x2>(delays.size());

        /* Simple reverse for the per-field elements. */
        std::ranges::reverse_copy(fields, fields_.begin());

        /* Each field has a group of elevations, which each have an azimuth
         * count. Reverse the order of the groups, keeping the relative order
         * of per-group azimuth counts.
         */
        auto elevs_end = elevs_.end();
        std::ignore = std::accumulate(fields.cbegin(), fields.cend(), ptrdiff_t{0},
            [&elevs,&elevs_end](const ptrdiff_t ebase, const HrtfStore::Field &field) -> ptrdiff_t
        {
            elevs_end = std::ranges::copy_backward(elevs | std::views::drop(ebase)
                | std::views::take(field.evCount), elevs_end).out;
            return ebase + field.evCount;
        });
        assert_check(elevs_.begin() == elevs_end);

        /* Reestablish the IR offset for each elevation index, given the new
         * ordering of elevations.
         */
        elevs_[0].irOffset = 0;
        std::partial_sum(elevs_.cbegin(), elevs_.cend(), elevs_.begin(),
            [](const HrtfStore::Elevation &last, const HrtfStore::Elevation &cur)
                -> HrtfStore::Elevation
        {
            auto next = cur;
            if(al::ckd_add(&next.irOffset, last.azCount, last.irOffset))
                throw std::runtime_error{al::format("irCount overflow: {} + {}", last.azCount,
                    last.irOffset)};
            return next;
        });

        /* Reverse the order of each field's group of IRs. */
        auto coeffs_end = coeffs_.end();
        auto delays_end = delays_.end();
        std::ignore = std::accumulate(fields.cbegin(), fields.cend(), ptrdiff_t{0},
            [&elevs,&coeffs,&delays,&coeffs_end,&delays_end](const ptrdiff_t ebase,
                const HrtfStore::Field &field) -> ptrdiff_t
        {
            auto accum_az = [](const ptrdiff_t count, const HrtfStore::Elevation &elev) noexcept
                -> ptrdiff_t { return count + elev.azCount; };
            const auto elev_mid = elevs.cbegin() + ebase;
            const auto abase = std::accumulate(elevs.cbegin(), elev_mid, ptrdiff_t{0}, accum_az);
            const auto num_azs = std::accumulate(elev_mid, elev_mid + field.evCount,
                ptrdiff_t{0}, accum_az);

            coeffs_end = std::ranges::copy_backward(coeffs | std::views::drop(abase)
                | std::views::take(num_azs), coeffs_end).out;
            delays_end = std::ranges::copy_backward(delays | std::views::drop(abase)
                | std::views::take(num_azs), delays_end).out;

            return ebase + field.evCount;
        });
        assert_check(coeffs_.begin() == coeffs_end);
        assert_check(delays_.begin() == delays_end);

        fields = std::move(fields_);
        elevs = std::move(elevs_);
        coeffs = std::move(coeffs_);
        delays = std::move(delays_);
    }

    return CreateHrtfStore(rate, irSize, fields, elevs, coeffs, delays);
}

auto LoadHrtf03(std::istream &data) -> std::unique_ptr<HrtfStore>
{
    enum class ChannelType : std::uint8_t {
        LeftOnly = 0,
        LeftRight = 1,
    };

    const auto rate = readle<std::uint32_t>(data);
    const auto channelType = ChannelType{readle<std::uint8_t>(data)};
    const auto irSize = readle<std::uint8_t>(data);
    const auto fdCount = readle<std::uint8_t>(data);
    if(!data || data.eof())
        throw std::runtime_error{"Premature end of file"};

    if(channelType > ChannelType::LeftRight)
        throw std::runtime_error{al::format("Unsupported channel type: {}",
            al::to_underlying(channelType))};

    if(irSize < MinIrLength || irSize > HrirLength)
    {
        throw std::runtime_error{al::format("Unsupported HRIR size, irSize={} ({} to {})", irSize,
            MinIrLength, HrirLength)};
    }
    if(fdCount < 1 || fdCount > MaxFdCount)
    {
        throw std::runtime_error{al::format(
            "Unsupported number of field-depths: fdCount={} ({} to {})", fdCount, MinFdCount,
            MaxFdCount)};
    }

    auto fields = std::vector<HrtfStore::Field>(fdCount);
    auto elevs = std::vector<HrtfStore::Elevation>{};
    for(size_t f{0};f < fdCount;f++)
    {
        const auto distance = readle<std::uint16_t>(data);
        const auto evCount = readle<std::uint8_t>(data);
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        if(distance < MinFdDistance || distance > MaxFdDistance)
        {
            throw std::runtime_error{al::format(
                "Unsupported field distance[{}]={} ({} to {} millimeters)", f, distance,
                MinFdDistance, MaxFdDistance)};
        }
        if(evCount < MinEvCount || evCount > MaxEvCount)
        {
            throw std::runtime_error{al::format(
                "Unsupported elevation count: evCount[{}]={} ({} to {})", f, evCount, MinEvCount,
                MaxEvCount)};
        }

        fields[f].distance = gsl::narrow_cast<float>(distance) / 1000.0f;
        fields[f].evCount = evCount;
        if(f > 0 && !(fields[f].distance < fields[f-1].distance))
        {
            throw std::runtime_error{al::format(
                "Field distance[{}] is not before previous ({} < {})", f, fields[f].distance,
                fields[f-1].distance)};
        }

        const auto ebase = elevs.size();
        elevs.resize(ebase + evCount);

        const auto new_azs = elevs | std::views::transform(&HrtfStore::Elevation::azCount)
            | std::views::drop(ebase);
        std::ranges::generate(new_azs, [&data] { return readle<std::uint8_t>(data); });
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        const auto invazi = std::ranges::find_if_not(new_azs, [](const auto &azi) noexcept
        { return azi >= MinAzCount && azi <= MaxAzCount; });
        if(invazi != new_azs.end())
        {
            const auto idx = std::distance(new_azs.begin(), invazi);
            throw std::runtime_error{al::format(
                "Unsupported azimuth count: azCount[{}][{}]={} ({} to {})", f, idx, *invazi,
                MinAzCount, MaxAzCount)};
        }
    }

    elevs[0].irOffset = 0;
    std::partial_sum(elevs.cbegin(), elevs.cend(), elevs.begin(),
        [](const HrtfStore::Elevation &last, const HrtfStore::Elevation &cur)->HrtfStore::Elevation
    {
        auto next = cur;
        if(al::ckd_add(&next.irOffset, last.azCount, last.irOffset))
            throw std::runtime_error{al::format("irCount overflow: {} + {}", last.azCount,
                last.irOffset)};
        return next;
    });
    auto const irTotal = unsigned{elevs.back().azCount} + elevs.back().irOffset;

    auto coeffs = std::vector(irTotal, HrirArray{});
    auto delays = std::vector(irTotal, u8x2{});
    if(channelType == ChannelType::LeftOnly)
    {
        std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
        {
            std::ranges::generate(hrir | std::views::take(irSize) | std::views::elements<0>,
                [&data]{ return gsl::narrow_cast<float>(readle<int,24>(data)) / 8388608.0f; });
        });

        const auto ldelays = delays | std::views::elements<0>;
        std::ranges::generate(ldelays, [&data]{ return readle<std::uint8_t>(data); });
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        auto const invdelay = std::ranges::find_if(ldelays, [](std::uint8_t const delay) noexcept
        { return delay > MaxHrirDelay<<HrirDelayFracBits; });
        if(invdelay != ldelays.end())
        {
            const auto idx = std::distance(ldelays.begin(), invdelay);
            throw std::runtime_error{al::format("Invalid delays[{}][0]: {:f} > {}", idx,
                gsl::narrow_cast<float>(*invdelay)/float{HrirDelayFracOne}, MaxHrirDelay)};
        }

        /* Mirror the left ear responses to the right ear. */
        MirrorLeftHrirs(elevs, coeffs, delays);
    }
    else if(channelType == ChannelType::LeftRight)
    {
        std::ranges::for_each(coeffs, [&data, irSize](HrirSpan hrir)
        {
            std::ranges::generate(hrir | std::views::take(irSize) | std::views::join,
                [&data]{ return gsl::narrow_cast<float>(readle<int,24>(data)) / 8388608.0f; });
        });

        const auto joined_delays = delays | std::views::join;
        std::ranges::generate(joined_delays, [&data]{ return readle<std::uint8_t>(data); });
        if(!data || data.eof())
            throw std::runtime_error{"Premature end of file"};

        auto const invdelay = std::ranges::find_if(joined_delays, [](std::uint8_t const delay)
        { return delay > MaxHrirDelay<<HrirDelayFracBits; });
        if(invdelay != joined_delays.end())
        {
            const auto idx = std::distance(joined_delays.begin(), invdelay);
            throw std::runtime_error{al::format("Invalid delays[{}][{}]: {:f} ({})", idx>>1,
                idx&1, gsl::narrow_cast<float>(*invdelay) / float{HrirDelayFracOne},
                MaxHrirDelay)};
        }
    }

    return CreateHrtfStore(rate, irSize, fields, elevs, coeffs, delays);
}

} // namespace

auto LoadHrtf(std::istream &stream) -> std::unique_ptr<HrtfStore>
{
    auto magic = std::array<char,HeaderMarkerSize>{};
    stream.read(magic.data(), magic.size());
    if(stream.gcount() < std::streamsize{magic.size()})
        throw std::runtime_error{al::format("Data is too short ({} bytes)", stream.gcount())};
    if(std::ranges::equal(GetMarker03Name(), magic))
    {
        TRACE("Detected data set format v3");
        return LoadHrtf03(stream);
    }
    if(std::ranges::equal(GetMarker02Name(), magic))
    {
        TRACE("Detected data set format v2");
        return LoadHrtf02(stream);
    }
    if(std::ranges::equal(GetMarker01Name(), magic))
    {
        TRACE("Detected data set format v1");
        return LoadHrtf01(stream);
    }
    if(std::ranges::equal(GetMarker00Name(), magic))
    {
        TRACE("Detected data set format v0");
        return LoadHrtf00(stream);
    }
    throw std::runtime_error{fmt::format("Invalid header: {::#04X}",
        std::as_bytes(std::span{magic}))};
}
