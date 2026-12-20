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

import al.effects.handlers;
import al.iface;
import alc.context;
import alc.device;
import almalloc;
import alstring;
import core.effects.base;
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
#include <utility>
#include <variant>
#include <vector>

#include "AL/al.h"
#include "AL/alext.h"
#include "AL/efx.h"

#include "al/effect.h"
#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "alc/device.h"
#include "almalloc.hpp"
#include "alstring.h"
#include "core/effects/base.hpp"
#include "core/except.hpp"
#include "core/logging.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif

#include "AL/efx-presets.h"


namespace {

using namespace std::string_view_literals;

using SubListAllocator = al::allocator<std::array<al::Effect,64>>;

enum class EffectParamI : ALenum {
    Type = AL_EFFECT_TYPE,
};

[[nodiscard]] constexpr
auto NumValsByProp(EffectParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case EffectParamI::Type: return 1;
    }
    return 0;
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


[[nodiscard]] constexpr
auto GetDefaultProps(ALenum const type) noexcept -> EffectProps
{
    switch(type)
    {
    case AL_EFFECT_NULL: return NullEffectProps;
    case AL_EFFECT_EAXREVERB: return ReverbEffectProps;
    case AL_EFFECT_REVERB: return StdReverbEffectProps;
    case AL_EFFECT_AUTOWAH: return AutowahEffectProps;
    case AL_EFFECT_CHORUS: return ChorusEffectProps;
    case AL_EFFECT_COMPRESSOR: return CompressorEffectProps;
    case AL_EFFECT_DISTORTION: return DistortionEffectProps;
    case AL_EFFECT_ECHO: return EchoEffectProps;
    case AL_EFFECT_EQUALIZER: return EqualizerEffectProps;
    case AL_EFFECT_FLANGER: return FlangerEffectProps;
    case AL_EFFECT_FREQUENCY_SHIFTER: return FshifterEffectProps;
    case AL_EFFECT_RING_MODULATOR: return ModulatorEffectProps;
    case AL_EFFECT_PITCH_SHIFTER: return PshifterEffectProps;
    case AL_EFFECT_VOCAL_MORPHER: return VmorpherEffectProps;
    case AL_EFFECT_DEDICATED_DIALOGUE: return DedicatedDialogEffectProps;
    case AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT: return DedicatedLfeEffectProps;
    case AL_EFFECT_CONVOLUTION_SOFT: return ConvolutionEffectProps;
    default: return NullEffectProps;
    }
}

void InitEffectParams(al::Effect& effect, ALenum const type) noexcept
{
    switch(type)
    {
    case AL_EFFECT_NULL: effect.mPropsVariant.emplace<NullEffectHandler>(); break;
    case AL_EFFECT_EAXREVERB: effect.mPropsVariant.emplace<ReverbEffectHandler>(); break;
    case AL_EFFECT_REVERB: effect.mPropsVariant.emplace<StdReverbEffectHandler>(); break;
    case AL_EFFECT_AUTOWAH: effect.mPropsVariant.emplace<AutowahEffectHandler>(); break;
    case AL_EFFECT_CHORUS: effect.mPropsVariant.emplace<ChorusEffectHandler>(); break;
    case AL_EFFECT_COMPRESSOR: effect.mPropsVariant.emplace<CompressorEffectHandler>(); break;
    case AL_EFFECT_DISTORTION: effect.mPropsVariant.emplace<DistortionEffectHandler>(); break;
    case AL_EFFECT_ECHO: effect.mPropsVariant.emplace<EchoEffectHandler>(); break;
    case AL_EFFECT_EQUALIZER: effect.mPropsVariant.emplace<EqualizerEffectHandler>(); break;
    case AL_EFFECT_FLANGER: effect.mPropsVariant.emplace<ChorusEffectHandler>(); break;
    case AL_EFFECT_FREQUENCY_SHIFTER: effect.mPropsVariant.emplace<FshifterEffectHandler>(); break;
    case AL_EFFECT_RING_MODULATOR: effect.mPropsVariant.emplace<ModulatorEffectHandler>(); break;
    case AL_EFFECT_PITCH_SHIFTER: effect.mPropsVariant.emplace<PshifterEffectHandler>(); break;
    case AL_EFFECT_VOCAL_MORPHER: effect.mPropsVariant.emplace<VmorpherEffectHandler>(); break;
    case AL_EFFECT_DEDICATED_DIALOGUE:
        effect.mPropsVariant.emplace<DedicatedDialogEffectHandler>();
        break;
    case AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT:
        effect.mPropsVariant.emplace<DedicatedLfeEffectHandler>();
        break;
    case AL_EFFECT_CONVOLUTION_SOFT:
        effect.mPropsVariant.emplace<ConvolutionEffectHandler>();
        break;
    default:
        break;
    }
    effect.mProps = GetDefaultProps(type);
    effect.mType = type;
}

[[nodiscard]]
auto EnsureEffects(al::Device& device, std::size_t const needed) noexcept -> bool
try {
    auto count = std::accumulate(device.EffectList.cbegin(), device.EffectList.cend(), 0_uz,
        [](std::size_t const cur, const EffectSubList &sublist) noexcept -> std::size_t
        { return cur + as_unsigned(std::popcount(sublist.mFreeMask)); });

    while(needed > count)
    {
        if(device.EffectList.size() >= 1<<25) [[unlikely]]
            return false;

        auto sublist = EffectSubList{};
        sublist.mEffects = SubListAllocator{}.allocate(1);
        device.EffectList.emplace_back(std::move(sublist));
        count += std::tuple_size_v<SubListAllocator::value_type>;
    }
    return true;
}
catch(...) {
    return false;
}

[[nodiscard]]
auto AllocEffect(al::Device& device) noexcept -> gsl::not_null<al::Effect*>
{
    auto const sublist = std::ranges::find_if(device.EffectList,
        [](EffectSubList const& slist) { return slist.mFreeMask != 0; });
    auto const lidx = gsl::narrow_cast<ALuint>(std::distance(device.EffectList.begin(), sublist));
    auto const slidx = as_unsigned(std::countr_zero(sublist->mFreeMask));

    auto const effect = gsl::make_not_null(std::construct_at(&(*sublist->mEffects)[slidx]));
    InitEffectParams(*effect, AL_EFFECT_NULL);

    /* Add 1 to avoid effect ID 0. */
    effect->mId = ((lidx<<6) | slidx) + 1;

    sublist->mFreeMask &= ~(std::uint64_t{1} << slidx);

    return effect;
}

void FreeEffect(al::Device& device, al::Effect& effect)
{
    device.mEffectNames.erase(effect.mId);

    const auto id = effect.mId - 1;
    const auto lidx = id >> 6;
    const auto slidx = id & 0x3f;

    std::destroy_at(&effect);

    device.EffectList[lidx].mFreeMask |= std::uint64_t{1} << slidx;
}

[[nodiscard]]
auto LookupEffect(std::nothrow_t, al::Device const& device, ALuint const id) noexcept
    -> al::Effect*
{
    const auto lidx = (id-1) >> 6;
    const auto slidx = (id-1) & 0x3f;

    if(lidx >= device.EffectList.size()) [[unlikely]]
        return nullptr;
    auto &sublist = device.EffectList[lidx];
    if((sublist.mFreeMask & (std::uint64_t{1} << slidx)) != 0) [[unlikely]]
        return nullptr;
    return &(*sublist.mEffects)[slidx];
}

[[nodiscard]]
auto LookupEffect(al::Context& context, ALuint const id) -> al::Effect&
{
    if(auto *const effect = LookupEffect(std::nothrow, *context.mALDevice, id)) [[likely]]
        return *effect;
    context.throw_error(AL_INVALID_NAME, "Invalid effect ID {}", id);
}


void alGenEffects_(al::Context& context, ALsizei n, ALuint *effects) noexcept
try {
    if(n < 0)
        context.throw_error(AL_INVALID_VALUE, "Generating {} effects", n);
    if(n <= 0) [[unlikely]] return;

    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    const auto eids = std::views::counted(effects, n);
    if(!EnsureEffects(device, eids.size()))
        context.throw_error(AL_OUT_OF_MEMORY, "Failed to allocate {} effect{}", n,
            (n==1) ? "" : "s");

    std::ranges::generate(eids, [&device]{ return AllocEffect(device)->mId; });
}
catch(al::base_exception&) {
}
catch(std::exception &e) {
    ERR("Caught exception: {}", e.what());
}

void alDeleteEffects_(al::Context& context, ALsizei n, const ALuint *effects) noexcept
try {
    if(n < 0)
        context.throw_error(AL_INVALID_VALUE, "Deleting {} effects", n);
    if(n <= 0) [[unlikely]] return;

    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    /* First try to find any effects that are invalid. */
    const auto eids = std::views::counted(effects, n);
    std::ranges::for_each(eids, [&context](const ALuint eid)
    { if(eid != 0) std::ignore = LookupEffect(context, eid); });

    /* All good. Delete non-0 effect IDs. */
    std::ranges::for_each(eids, [&device](ALuint const eid)
    {
        if(auto *effect = LookupEffect(std::nothrow, device, eid))
            FreeEffect(device, *effect);
    });
}
catch(al::base_exception&) {
}
catch(std::exception &e) {
    ERR("Caught exception: {}", e.what());
}

auto alIsEffect_(al::Context& context, ALuint effect) noexcept -> ALboolean
{
    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};
    if(effect == 0 || LookupEffect(std::nothrow, device, effect) != nullptr)
        return AL_TRUE;
    return AL_FALSE;
}


void alEffectivzSOFT_(al::Context& context, ALuint const effect, ALenum const param,
    ALint const*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    auto& aleffect = LookupEffect(context, effect);
    switch(EffectParamI{param})
    {
    case EffectParamI::Type:
        CheckSize(1);
        if(values[0] != AL_EFFECT_NULL)
        {
            if(auto const item = std::ranges::find(gEffectList, values[0], &EffectList::val);
                item == gEffectList.end() or DisabledEffects.test(item->type))
                context.throw_error(AL_INVALID_VALUE, "Effect type {:#04x} not supported",
                    as_unsigned(values[0]));
        }

        InitEffectParams(aleffect, values[0]);
        return;
    }

    /* Call the appropriate handler */
    std::visit([&context, &aleffect, param, values]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.SetParam(context, std::get<PropType>(aleffect.mProps), param, values.data(),
            values.size());
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alEffecti_(al::Context& context, ALuint const effect, ALenum const param, ALint const value)
    noexcept
{
    alEffectivzSOFT_(context, effect, param, &value, 1);
}

void alEffectiv_(al::Context& context, ALuint const effect, ALenum const param,
    ALint const*const values) noexcept
try {
    if(auto const count = NumValsByProp(EffectParamI{param}); count > 0)
        return alEffectivzSOFT_(context, effect, param, values, count);
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");

    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    /* Call the appropriate handler */
    auto& aleffect = LookupEffect(context, effect);
    std::visit([&context, &aleffect, param, values]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.SetParam(context, std::get<PropType>(aleffect.mProps), param, values,
            std::nullopt);
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alEffectfvzSOFT_(al::Context& context, ALuint const effect, ALenum const param,
    ALfloat const*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    /* Call the appropriate handler */
    auto& aleffect = LookupEffect(context, effect);
    std::visit([&context, &aleffect, param, valptr, count]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.SetParam(context, std::get<PropType>(aleffect.mProps), param, valptr, count);
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alEffectf_(al::Context& context, ALuint const effect, ALenum const param, ALfloat const value)
    noexcept
{
    alEffectfvzSOFT_(context, effect, param, &value, 1);
}

void alEffectfv_(al::Context& context, ALuint const effect, ALenum const param,
    ALfloat const*const values) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    /* Call the appropriate handler */
    auto& aleffect = LookupEffect(context, effect);
    std::visit([&context, &aleffect, param, values]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.SetParam(context, std::get<PropType>(aleffect.mProps), param, values,
            std::nullopt);
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alGetEffectivzSOFT_(al::Context& context, ALuint const effect, ALenum const param,
    ALint*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    auto const& aleffect = LookupEffect(context, effect);
    switch(EffectParamI{param})
    {
    case EffectParamI::Type: CheckSize(1); values[0] = aleffect.mType; return;
    }

    /* Call the appropriate handler */
    std::visit([&context, &aleffect, param, values]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.GetParam(context, std::get<PropType>(aleffect.mProps), param, values.data(),
            values.size());
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetEffecti_(al::Context& context, ALuint const effect, ALenum const param,
    ALint*const value) noexcept
{
    alGetEffectivzSOFT_(context, effect, param, value, 1);
}

void alGetEffectiv_(al::Context& context, ALuint const effect, ALenum const param,
    ALint*const values) noexcept
try {
    if(auto const count = NumValsByProp(EffectParamI{param}); count > 0)
        return alGetEffectivzSOFT_(context, effect, param, values, count);
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");

    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    /* Call the appropriate handler */
    auto const& aleffect = LookupEffect(context, effect);
    std::visit([&context, &aleffect, param, values]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.GetParam(context, std::get<PropType>(aleffect.mProps), param, values,
            std::nullopt);
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetEffectfvzSOFT_(al::Context& context, ALuint const effect, ALenum const param,
    ALfloat*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    /* Call the appropriate handler */
    auto const& aleffect = LookupEffect(context, effect);
    std::visit([&context, &aleffect, param, valptr, count]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.GetParam(context, std::get<PropType>(aleffect.mProps), param, valptr, count);
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetEffectf_(al::Context& context, ALuint const effect, ALenum const param,
    ALfloat*const value) noexcept
{
    alGetEffectfvzSOFT_(context, effect, param, value, 1);
}

void alGetEffectfv_(al::Context& context, ALuint const effect, ALenum const param,
    ALfloat*const values) noexcept
try {
    if(!values)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    /* Call the appropriate handler */
    auto const& aleffect = LookupEffect(context, effect);
    std::visit([&context, &aleffect, param, values]<typename T>(T& arg)
    {
        using PropType = T::prop_type;
        return arg.GetParam(context, std::get<PropType>(aleffect.mProps), param, values,
            std::nullopt);
    }, aleffect.mPropsVariant);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

} // namespace

DECL_FUNC(AL_API, void, alGenEffects, ALsizei,n, ALuint*,effects)
DECL_FUNC(AL_API, void, alDeleteEffects, ALsizei,n, const ALuint*,effects)
DECL_FUNC(AL_API, ALboolean, alIsEffect, ALuint,effect)

DECL_FUNC(AL_API, void, alEffecti, ALuint,effect, ALenum,param, ALint,value)
DECL_FUNC(AL_API, void, alEffectiv, ALuint,effect, ALenum,param, const ALint*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alEffectivz,SOFT, ALuint,effect, ALenum,param, ALint const*,valptr, std::size_t,count)
DECL_FUNC(AL_API, void, alEffectf, ALuint,effect, ALenum,param, ALfloat,value)
DECL_FUNC(AL_API, void, alEffectfv, ALuint,effect, ALenum,param, ALfloat const*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alEffectfvz,SOFT, ALuint,effect, ALenum,param, ALfloat const*,valptr, std::size_t,count)
DECL_FUNC(AL_API, void, alGetEffecti, ALuint,effect, ALenum,param, ALint*,value)
DECL_FUNC(AL_API, void, alGetEffectiv, ALuint,effect, ALenum,param, ALint*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetEffectivz,SOFT, ALuint,effect, ALenum,param, ALint*,valptr, std::size_t,count)
DECL_FUNC(AL_API, void, alGetEffectf, ALuint,effect, ALenum,param, ALfloat*,value)
DECL_FUNC(AL_API, void, alGetEffectfv, ALuint,effect, ALenum,param, ALfloat*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetEffectfvz,SOFT, ALuint,effect, ALenum,param, ALfloat*,valptr, std::size_t,count)


void InitEffect(al::Effect& effect)
{
    InitEffectParams(effect, AL_EFFECT_NULL);
}

void al::Effect::SetName(al::Context& context, ALuint const id, std::string_view const name)
{
    auto& device = *context.mALDevice;
    auto const effectlock = std::lock_guard{device.EffectLock};

    std::ignore = LookupEffect(context, id);
    device.mEffectNames.insert_or_assign(id, name);
}


EffectSubList::~EffectSubList()
{
    if(!mEffects)
        return;

    auto usemask = ~mFreeMask;
    while(usemask != 0)
    {
        const auto idx = std::countr_zero(usemask);
        std::destroy_at(std::to_address(std::next(mEffects->begin(), idx)));
        usemask &= ~(std::uint64_t{1} << as_unsigned(idx));
    }
    mFreeMask = ~usemask;
    SubListAllocator{}.deallocate(mEffects, 1);
    mEffects = nullptr;
}


namespace {
    struct EffectPreset {
        std::string_view name{};
        EFXEAXREVERBPROPERTIES props{};
    };

#define DECL(x) {#x##sv, EFX_REVERB_PRESET_##x}
    auto constexpr reverblist = std::to_array<EffectPreset>({
        DECL(GENERIC),
        DECL(PADDEDCELL),
        DECL(ROOM),
        DECL(BATHROOM),
        DECL(LIVINGROOM),
        DECL(STONEROOM),
        DECL(AUDITORIUM),
        DECL(CONCERTHALL),
        DECL(CAVE),
        DECL(ARENA),
        DECL(HANGAR),
        DECL(CARPETEDHALLWAY),
        DECL(HALLWAY),
        DECL(STONECORRIDOR),
        DECL(ALLEY),
        DECL(FOREST),
        DECL(CITY),
        DECL(MOUNTAINS),
        DECL(QUARRY),
        DECL(PLAIN),
        DECL(PARKINGLOT),
        DECL(SEWERPIPE),
        DECL(UNDERWATER),
        DECL(DRUGGED),
        DECL(DIZZY),
        DECL(PSYCHOTIC),

        DECL(CASTLE_SMALLROOM),
        DECL(CASTLE_SHORTPASSAGE),
        DECL(CASTLE_MEDIUMROOM),
        DECL(CASTLE_LARGEROOM),
        DECL(CASTLE_LONGPASSAGE),
        DECL(CASTLE_HALL),
        DECL(CASTLE_CUPBOARD),
        DECL(CASTLE_COURTYARD),
        DECL(CASTLE_ALCOVE),

        DECL(FACTORY_SMALLROOM),
        DECL(FACTORY_SHORTPASSAGE),
        DECL(FACTORY_MEDIUMROOM),
        DECL(FACTORY_LARGEROOM),
        DECL(FACTORY_LONGPASSAGE),
        DECL(FACTORY_HALL),
        DECL(FACTORY_CUPBOARD),
        DECL(FACTORY_COURTYARD),
        DECL(FACTORY_ALCOVE),

        DECL(ICEPALACE_SMALLROOM),
        DECL(ICEPALACE_SHORTPASSAGE),
        DECL(ICEPALACE_MEDIUMROOM),
        DECL(ICEPALACE_LARGEROOM),
        DECL(ICEPALACE_LONGPASSAGE),
        DECL(ICEPALACE_HALL),
        DECL(ICEPALACE_CUPBOARD),
        DECL(ICEPALACE_COURTYARD),
        DECL(ICEPALACE_ALCOVE),

        DECL(SPACESTATION_SMALLROOM),
        DECL(SPACESTATION_SHORTPASSAGE),
        DECL(SPACESTATION_MEDIUMROOM),
        DECL(SPACESTATION_LARGEROOM),
        DECL(SPACESTATION_LONGPASSAGE),
        DECL(SPACESTATION_HALL),
        DECL(SPACESTATION_CUPBOARD),
        DECL(SPACESTATION_ALCOVE),

        DECL(WOODEN_SMALLROOM),
        DECL(WOODEN_SHORTPASSAGE),
        DECL(WOODEN_MEDIUMROOM),
        DECL(WOODEN_LARGEROOM),
        DECL(WOODEN_LONGPASSAGE),
        DECL(WOODEN_HALL),
        DECL(WOODEN_CUPBOARD),
        DECL(WOODEN_COURTYARD),
        DECL(WOODEN_ALCOVE),

        DECL(SPORT_EMPTYSTADIUM),
        DECL(SPORT_SQUASHCOURT),
        DECL(SPORT_SMALLSWIMMINGPOOL),
        DECL(SPORT_LARGESWIMMINGPOOL),
        DECL(SPORT_GYMNASIUM),
        DECL(SPORT_FULLSTADIUM),
        DECL(SPORT_STADIUMTANNOY),

        DECL(PREFAB_WORKSHOP),
        DECL(PREFAB_SCHOOLROOM),
        DECL(PREFAB_PRACTISEROOM),
        DECL(PREFAB_OUTHOUSE),
        DECL(PREFAB_CARAVAN),

        DECL(DOME_TOMB),
        DECL(PIPE_SMALL),
        DECL(DOME_SAINTPAULS),
        DECL(PIPE_LONGTHIN),
        DECL(PIPE_LARGE),
        DECL(PIPE_RESONANT),

        DECL(OUTDOORS_BACKYARD),
        DECL(OUTDOORS_ROLLINGPLAINS),
        DECL(OUTDOORS_DEEPCANYON),
        DECL(OUTDOORS_CREEK),
        DECL(OUTDOORS_VALLEY),

        DECL(MOOD_HEAVEN),
        DECL(MOOD_HELL),
        DECL(MOOD_MEMORY),

        DECL(DRIVING_COMMENTATOR),
        DECL(DRIVING_PITGARAGE),
        DECL(DRIVING_INCAR_RACER),
        DECL(DRIVING_INCAR_SPORTS),
        DECL(DRIVING_INCAR_LUXURY),
        DECL(DRIVING_FULLGRANDSTAND),
        DECL(DRIVING_EMPTYGRANDSTAND),
        DECL(DRIVING_TUNNEL),

        DECL(CITY_STREETS),
        DECL(CITY_SUBWAY),
        DECL(CITY_MUSEUM),
        DECL(CITY_LIBRARY),
        DECL(CITY_UNDERPASS),
        DECL(CITY_ABANDONED),

        DECL(DUSTYROOM),
        DECL(CHAPEL),
        DECL(SMALLWATERROOM),
    });
#undef DECL
}

void LoadReverbPreset(std::string_view const name, al::Effect& effect)
{
    if(al::ci_equal(name, "NONE"sv))
    {
        InitEffectParams(effect, AL_EFFECT_NULL);
        TRACE("Loading reverb '{}'", "NONE");
        return;
    }

    if(!DisabledEffects.test(EffectTypeFlag::EaxReverb))
        InitEffectParams(effect, AL_EFFECT_EAXREVERB);
    else if(!DisabledEffects.test(EffectTypeFlag::Reverb))
        InitEffectParams(effect, AL_EFFECT_REVERB);
    else
    {
        TRACE("Reverb disabled, ignoring preset '{}'", name);
        InitEffectParams(effect, AL_EFFECT_NULL);
        return;
    }

    const auto preset = std::ranges::find_if(reverblist, [name](EffectPreset const &item) -> bool
    { return al::ci_equal(name, item.name); });
    if(preset == reverblist.end())
    {
        WARN("Reverb preset '{}' not found", name);
        return;
    }

    TRACE("Loading reverb '{}'", preset->name);
    const auto &props = preset->props;
    auto &dst = std::get<ReverbProps>(effect.mProps);
    dst.Density   = props.flDensity;
    dst.Diffusion = props.flDiffusion;
    dst.Gain   = props.flGain;
    dst.GainHF = props.flGainHF;
    dst.GainLF = props.flGainLF;
    dst.DecayTime    = props.flDecayTime;
    dst.DecayHFRatio = props.flDecayHFRatio;
    dst.DecayLFRatio = props.flDecayLFRatio;
    dst.ReflectionsGain   = props.flReflectionsGain;
    dst.ReflectionsDelay  = props.flReflectionsDelay;
    dst.ReflectionsPan[0] = props.flReflectionsPan[0];
    dst.ReflectionsPan[1] = props.flReflectionsPan[1];
    dst.ReflectionsPan[2] = props.flReflectionsPan[2];
    dst.LateReverbGain   = props.flLateReverbGain;
    dst.LateReverbDelay  = props.flLateReverbDelay;
    dst.LateReverbPan[0] = props.flLateReverbPan[0];
    dst.LateReverbPan[1] = props.flLateReverbPan[1];
    dst.LateReverbPan[2] = props.flLateReverbPan[2];
    dst.EchoTime  = props.flEchoTime;
    dst.EchoDepth = props.flEchoDepth;
    dst.ModulationTime  = props.flModulationTime;
    dst.ModulationDepth = props.flModulationDepth;
    dst.AirAbsorptionGainHF = props.flAirAbsorptionGainHF;
    dst.HFReference = props.flHFReference;
    dst.LFReference = props.flLFReference;
    dst.RoomRolloffFactor = props.flRoomRolloffFactor;
    dst.DecayHFLimit = props.iDecayHFLimit ? AL_TRUE : AL_FALSE;
}

auto IsValidEffectType(ALenum const type) noexcept -> bool
{
    if(type == AL_EFFECT_NULL)
        return true;

    return std::ranges::any_of(gEffectList, [type](EffectList const &item) noexcept -> bool
    { return type == item.val && !DisabledEffects.test(item.type); });
}
