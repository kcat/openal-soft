/**
 * OpenAL cross platform audio library
 * Copyright (C) 1999-2007 by authors.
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

#include "alc/inprogext.h"
#include "direct_defs.h"

#if HAVE_CXXMODULES
import common.std;
import common.stdext;
import openal;
#include "openal_apientry.h"

import al.iface;
import alc.context;
import alc.device;
import almalloc;
import core.except;
import core.logging;
import gsl;
import opthelpers;

#else

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <ranges>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "AL/al.h"
#include "AL/alext.h"

#include "al/filter.h"
#include "alc/context.hpp"
#include "alc/device.h"
#include "almalloc.hpp"
#include "core/except.hpp"
#include "core/logging.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif


namespace {
    enum class LowpassParam : ALenum {
        Gain = AL_LOWPASS_GAIN,
        GainHF = AL_LOWPASS_GAINHF,
    };
    enum class HighpassParam : ALenum {
        Gain = AL_HIGHPASS_GAIN,
        GainLF = AL_HIGHPASS_GAINLF,
    };
    enum class BandpassParam : ALenum {
        Gain = AL_BANDPASS_GAIN,
        GainLF = AL_BANDPASS_GAINLF,
        GainHF = AL_BANDPASS_GAINHF,
    };

    [[nodiscard]] constexpr
    auto NumValsByProp(LowpassParam const param) noexcept -> unsigned
    {
        switch(param)
        {
        case LowpassParam::Gain:
        case LowpassParam::GainHF:
            return 1;
        }
        return 0;
    }
    [[nodiscard]] constexpr
    auto NumValsByProp(HighpassParam const param) noexcept -> unsigned
    {
        switch(param)
        {
        case HighpassParam::Gain:
        case HighpassParam::GainLF:
            return 1;
        }
        return 0;
    }
    [[nodiscard]] constexpr
    auto NumValsByProp(BandpassParam const param) noexcept -> unsigned
    {
        switch(param)
        {
        case BandpassParam::Gain:
        case BandpassParam::GainLF:
        case BandpassParam::GainHF:
            return 1;
        }
        return 0;
    }

    [[nodiscard]] constexpr
    auto span_from(auto*const vals, std::optional<std::size_t> const& count, auto const param)
        noexcept
    {
        return std::span{vals, count.value_or(
            al::assign_result{[param]{ return NumValsByProp(param); }})};
    }

    template<typename T> [[nodiscard]] constexpr
    auto GetSizeChecker(al::Context& context, ALenum const prop, std::span<T> const values)
    {
        return [=,&context](std::size_t const expect) -> void
        {
            if(values.size() >= expect) [[likely]] return;
            context.throw_error(AL_INVALID_ENUM, "Property {:#04x} expects {} value{}, got {}",
                as_unsigned(prop), expect, (expect==1) ? "" : "s", values.size());
        };
    }
}

/* Null filter parameter handlers */
template<>
auto FilterTable<NullFilterTable>::SetParam(al::Context& context, al::Filter&, ALenum const param, ALint const*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid null filter property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<NullFilterTable>::SetParam(al::Context& context, al::Filter&, ALenum const param, ALfloat const*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid null filter property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<NullFilterTable>::GetParam(al::Context& context, al::Filter const&, ALenum const param, ALint*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid null filter property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<NullFilterTable>::GetParam(al::Context& context, al::Filter const&, ALenum const param, ALfloat*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid null filter property {:#04x}", as_unsigned(param)); }

/* Lowpass parameter handlers */
template<>
auto FilterTable<LowpassFilterTable>::SetParam(al::Context& context, al::Filter&, ALenum const param, ALint const*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid low-pass integer property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<LowpassFilterTable>::SetParam(al::Context& context, al::Filter& filter,
    ALenum const param, ALfloat const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, LowpassParam{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(LowpassParam{param})
    {
    case LowpassParam::Gain:
        CheckSize(1);
        if(!(values[0] >= AL_LOWPASS_MIN_GAIN and values[0] <= AL_LOWPASS_MAX_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Low-pass gain {} out of range", values[0]);
        filter.mGain = values[0];
        return;

    case LowpassParam::GainHF:
        CheckSize(1);
        if(!(values[0] >= AL_LOWPASS_MIN_GAINHF and values[0] <= AL_LOWPASS_MAX_GAINHF))
            context.throw_error(AL_INVALID_VALUE, "Low-pass gainhf {} out of range", values[0]);
        filter.mGainHF = values[0];
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid low-pass float property {:#04x}",
        as_unsigned(param));
}
template<>
auto FilterTable<LowpassFilterTable>::GetParam(al::Context& context, al::Filter const&, ALenum const param, ALint*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid low-pass integer property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<LowpassFilterTable>::GetParam(al::Context& context, al::Filter const& filter,
    ALenum const param, ALfloat*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, LowpassParam{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(LowpassParam{param})
    {
    case LowpassParam::Gain: CheckSize(1); values[0] = filter.mGain; return;
    case LowpassParam::GainHF: CheckSize(1); values[0] = filter.mGainHF; return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid low-pass float property {:#04x}",
        as_unsigned(param));
}

/* Highpass parameter handlers */
template<>
auto FilterTable<HighpassFilterTable>::SetParam(al::Context& context, al::Filter&, ALenum const param, ALint const*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid high-pass integer property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<HighpassFilterTable>::SetParam(al::Context& context, al::Filter& filter,
    ALenum const param, ALfloat const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, HighpassParam{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(HighpassParam{param})
    {
    case HighpassParam::Gain:
        CheckSize(1);
        if(!(values[0] >= AL_HIGHPASS_MIN_GAIN and values[0] <= AL_HIGHPASS_MAX_GAIN))
            context.throw_error(AL_INVALID_VALUE, "High-pass gain {} out of range", values[0]);
        filter.mGain = values[0];
        return;

    case HighpassParam::GainLF:
        CheckSize(1);
        if(!(values[0] >= AL_HIGHPASS_MIN_GAINLF and values[0] <= AL_HIGHPASS_MAX_GAINLF))
            context.throw_error(AL_INVALID_VALUE, "High-pass gainlf {} out of range", values[0]);
        filter.mGainLF = values[0];
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid high-pass float property {:#04x}",
        as_unsigned(param));
}
template<>
auto FilterTable<HighpassFilterTable>::GetParam(al::Context& context, al::Filter const&, ALenum const param, ALint*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid high-pass integer property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<HighpassFilterTable>::GetParam(al::Context& context, al::Filter const& filter,
    ALenum const param, ALfloat*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, HighpassParam{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(HighpassParam{param})
    {
    case HighpassParam::Gain: CheckSize(1); values[0] = filter.mGain; return;
    case HighpassParam::GainLF: CheckSize(1); values[0] = filter.mGainLF; return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid high-pass float property {:#04x}",
        as_unsigned(param));
}

/* Bandpass parameter handlers */
template<>
auto FilterTable<BandpassFilterTable>::SetParam(al::Context& context, al::Filter&, ALenum const param, ALint const*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid band-pass integer property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<BandpassFilterTable>::SetParam(al::Context& context, al::Filter& filter,
    ALenum const param, ALfloat const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, BandpassParam{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(BandpassParam{param})
    {
    case BandpassParam::Gain:
        CheckSize(1);
        if(!(values[0] >= AL_BANDPASS_MIN_GAIN and values[0] <= AL_BANDPASS_MAX_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Band-pass gain {} out of range", values[0]);
        filter.mGain = values[0];
        return;

    case BandpassParam::GainLF:
        CheckSize(1);
        if(!(values[0] >= AL_BANDPASS_MIN_GAINLF and values[0] <= AL_BANDPASS_MAX_GAINLF))
            context.throw_error(AL_INVALID_VALUE, "Band-pass gainlf {} out of range", values[0]);
        filter.mGainLF = values[0];
        return;

    case BandpassParam::GainHF:
        CheckSize(1);
        if(!(values[0] >= AL_BANDPASS_MIN_GAINHF and values[0] <= AL_BANDPASS_MAX_GAINHF))
            context.throw_error(AL_INVALID_VALUE, "Band-pass gainhf {} out of range", values[0]);
        filter.mGainHF = values[0];
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid band-pass float property {:#04x}",
        as_unsigned(param));
}
template<>
auto FilterTable<BandpassFilterTable>::GetParam(al::Context& context, al::Filter const&, ALenum const param, ALint*, std::optional<std::size_t>) -> void
{ context.throw_error(AL_INVALID_ENUM, "Invalid band-pass integer property {:#04x}", as_unsigned(param)); }
template<>
auto FilterTable<BandpassFilterTable>::GetParam(al::Context& context, al::Filter const& filter,
    ALenum const param, ALfloat*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, BandpassParam{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(BandpassParam{param})
    {
    case BandpassParam::Gain: CheckSize(1); values[0] = filter.mGain; return;
    case BandpassParam::GainLF: CheckSize(1); values[0] = filter.mGainLF; return;
    case BandpassParam::GainHF: CheckSize(1); values[0] = filter.mGainHF; return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid band-pass float property {:#04x}",
        as_unsigned(param));
}


namespace {

using SubListAllocator = al::allocator<std::array<al::Filter,64>>;

enum class FilterParamI : ALenum {
    Type = AL_FILTER_TYPE,
};

[[nodiscard]] constexpr
auto NumValsByProp(FilterParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case FilterParamI::Type: return 1;
    }
    return 0;
}


void InitFilterParams(al::Filter& filter, ALenum const type)
{
    if(type == AL_FILTER_LOWPASS)
    {
        filter.mGain = AL_LOWPASS_DEFAULT_GAIN;
        filter.mGainHF = AL_LOWPASS_DEFAULT_GAINHF;
        filter.mHFReference = LowPassFreqRef;
        filter.mGainLF = 1.0f;
        filter.mLFReference = HighPassFreqRef;
        filter.mTypeVariant.emplace<LowpassFilterTable>();
    }
    else if(type == AL_FILTER_HIGHPASS)
    {
        filter.mGain = AL_HIGHPASS_DEFAULT_GAIN;
        filter.mGainHF = 1.0f;
        filter.mHFReference = LowPassFreqRef;
        filter.mGainLF = AL_HIGHPASS_DEFAULT_GAINLF;
        filter.mLFReference = HighPassFreqRef;
        filter.mTypeVariant.emplace<HighpassFilterTable>();
    }
    else if(type == AL_FILTER_BANDPASS)
    {
        filter.mGain = AL_BANDPASS_DEFAULT_GAIN;
        filter.mGainHF = AL_BANDPASS_DEFAULT_GAINHF;
        filter.mHFReference = LowPassFreqRef;
        filter.mGainLF = AL_BANDPASS_DEFAULT_GAINLF;
        filter.mLFReference = HighPassFreqRef;
        filter.mTypeVariant.emplace<BandpassFilterTable>();
    }
    else
    {
        filter.mGain = 1.0f;
        filter.mGainHF = 1.0f;
        filter.mHFReference = LowPassFreqRef;
        filter.mGainLF = 1.0f;
        filter.mLFReference = HighPassFreqRef;
        filter.mTypeVariant.emplace<NullFilterTable>();
    }
    filter.mType = type;
}

[[nodiscard]]
auto EnsureFilters(al::Device& device, std::size_t const needed) noexcept -> bool
try {
    auto count = std::accumulate(device.FilterList.cbegin(), device.FilterList.cend(), 0_uz,
        [](std::size_t const cur, const FilterSubList &sublist) noexcept -> std::size_t
        { return cur + as_unsigned(std::popcount(sublist.mFreeMask)); });

    while(needed > count)
    {
        if(device.FilterList.size() >= 1<<25) [[unlikely]]
            return false;

        auto sublist = FilterSubList{};
        sublist.mFilters = SubListAllocator{}.allocate(1);
        device.FilterList.emplace_back(std::move(sublist));
        count += std::tuple_size_v<SubListAllocator::value_type>;
    }
    return true;
}
catch(...) {
    return false;
}


[[nodiscard]]
auto AllocFilter(al::Device& device) noexcept -> gsl::not_null<al::Filter*>
{
    auto const sublist = std::ranges::find_if(device.FilterList,
        [](FilterSubList const& slist) { return slist.mFreeMask != 0; });
    auto const lidx = gsl::narrow_cast<ALuint>(std::distance(device.FilterList.begin(), sublist));
    auto const slidx = as_unsigned(std::countr_zero(sublist->mFreeMask));

    auto filter = gsl::make_not_null(std::construct_at(&(*sublist->mFilters)[slidx]));
    InitFilterParams(*filter, AL_FILTER_NULL);

    /* Add 1 to avoid filter ID 0. */
    filter->mId = ((lidx<<6) | slidx) + 1;

    sublist->mFreeMask &= ~(std::uint64_t{1} << slidx);

    return filter;
}

void FreeFilter(al::Device& device, al::Filter& filter)
{
    device.mFilterNames.erase(filter.mId);

    const auto id = filter.mId - 1;
    const auto lidx = id >> 6;
    const auto slidx = id & 0x3f;

    std::destroy_at(&filter);

    device.FilterList[lidx].mFreeMask |= std::uint64_t{1} << slidx;
}

[[nodiscard]]
auto LookupFilter(std::nothrow_t, al::Device const& device, ALuint const id) noexcept
    -> al::Filter*
{
    const auto lidx = (id-1) >> 6;
    const auto slidx = (id-1) & 0x3f;

    if(lidx >= device.FilterList.size()) [[unlikely]]
        return nullptr;
    auto &sublist = device.FilterList[lidx];
    if((sublist.mFreeMask & (std::uint64_t{1} << slidx)) != 0) [[unlikely]]
        return nullptr;
    return &(*sublist.mFilters)[slidx];
}

[[nodiscard]]
auto LookupFilter(al::Context& context, ALuint const id) -> al::Filter&
{
    if(auto *const filter = LookupFilter(std::nothrow, *context.mALDevice, id)) [[likely]]
        return *filter;
    context.throw_error(AL_INVALID_NAME, "Invalid filter ID {}", id);
}


void alGenFilters_(al::Context& context, ALsizei const n, ALuint*const filters) noexcept
try {
    if(n < 0)
        context.throw_error(AL_INVALID_VALUE, "Generating {} filters", n);
    if(n <= 0) [[unlikely]] return;

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    const auto fids = std::views::counted(filters, n);
    if(!EnsureFilters(device, fids.size()))
        context.throw_error(AL_OUT_OF_MEMORY, "Failed to allocate {} filter{}", n,
            (n==1) ? "" : "s");

    std::ranges::generate(fids, [&device]{ return AllocFilter(device)->mId; });
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alDeleteFilters_(al::Context& context, ALsizei const n, ALuint const*const filters) noexcept
try {
    if(n < 0)
        context.throw_error(AL_INVALID_VALUE, "Deleting {} filters", n);
    if(n <= 0) [[unlikely]] return;

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    /* First try to find any filters that are invalid. */
    const auto fids = std::views::counted(filters, n);
    std::ranges::for_each(fids, [&context](const ALuint fid)
    { if(fid != 0) std::ignore = LookupFilter(context, fid); });

    /* All good. Delete non-0 filter IDs. */
    std::ranges::for_each(fids, [&device](const ALuint fid)
    {
        if(auto *const filter = LookupFilter(std::nothrow, device, fid))
            FreeFilter(device, *filter);
    });
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

auto alIsFilter_(al::Context& context, ALuint const filter) noexcept -> ALboolean
{
    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};
    if(filter == 0 || LookupFilter(std::nothrow, device, filter) != nullptr)
        return AL_TRUE;
    return AL_FALSE;
}


void alFilterivzSOFT_(al::Context& context, ALuint const filter, ALenum const param,
    ALint const*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    auto& alfilt = LookupFilter(context, filter);
    switch(FilterParamI{param})
    {
    case FilterParamI::Type:
        CheckSize(1);
        if(!(values[0] == AL_FILTER_NULL || values[0] == AL_FILTER_LOWPASS
            || values[0] == AL_FILTER_HIGHPASS || values[0] == AL_FILTER_BANDPASS))
            context.throw_error(AL_INVALID_VALUE, "Invalid filter type {:#04x}",
                as_unsigned(values[0]));
        InitFilterParams(alfilt, values[0]);
        return;
    }

    /* Call the appropriate handler */
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.SetParam(context, alfilt, param, values.data(), values.size()); },
        alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alFilteri_(al::Context& context, ALuint const filter, ALenum const param, ALint const value)
    noexcept
{
    alFilterivzSOFT_(context, filter, param, &value, 1);
}

void alFilteriv_(al::Context& context, ALuint const filter, ALenum const param,
    ALint const*const values) noexcept
try {
    if(auto const count = NumValsByProp(FilterParamI{param}); count > 0)
        return alFilterivzSOFT_(context, filter, param, values, count);
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    /* Call the appropriate handler */
    auto& alfilt = LookupFilter(context, filter);
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.SetParam(context, alfilt, param, values, std::nullopt); }, alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alFilterfvzSOFT_(al::Context& context, ALuint const filter, ALenum const param,
    ALfloat const*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    auto& alfilt = LookupFilter(context, filter);
    /* Call the appropriate handler */
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.SetParam(context, alfilt, param, values.data(), values.size()); },
        alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alFilterf_(al::Context& context, ALuint const filter, ALenum const param, ALfloat const value)
    noexcept
{
    alFilterfvzSOFT_(context, filter, param, &value, 1);
}

void alFilterfv_(al::Context& context, ALuint const filter, ALenum const param,
    ALfloat const* values) noexcept
try {
    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    /* Call the appropriate handler */
    auto& alfilt = LookupFilter(context, filter);
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.SetParam(context, alfilt, param, values, std::nullopt); }, alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetFilterivzSOFT_(al::Context& context, ALuint const filter, ALenum const param,
    ALint*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    auto const& alfilt = LookupFilter(context, filter);
    switch(FilterParamI{param})
    {
    case FilterParamI::Type: CheckSize(1); values[0] = alfilt.mType; return;
    }

    /* Call the appropriate handler */
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.GetParam(context, alfilt, param, values.data(), values.size()); },
        alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetFilteri_(al::Context& context, ALuint const filter, ALenum const param,
    ALint*const value) noexcept
{
    alGetFilterivzSOFT_(context, filter, param, value, 1);
}

void alGetFilteriv_(al::Context& context, ALuint const filter, ALenum const param, ALint*const values) noexcept
try {
    if(auto const count = NumValsByProp(FilterParamI{param}); count > 0)
        return alGetFilterivzSOFT_(context, filter, param, values, count);
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    /* Call the appropriate handler */
    auto const& alfilt = LookupFilter(context, filter);
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.GetParam(context, alfilt, param, values, std::nullopt); }, alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetFilterfvzSOFT_(al::Context& context, ALuint const filter, ALenum const param,
    ALfloat*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};

    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    /* Call the appropriate handler */
    auto const& alfilt = LookupFilter(context, filter);
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.GetParam(context, alfilt, param, values.data(), values.size()); },
        alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetFilterf_(al::Context& context, ALuint const filter, ALenum const param,
    ALfloat*const value) noexcept
{
    alGetFilterfvzSOFT_(context, filter, param, value, 1);
}

void alGetFilterfv_(al::Context& context, ALuint const filter, ALenum const param,
    ALfloat*const values) noexcept
try {
    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    /* Call the appropriate handler */
    auto const& alfilt = LookupFilter(context, filter);
    std::visit([&context, &alfilt, param, values](auto& thunk)
    { thunk.GetParam(context, alfilt, param, values, std::nullopt); }, alfilt.mTypeVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

} // namespace

DECL_FUNC(AL_API, void, alGenFilters, ALsizei,n, ALuint*,filters)
DECL_FUNC(AL_API, void, alDeleteFilters, ALsizei,n, const ALuint*,filters)
DECL_FUNC(AL_API, ALboolean, alIsFilter, ALuint,filter)

DECL_FUNC(AL_API, void, alFilteri, ALuint,filter, ALenum,param, ALint,value)
DECL_FUNC(AL_API, void, alFilteriv, ALuint,filter, ALenum,param, ALint const*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alFilterivz,SOFT, ALuint,filter, ALenum,param, ALint const*,valptr, std::size_t,count)
DECL_FUNC(AL_API, void, alFilterf, ALuint,filter, ALenum,param, ALfloat,value)
DECL_FUNC(AL_API, void, alFilterfv, ALuint,filter, ALenum,param, ALfloat const*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alFilterfvz,SOFT, ALuint,filter, ALenum,param, ALfloat const*,valptr, std::size_t,count)
DECL_FUNC(AL_API, void, alGetFilteri, ALuint,filter, ALenum,param, ALint*,value)
DECL_FUNC(AL_API, void, alGetFilteriv, ALuint,filter, ALenum,param, ALint*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetFilterivz,SOFT, ALuint,filter, ALenum,param, ALint*,valptr, std::size_t,count)
DECL_FUNC(AL_API, void, alGetFilterf, ALuint,filter, ALenum,param, ALfloat*,value)
DECL_FUNC(AL_API, void, alGetFilterfv, ALuint,filter, ALenum,param, ALfloat*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetFilterfvz,SOFT, ALuint,filter, ALenum,param, ALfloat*,valptr, std::size_t,count)


void al::Filter::SetName(al::Context& context, ALuint const id, std::string_view const name)
{
    auto& device = *context.mALDevice;
    auto const filterlock = std::lock_guard{device.FilterLock};

    std::ignore = LookupFilter(context, id);
    device.mFilterNames.insert_or_assign(id, name);
}


FilterSubList::~FilterSubList()
{
    if(!mFilters)
        return;

    auto usemask = ~mFreeMask;
    while(usemask != 0)
    {
        auto const idx = std::countr_zero(usemask);
        std::destroy_at(std::to_address(std::next(mFilters->begin(), idx)));
        usemask &= ~(std::uint64_t{1} << as_unsigned(idx));
    }
    mFreeMask = ~usemask;
    SubListAllocator{}.deallocate(mFilters, 1);
    mFilters = nullptr;
}
