/**
 * OpenAL cross platform audio library
 * Copyright (C) 1999-2000 by authors.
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
import core.except;
import core.logging;
import gsl;
import opthelpers;

#else

#include <algorithm>
#include <cmath>
#include <mutex>
#include <ranges>
#include <span>

#include "AL/al.h"
#include "AL/alext.h"

#include "al/listener.h"
#include "alc/context.hpp"
#include "core/except.hpp"
#include "core/logging.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {

enum class ListenerParam : ALenum {
    Gain = AL_GAIN,
    MetersPerUnit = AL_METERS_PER_UNIT,
    Position = AL_POSITION,
    Velocity = AL_VELOCITY,
    Orientation = AL_ORIENTATION,
};

[[nodiscard]] constexpr
auto NumValsFromProp(ListenerParam const param) noexcept -> unsigned
{
    switch(param)
    {
    case ListenerParam::Gain:
    case ListenerParam::MetersPerUnit:
        return 1;
    case ListenerParam::Position:
    case ListenerParam::Velocity:
        return 3;
    case ListenerParam::Orientation:
        return 6;
    }
    return 0;
}

template<typename T>
auto GetCheckers(al::Context& context, ALenum const prop, std::span<T> const values)
{
    return std::pair{
        [=,&context](std::size_t const expect) -> void
        {
            if(values.size() >= expect) [[likely]] return;
            context.throw_error(AL_INVALID_ENUM, "Property {:#04x} expects {} value{}, got {}",
                as_unsigned(prop), expect, (expect==1) ? "" : "s", values.size());
        },
        [&context](bool const passed) -> void
        {
            if(passed) [[likely]] return;
            context.throw_error(AL_INVALID_VALUE, "Value out of range");
        }
    };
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


void UpdateProps(al::Context &context)
{
    if(!context.mDeferUpdates)
    {
        UpdateContextProps(context);
        return;
    }
    context.mPropsDirty = true;
}

void CommitAndUpdateProps(al::Context &context)
{
    if(!context.mDeferUpdates)
    {
#if ALSOFT_EAX
        if(context.eaxNeedsCommit())
        {
            context.mPropsDirty = true;
            context.applyAllUpdates();
            return;
        }
#endif
        UpdateContextProps(context);
        return;
    }
    context.mPropsDirty = true;
}


template<typename T> requires(std::is_signed_v<T>)
auto SetProperty(al::Context& context, ALenum const param, std::span<T const> const values)
{
    static constexpr auto is_finite = [](T const& v) { return std::isfinite(v); };
    auto const proplock = std::lock_guard{context.mPropLock};
    auto [CheckSize, CheckValue] = GetCheckers(context, param, values);

    auto& listener = context.mListener;
    switch(ListenerParam{param})
    {
    case ListenerParam::Gain:
        CheckSize(1);
        if constexpr(std::floating_point<T>)
            CheckValue(values[0] >= T{0} && std::isfinite(values[0]));
        else
            CheckValue(values[0] >= T{0});
        listener.mGain = gsl::narrow_cast<float>(values[0]);
        UpdateProps(context);
        return;

    case ListenerParam::MetersPerUnit:
        CheckSize(1);
        if constexpr(std::floating_point<T>)
            CheckValue(values[0] >= AL_MIN_METERS_PER_UNIT && values[0] <= AL_MAX_METERS_PER_UNIT);
        else
            CheckValue(values[0] > 0);
        listener.mMetersPerUnit = gsl::narrow_cast<float>(values[0]);
        UpdateProps(context);
        return;

    case ListenerParam::Position:
        CheckSize(listener.mPosition.size());
        if constexpr(std::floating_point<T>)
            CheckValue(std::ranges::all_of(values.first(listener.mPosition.size()), is_finite));
        std::ranges::transform(values.first(listener.mPosition.size()), listener.mPosition.begin(),
            [](T const& v) { return gsl::narrow_cast<float>(v); });
        CommitAndUpdateProps(context);
        return;

    case ListenerParam::Velocity:
        CheckSize(listener.mVelocity.size());
        if constexpr(std::floating_point<T>)
            CheckValue(std::ranges::all_of(values.first(listener.mVelocity.size()), is_finite));
        std::ranges::transform(values.first(listener.mVelocity.size()), listener.mVelocity.begin(),
            [](T const& v) { return gsl::narrow_cast<float>(v); });
        CommitAndUpdateProps(context);
        return;

    case ListenerParam::Orientation:
        auto const count = listener.mOrientAt.size() + listener.mOrientUp.size();
        CheckSize(count);
        if constexpr(std::floating_point<T>)
            CheckValue(std::ranges::all_of(values.first(count), is_finite));
        auto const ori = std::array{std::span{listener.mOrientAt}, std::span{listener.mOrientUp}};
        std::ranges::transform(values.first(count), (ori | std::views::join).begin(),
            [](T const& v) { return gsl::narrow_cast<float>(v); });
        CommitAndUpdateProps(context);
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid listener property {:#04x}", as_unsigned(param));
}

template<typename T> requires(std::is_signed_v<T>)
auto GetProperty(al::Context& context, ALenum const param, std::span<T> const values)
{
    const auto proplock = std::lock_guard{context.mPropLock};
    auto CheckSize = GetSizeChecker(context, param, values);

    auto const& listener = context.mListener;
    switch(ListenerParam{param})
    {
    case ListenerParam::Gain:
        CheckSize(1);
        values[0] = al::saturating_cast<T>(listener.mGain);
        return;

    case ListenerParam::MetersPerUnit:
        CheckSize(1);
        values[0] = al::saturating_cast<T>(listener.mMetersPerUnit);
        return;

    case ListenerParam::Position:
        CheckSize(listener.mPosition.size());
        std::ranges::transform(listener.mPosition, values.begin(),
            [](float const& v) { return al::saturating_cast<T>(v); });
        return;

    case ListenerParam::Velocity:
        CheckSize(listener.mVelocity.size());
        std::ranges::transform(listener.mVelocity, values.begin(),
            [](float const& v) { return al::saturating_cast<T>(v); });
        return;

    case ListenerParam::Orientation:
        CheckSize(listener.mOrientAt.size() + listener.mOrientUp.size());
        auto const ori = std::array{std::span{listener.mOrientAt}, std::span{listener.mOrientUp}};
        std::ranges::transform(ori | std::views::join, values.begin(),
            [](float const& v) { return al::saturating_cast<T>(v); });
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid listener property {:#04x}", as_unsigned(param));
}


void alListenerf_(al::Context& context, ALenum const param, ALfloat const value) noexcept
try {
    SetProperty(context, param, std::span{&value, 1u});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alListener3f_(al::Context& context, ALenum const param, ALfloat const value1,
    ALfloat const value2, ALfloat const value3) noexcept
try {
    if(NumValsFromProp(ListenerParam{param}) == 3)
    {
        auto const vals = std::array{value1, value2, value3};
        SetProperty(context, param, std::span<ALfloat const>{vals});
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid listener 3-float property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alListenerfv_(al::Context& context, ALenum const param, ALfloat const*const values) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    SetProperty(context, param, std::span{values, NumValsFromProp(ListenerParam{param})});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alListenerfvzSOFT_(al::Context& context, ALenum const param, ALfloat const*const values,
    std::size_t const count) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    SetProperty(context, param, std::span{values, count});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alListeneri_(al::Context& context, ALenum const param, ALint const value) noexcept
try {
    SetProperty(context, param, std::span{&value, 1u});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alListener3i_(al::Context& context, ALenum const param, ALint const value1,
    ALint const value2, ALint const value3) noexcept
try {
    if(NumValsFromProp(ListenerParam{param}) == 3)
    {
        auto const vals = std::array{value1, value2, value3};
        SetProperty(context, param, std::span<ALint const>(vals));
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid listener 3-integer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alListeneriv_(al::Context& context, ALenum const param, ALint const*const values) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    SetProperty(context, param, std::span{values, NumValsFromProp(ListenerParam{param})});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alListenerivzSOFT_(al::Context& context, ALenum const param, ALint const*const values,
    std::size_t const count) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    SetProperty(context, param, std::span{values, count});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alGetListenerf_(al::Context& context, ALenum const param, ALfloat*const value) noexcept
try {
    if(!value)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    GetProperty(context, param, std::span{value, 1u});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetListener3f_(al::Context& context, ALenum const param, ALfloat*const value1,
    ALfloat*const value2, ALfloat*const value3) noexcept
try {
    if(!value1 || !value2 || !value3)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    if(NumValsFromProp(ListenerParam{param}) == 3)
    {
        auto vals = std::array<ALfloat, 3>{};
        GetProperty(context, param, std::span<ALfloat>{vals});
        std::ranges::copy(vals, std::views::transform(std::array{value1, value2, value3},
            al::dereference{}).begin());
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid listener 3-float property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetListenerfv_(al::Context& context, ALenum const param, ALfloat*const values) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    GetProperty(context, param, std::span{values, NumValsFromProp(ListenerParam{param})});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetListenerfvzSOFT_(al::Context& context, ALenum const param, ALfloat*const values,
    std::size_t const count) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    GetProperty(context, param, std::span{values, count});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alGetListeneri_(al::Context& context, ALenum const param, ALint*const value) noexcept
try {
    if(!value)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    GetProperty(context, param, std::span{value, 1u});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetListener3i_(al::Context& context, ALenum const param, ALint*const value1,
    ALint*const value2, ALint*const value3) noexcept
try {
    if(!value1 || !value2 || !value3)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    if(NumValsFromProp(ListenerParam{param}) == 3)
    {
        auto vals = std::array<ALint, 3>{};
        GetProperty(context, param, std::span<ALint>{vals});
        std::ranges::copy(vals, std::views::transform(std::array{value1, value2, value3},
            al::dereference{}).begin());
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid listener 3-integer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetListeneriv_(al::Context& context, ALenum const param, ALint*const values) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    GetProperty(context, param, std::span{values, NumValsFromProp(ListenerParam{param})});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetListenerivzSOFT_(al::Context& context, ALenum const param, ALint*const values,
    std::size_t const count) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    GetProperty(context, param, std::span{values, count});
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

} // namespace

DECL_FUNC(AL_API, void, alListenerf, ALenum,param, ALfloat,value)
DECL_FUNC(AL_API, void, alListener3f, ALenum,param, ALfloat,value1, ALfloat,value2, ALfloat,value3)
DECL_FUNC(AL_API, void, alListenerfv, ALenum,param, ALfloat const*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alListenerfvz,SOFT, ALenum,param, ALfloat const*,values, std::size_t,count)

DECL_FUNC(AL_API, void, alListeneri, ALenum,param, ALint,value)
DECL_FUNC(AL_API, void, alListener3i, ALenum,param, ALint,value1, ALint,value2, ALint,value3)
DECL_FUNC(AL_API, void, alListeneriv, ALenum,param, ALint const*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alListenerivz,SOFT, ALenum,param, ALint const*,values, std::size_t,count)

DECL_FUNC(AL_API, void, alGetListenerf, ALenum,param, ALfloat*,value)
DECL_FUNC(AL_API, void, alGetListener3f, ALenum,param, ALfloat*,value1, ALfloat*,value2, ALfloat*,value3)
DECL_FUNC(AL_API, void, alGetListenerfv, ALenum,param, ALfloat*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetListenerfvz,SOFT, ALenum,param, ALfloat*,values, std::size_t,count)

DECL_FUNC(AL_API, void, alGetListeneri, ALenum,param, ALint*,value)
DECL_FUNC(AL_API, void, alGetListener3i, ALenum,param, ALint*,value1, ALint*,value2, ALint*,value3)
DECL_FUNC(AL_API, void, alGetListeneriv, ALenum,param, ALint*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetListenerivz,SOFT, ALenum,param, ALint*,values, std::size_t,count)
