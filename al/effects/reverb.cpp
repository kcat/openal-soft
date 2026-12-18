
#include "config.h"

#if ALSOFT_EAX
#include "al/eax/api.h"
#include "al/eax/presets.hpp"
#if HAVE_CXXMODULES
import eax.call;
import eax.effect;
import eax.exception;
import eax.validator;

#else

#include "al/eax/call.hpp"
#include "al/eax/effect.hpp"
#include "al/eax/exception.hpp"
#include "al/eax/validator.hpp"
#endif
#endif // ALSOFT_EAX

#if HAVE_CXXMODULES
import common.std;
import openal;

import al.effects.handlers;
import alc.context;
import core.effects.base;
import core.logging;
import gsl;
import numeric;
import opthelpers;
import zudl;
#include "opthelper_macros.hpp"

#else

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string_view>
#include <variant>

#include "AL/al.h"
#include "AL/efx.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "core/effects/base.hpp"
#include "core/logging.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif


namespace {
    enum class ReverbParamI : ALenum {
        DecayHfLimit = AL_EAXREVERB_DECAY_HFLIMIT,
    };
    enum class ReverbParamF : ALenum {
        Density = AL_EAXREVERB_DENSITY,
        Diffusion = AL_EAXREVERB_DIFFUSION,
        Gain = AL_EAXREVERB_GAIN,
        GainHf = AL_EAXREVERB_GAINHF,
        GainLf = AL_EAXREVERB_GAINLF,
        DecayTime = AL_EAXREVERB_DECAY_TIME,
        DecayHfRatio = AL_EAXREVERB_DECAY_HFRATIO,
        DecayLfRatio = AL_EAXREVERB_DECAY_LFRATIO,
        ReflectionsGain = AL_EAXREVERB_REFLECTIONS_GAIN,
        ReflectionsDelay = AL_EAXREVERB_REFLECTIONS_DELAY,
        ReflectionsPan = AL_EAXREVERB_REFLECTIONS_PAN,
        LateReverbGain = AL_EAXREVERB_LATE_REVERB_GAIN,
        LateReverbDelay = AL_EAXREVERB_LATE_REVERB_DELAY,
        LateReverbPan = AL_EAXREVERB_LATE_REVERB_PAN,
        EchoTime = AL_EAXREVERB_ECHO_TIME,
        EchoDepth = AL_EAXREVERB_ECHO_DEPTH,
        ModulationTime = AL_EAXREVERB_MODULATION_TIME,
        ModulationDepth = AL_EAXREVERB_MODULATION_DEPTH,
        AirAbsorptionGainHf = AL_EAXREVERB_AIR_ABSORPTION_GAINHF,
        HfReference = AL_EAXREVERB_HFREFERENCE,
        LfReference = AL_EAXREVERB_LFREFERENCE,
        RoomRolloffFactor = AL_EAXREVERB_ROOM_ROLLOFF_FACTOR,
    };

    enum class StdReverbParamI : ALenum {
        DecayHfLimit = AL_REVERB_DECAY_HFLIMIT,
    };
    enum class StdReverbParamF : ALenum {
        Density = AL_REVERB_DENSITY,
        Diffusion = AL_REVERB_DIFFUSION,
        Gain = AL_REVERB_GAIN,
        GainHf = AL_REVERB_GAINHF,
        DecayTime = AL_REVERB_DECAY_TIME,
        DecayHfRatio = AL_REVERB_DECAY_HFRATIO,
        ReflectionsGain = AL_REVERB_REFLECTIONS_GAIN,
        ReflectionsDelay = AL_REVERB_REFLECTIONS_DELAY,
        LateReverbGain = AL_REVERB_LATE_REVERB_GAIN,
        LateReverbDelay = AL_REVERB_LATE_REVERB_DELAY,
        AirAbsorptionGainHf = AL_REVERB_AIR_ABSORPTION_GAINHF,
        RoomRolloffFactor = AL_REVERB_ROOM_ROLLOFF_FACTOR,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(ReverbParamI const param) noexcept -> unsigned
    {
        switch(param)
        {
        case ReverbParamI::DecayHfLimit: return 1;
        }
        return 0;
    }
    [[nodiscard]] constexpr
    auto NumValsFromProp(ReverbParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case ReverbParamF::Density:
        case ReverbParamF::Diffusion:
        case ReverbParamF::Gain:
        case ReverbParamF::GainHf:
        case ReverbParamF::GainLf:
        case ReverbParamF::DecayTime:
        case ReverbParamF::DecayHfRatio:
        case ReverbParamF::DecayLfRatio:
        case ReverbParamF::ReflectionsGain:
        case ReverbParamF::ReflectionsDelay:
        case ReverbParamF::LateReverbGain:
        case ReverbParamF::LateReverbDelay:
        case ReverbParamF::EchoTime:
        case ReverbParamF::EchoDepth:
        case ReverbParamF::ModulationTime:
        case ReverbParamF::ModulationDepth:
        case ReverbParamF::AirAbsorptionGainHf:
        case ReverbParamF::HfReference:
        case ReverbParamF::LfReference:
        case ReverbParamF::RoomRolloffFactor:
            return 1;
        case ReverbParamF::ReflectionsPan:
        case ReverbParamF::LateReverbPan:
            return 3;
        }
        return 0;
    }

    [[nodiscard]] constexpr
    auto NumValsFromProp(StdReverbParamI const param) noexcept -> unsigned
    {
        switch(param)
        {
        case StdReverbParamI::DecayHfLimit: return 1;
        }
        return 0;
    }
    [[nodiscard]] constexpr
    auto NumValsFromProp(StdReverbParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case StdReverbParamF::Density:
        case StdReverbParamF::Diffusion:
        case StdReverbParamF::Gain:
        case StdReverbParamF::GainHf:
        case StdReverbParamF::DecayTime:
        case StdReverbParamF::DecayHfRatio:
        case StdReverbParamF::ReflectionsGain:
        case StdReverbParamF::ReflectionsDelay:
        case StdReverbParamF::LateReverbGain:
        case StdReverbParamF::LateReverbDelay:
        case StdReverbParamF::AirAbsorptionGainHf:
        case StdReverbParamF::RoomRolloffFactor:
            return 1;
        }
        return 0;
    }

    [[nodiscard]] constexpr
    auto span_from(auto*const vals, std::optional<std::size_t> const& count, auto const param)
        noexcept
    {
        return std::span{vals, count.value_or(
            al::assign_result{[param]{ return NumValsFromProp(param); }})};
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

auto ReverbEffectHandler::SetParam(al::Context& context, ReverbProps& props, ALenum const param,
    int const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, ReverbParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ReverbParamI{param})
    {
    case ReverbParamI::DecayHfLimit:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_DECAY_HFLIMIT
            and values[0] <= AL_EAXREVERB_MAX_DECAY_HFLIMIT))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb decay hflimit out of range");
        props.DecayHFLimit = values[0] != AL_FALSE;
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid EAX reverb effect integer property {:#04x}",
        as_unsigned(param));
}
auto ReverbEffectHandler::SetParam(al::Context& context, ReverbProps& props, ALenum const param,
    float const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, ReverbParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ReverbParamF{param})
    {
    case ReverbParamF::Density:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_DENSITY and values[0] <= AL_EAXREVERB_MAX_DENSITY))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb density out of range");
        props.Density = values[0];
        return;

    case ReverbParamF::Diffusion:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_DIFFUSION and values[0] <= AL_EAXREVERB_MAX_DIFFUSION))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb diffusion out of range");
        props.Diffusion = values[0];
        return;

    case ReverbParamF::Gain:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_GAIN and values[0] <= AL_EAXREVERB_MAX_GAIN))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb gain out of range");
        props.Gain = values[0];
        return;

    case ReverbParamF::GainHf:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_GAINHF and values[0] <= AL_EAXREVERB_MAX_GAINHF))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb gainhf out of range");
        props.GainHF = values[0];
        return;

    case ReverbParamF::GainLf:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_GAINLF and values[0] <= AL_EAXREVERB_MAX_GAINLF))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb gainlf out of range");
        props.GainLF = values[0];
        return;

    case ReverbParamF::DecayTime:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_DECAY_TIME
            and values[0] <= AL_EAXREVERB_MAX_DECAY_TIME))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb decay time out of range");
        props.DecayTime = values[0];
        return;

    case ReverbParamF::DecayHfRatio:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_DECAY_HFRATIO
            and values[0] <= AL_EAXREVERB_MAX_DECAY_HFRATIO))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb decay hfratio out of range");
        props.DecayHFRatio = values[0];
        return;

    case ReverbParamF::DecayLfRatio:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_DECAY_LFRATIO
            and values[0] <= AL_EAXREVERB_MAX_DECAY_LFRATIO))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb decay lfratio out of range");
        props.DecayLFRatio = values[0];
        return;

    case ReverbParamF::ReflectionsGain:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_REFLECTIONS_GAIN
            and values[0] <= AL_EAXREVERB_MAX_REFLECTIONS_GAIN))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb reflections gain out of range");
        props.ReflectionsGain = values[0];
        return;

    case ReverbParamF::ReflectionsDelay:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_REFLECTIONS_DELAY
            and values[0] <= AL_EAXREVERB_MAX_REFLECTIONS_DELAY))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb reflections delay out of range");
        props.ReflectionsDelay = values[0];
        return;

    case ReverbParamF::ReflectionsPan:
        CheckSize(3);
        if(!std::ranges::all_of(values.first(3), [](float const f) { return std::isfinite(f); }))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb reflections pan out of range");
        std::ranges::copy(values.first(3), props.ReflectionsPan.begin());
        return;

    case ReverbParamF::LateReverbGain:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_LATE_REVERB_GAIN
            and values[0] <= AL_EAXREVERB_MAX_LATE_REVERB_GAIN))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb late reverb gain out of range");
        props.LateReverbGain = values[0];
        return;

    case ReverbParamF::LateReverbDelay:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_LATE_REVERB_DELAY
            and values[0] <= AL_EAXREVERB_MAX_LATE_REVERB_DELAY))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb late reverb delay out of range");
        props.LateReverbDelay = values[0];
        return;

    case ReverbParamF::LateReverbPan:
        CheckSize(3);
        if(!std::ranges::all_of(values.first(3), [](float const f) { return std::isfinite(f); }))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb late reverb pan out of range");
        std::ranges::copy(values.first(3), props.LateReverbPan.begin());
        return;

    case ReverbParamF::EchoTime:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_ECHO_TIME and values[0] <= AL_EAXREVERB_MAX_ECHO_TIME))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb echo time out of range");
        props.EchoTime = values[0];
        return;

    case ReverbParamF::EchoDepth:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_ECHO_DEPTH
            and values[0] <= AL_EAXREVERB_MAX_ECHO_DEPTH))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb echo depth out of range");
        props.EchoDepth = values[0];
        return;

    case ReverbParamF::ModulationTime:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_MODULATION_TIME
            and values[0] <= AL_EAXREVERB_MAX_MODULATION_TIME))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb modulation time out of range");
        props.ModulationTime = values[0];
        return;

    case ReverbParamF::ModulationDepth:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_MODULATION_DEPTH
            and values[0] <= AL_EAXREVERB_MAX_MODULATION_DEPTH))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb modulation depth out of range");
        props.ModulationDepth = values[0];
        return;

    case ReverbParamF::AirAbsorptionGainHf:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_AIR_ABSORPTION_GAINHF
            and values[0] <= AL_EAXREVERB_MAX_AIR_ABSORPTION_GAINHF))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb air absorption gainhf out of range");
        props.AirAbsorptionGainHF = values[0];
        return;

    case ReverbParamF::HfReference:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_HFREFERENCE
            and values[0] <= AL_EAXREVERB_MAX_HFREFERENCE))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb hfreference out of range");
        props.HFReference = values[0];
        return;

    case ReverbParamF::LfReference:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_LFREFERENCE
            and values[0] <= AL_EAXREVERB_MAX_LFREFERENCE))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb lfreference out of range");
        props.LFReference = values[0];
        return;

    case ReverbParamF::RoomRolloffFactor:
        CheckSize(1);
        if(!(values[0] >= AL_EAXREVERB_MIN_ROOM_ROLLOFF_FACTOR
            and values[0] <= AL_EAXREVERB_MAX_ROOM_ROLLOFF_FACTOR))
            context.throw_error(AL_INVALID_VALUE, "EAX Reverb room rolloff factor out of range");
        props.RoomRolloffFactor = values[0];
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid EAX reverb effect float property {:#04x}",
        as_unsigned(param));
}

auto ReverbEffectHandler::GetParam(al::Context& context, ReverbProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, ReverbParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ReverbParamI{param})
    {
    case ReverbParamI::DecayHfLimit: CheckSize(1); values[0] = props.DecayHFLimit; return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid EAX reverb effect integer property {:#04x}",
        as_unsigned(param));
}
auto ReverbEffectHandler::GetParam(al::Context& context, ReverbProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, ReverbParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ReverbParamF{param})
    {
    case ReverbParamF::Density: CheckSize(1); values[0] = props.Density; return;
    case ReverbParamF::Diffusion: CheckSize(1); values[0] = props.Diffusion; return;
    case ReverbParamF::Gain: CheckSize(1); values[0] = props.Gain; return;
    case ReverbParamF::GainHf: CheckSize(1); values[0] = props.GainHF; return;
    case ReverbParamF::GainLf: CheckSize(1); values[0] = props.GainLF; return;
    case ReverbParamF::DecayTime: CheckSize(1); values[0] = props.DecayTime; return;
    case ReverbParamF::DecayHfRatio: CheckSize(1); values[0] = props.DecayHFRatio; return;
    case ReverbParamF::DecayLfRatio: CheckSize(1); values[0] = props.DecayLFRatio; return;
    case ReverbParamF::ReflectionsGain: CheckSize(1); values[0] = props.ReflectionsGain; return;
    case ReverbParamF::ReflectionsDelay: CheckSize(1); values[0] = props.ReflectionsDelay; return;
    case ReverbParamF::ReflectionsPan:
        CheckSize(3);
        std::ranges::copy(props.ReflectionsPan, values.begin());
        return;
    case ReverbParamF::LateReverbGain: CheckSize(1); values[0] = props.LateReverbGain; return;
    case ReverbParamF::LateReverbDelay: CheckSize(1); values[0] = props.LateReverbDelay; return;
    case ReverbParamF::LateReverbPan:
        CheckSize(3);
        std::ranges::copy(props.LateReverbPan, values.begin());
        return;
    case ReverbParamF::EchoTime: CheckSize(1); values[0] = props.EchoTime; return;
    case ReverbParamF::EchoDepth: CheckSize(1); values[0] = props.EchoDepth; return;
    case ReverbParamF::ModulationTime: CheckSize(1); values[0] = props.ModulationTime; return;
    case ReverbParamF::ModulationDepth: CheckSize(1); values[0] = props.ModulationDepth; return;
    case ReverbParamF::AirAbsorptionGainHf:
        CheckSize(1);
        values[0] = props.AirAbsorptionGainHF;
        return;
    case ReverbParamF::HfReference: CheckSize(1); values[0] = props.HFReference; return;
    case ReverbParamF::LfReference: CheckSize(1); values[0] = props.LFReference; return;
    case ReverbParamF::RoomRolloffFactor:
        CheckSize(1);
        values[0] = props.RoomRolloffFactor;
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid EAX reverb effect float property {:#04x}",
        as_unsigned(param));
}


auto StdReverbEffectHandler::SetParam(al::Context& context, ReverbProps& props, ALenum const param,
    int const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, StdReverbParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(StdReverbParamI{param})
    {
    case StdReverbParamI::DecayHfLimit:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_DECAY_HFLIMIT
            and values[0] <= AL_REVERB_MAX_DECAY_HFLIMIT))
            context.throw_error(AL_INVALID_VALUE, "Reverb decay hflimit out of range");
        props.DecayHFLimit = values[0] != AL_FALSE;
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid reverb effect integer property {:#04x}",
        as_unsigned(param));
}
auto StdReverbEffectHandler::SetParam(al::Context& context, ReverbProps& props, ALenum const param,
    float const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, StdReverbParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(StdReverbParamF{param})
    {
    case StdReverbParamF::Density:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_DENSITY and values[0] <= AL_REVERB_MAX_DENSITY))
            context.throw_error(AL_INVALID_VALUE, "Reverb density out of range");
        props.Density = values[0];
        return;

    case StdReverbParamF::Diffusion:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_DIFFUSION and values[0] <= AL_REVERB_MAX_DIFFUSION))
            context.throw_error(AL_INVALID_VALUE, "Reverb diffusion out of range");
        props.Diffusion = values[0];
        return;

    case StdReverbParamF::Gain:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_GAIN and values[0] <= AL_REVERB_MAX_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Reverb gain out of range");
        props.Gain = values[0];
        return;

    case StdReverbParamF::GainHf:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_GAINHF and values[0] <= AL_REVERB_MAX_GAINHF))
            context.throw_error(AL_INVALID_VALUE, "Reverb gainhf out of range");
        props.GainHF = values[0];
        return;

    case StdReverbParamF::DecayTime:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_DECAY_TIME and values[0] <= AL_REVERB_MAX_DECAY_TIME))
            context.throw_error(AL_INVALID_VALUE, "Reverb decay time out of range");
        props.DecayTime = values[0];
        return;

    case StdReverbParamF::DecayHfRatio:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_DECAY_HFRATIO
            and values[0] <= AL_REVERB_MAX_DECAY_HFRATIO))
            context.throw_error(AL_INVALID_VALUE, "Reverb decay hfratio out of range");
        props.DecayHFRatio = values[0];
        return;

    case StdReverbParamF::ReflectionsGain:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_REFLECTIONS_GAIN
            and values[0] <= AL_REVERB_MAX_REFLECTIONS_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Reverb reflections gain out of range");
        props.ReflectionsGain = values[0];
        return;

    case StdReverbParamF::ReflectionsDelay:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_REFLECTIONS_DELAY
            and values[0] <= AL_REVERB_MAX_REFLECTIONS_DELAY))
            context.throw_error(AL_INVALID_VALUE, "Reverb reflections delay out of range");
        props.ReflectionsDelay = values[0];
        return;

    case StdReverbParamF::LateReverbGain:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_LATE_REVERB_GAIN
            and values[0] <= AL_REVERB_MAX_LATE_REVERB_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Reverb late reverb gain out of range");
        props.LateReverbGain = values[0];
        return;

    case StdReverbParamF::LateReverbDelay:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_LATE_REVERB_DELAY
            and values[0] <= AL_REVERB_MAX_LATE_REVERB_DELAY))
            context.throw_error(AL_INVALID_VALUE, "Reverb late reverb delay out of range");
        props.LateReverbDelay = values[0];
        return;

    case StdReverbParamF::AirAbsorptionGainHf:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_AIR_ABSORPTION_GAINHF
            and values[0] <= AL_REVERB_MAX_AIR_ABSORPTION_GAINHF))
            context.throw_error(AL_INVALID_VALUE, "Reverb air absorption gainhf out of range");
        props.AirAbsorptionGainHF = values[0];
        return;

    case StdReverbParamF::RoomRolloffFactor:
        CheckSize(1);
        if(!(values[0] >= AL_REVERB_MIN_ROOM_ROLLOFF_FACTOR
            and values[0] <= AL_REVERB_MAX_ROOM_ROLLOFF_FACTOR))
            context.throw_error(AL_INVALID_VALUE, "Reverb room rolloff factor out of range");
        props.RoomRolloffFactor = values[0];
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid reverb effect float property {:#04x}",
        as_unsigned(param));
}

auto StdReverbEffectHandler::GetParam(al::Context& context, ReverbProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, StdReverbParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(StdReverbParamI{param})
    {
    case StdReverbParamI::DecayHfLimit: CheckSize(1); values[0] = props.DecayHFLimit; return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid reverb effect integer property {:#04x}",
        as_unsigned(param));
}
auto StdReverbEffectHandler::GetParam(al::Context& context, ReverbProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, StdReverbParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(StdReverbParamF{param})
    {
    case StdReverbParamF::Density: CheckSize(1); values[0] = props.Density; return;
    case StdReverbParamF::Diffusion: CheckSize(1); values[0] = props.Diffusion; return;
    case StdReverbParamF::Gain: CheckSize(1); values[0] = props.Gain; return;
    case StdReverbParamF::GainHf: CheckSize(1); values[0] = props.GainHF; return;
    case StdReverbParamF::DecayTime: CheckSize(1); values[0] = props.DecayTime; return;
    case StdReverbParamF::DecayHfRatio: CheckSize(1); values[0] = props.DecayHFRatio; return;
    case StdReverbParamF::ReflectionsGain: CheckSize(1); values[0] = props.ReflectionsGain; return;
    case StdReverbParamF::ReflectionsDelay:
        CheckSize(1);
        values[0] = props.ReflectionsDelay;
        return;
    case StdReverbParamF::LateReverbGain: CheckSize(1); values[0] = props.LateReverbGain; return;
    case StdReverbParamF::LateReverbDelay: CheckSize(1); values[0] = props.LateReverbDelay; return;
    case StdReverbParamF::AirAbsorptionGainHf:
        CheckSize(1);
        values[0] = props.AirAbsorptionGainHF;
        return;
    case StdReverbParamF::RoomRolloffFactor:
        CheckSize(1);
        values[0] = props.RoomRolloffFactor;
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid EAX reverb effect float property {:#04x}",
        as_unsigned(param));
}


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
class EaxReverbEffectException : public EaxException {
public:
    explicit EaxReverbEffectException(const std::string_view message)
        : EaxException{"EAX_REVERB_EFFECT", message}
    { }
};

struct EnvironmentValidator1 {
    void operator()(eax_ulong const ulEnvironment) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Environment",
            ulEnvironment,
            EAXREVERB_MINENVIRONMENT,
            EAX1REVERB_MAXENVIRONMENT);
    }
}; // EnvironmentValidator1

struct VolumeValidator {
    void operator()(float const volume) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Volume",
            volume,
            EAX1REVERB_MINVOLUME,
            EAX1REVERB_MAXVOLUME);
    }
}; // VolumeValidator

struct DecayTimeValidator {
    void operator()(float const flDecayTime) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Decay Time",
            flDecayTime,
            EAXREVERB_MINDECAYTIME,
            EAXREVERB_MAXDECAYTIME);
    }
}; // DecayTimeValidator

struct DampingValidator {
    void operator()(float const damping) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Damping",
            damping,
            EAX1REVERB_MINDAMPING,
            EAX1REVERB_MAXDAMPING);
    }
}; // DampingValidator

struct AllValidator1 {
    void operator()(const EAX_REVERBPROPERTIES& all) const
    {
        EnvironmentValidator1{}(all.environment);
        VolumeValidator{}(all.fVolume);
        DecayTimeValidator{}(all.fDecayTime_sec);
        DampingValidator{}(all.fDamping);
    }
}; // AllValidator1

struct RoomValidator {
    void operator()(eax_long const lRoom) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Room",
            lRoom,
            EAXREVERB_MINROOM,
            EAXREVERB_MAXROOM);
    }
}; // RoomValidator

struct RoomHFValidator {
    void operator()(eax_long const lRoomHF) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Room HF",
            lRoomHF,
            EAXREVERB_MINROOMHF,
            EAXREVERB_MAXROOMHF);
    }
}; // RoomHFValidator

struct RoomRolloffFactorValidator {
    void operator()(float const flRoomRolloffFactor) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Room Rolloff Factor",
            flRoomRolloffFactor,
            EAXREVERB_MINROOMROLLOFFFACTOR,
            EAXREVERB_MAXROOMROLLOFFFACTOR);
    }
}; // RoomRolloffFactorValidator

struct DecayHFRatioValidator {
    void operator()(float const flDecayHFRatio) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Decay HF Ratio",
            flDecayHFRatio,
            EAXREVERB_MINDECAYHFRATIO,
            EAXREVERB_MAXDECAYHFRATIO);
    }
}; // DecayHFRatioValidator

struct ReflectionsValidator {
    void operator()(eax_long const lReflections) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Reflections",
            lReflections,
            EAXREVERB_MINREFLECTIONS,
            EAXREVERB_MAXREFLECTIONS);
    }
}; // ReflectionsValidator

struct ReflectionsDelayValidator {
    void operator()(float const flReflectionsDelay) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Reflections Delay",
            flReflectionsDelay,
            EAXREVERB_MINREFLECTIONSDELAY,
            EAXREVERB_MAXREFLECTIONSDELAY);
    }
}; // ReflectionsDelayValidator

struct ReverbValidator {
    void operator()(eax_long const lReverb) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Reverb",
            lReverb,
            EAXREVERB_MINREVERB,
            EAXREVERB_MAXREVERB);
    }
}; // ReverbValidator

struct ReverbDelayValidator {
    void operator()(float const flReverbDelay) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Reverb Delay",
            flReverbDelay,
            EAXREVERB_MINREVERBDELAY,
            EAXREVERB_MAXREVERBDELAY);
    }
}; // ReverbDelayValidator

struct EnvironmentSizeValidator {
    void operator()(float const flEnvironmentSize) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Environment Size",
            flEnvironmentSize,
            EAXREVERB_MINENVIRONMENTSIZE,
            EAXREVERB_MAXENVIRONMENTSIZE);
    }
}; // EnvironmentSizeValidator

struct EnvironmentDiffusionValidator {
    void operator()(float const flEnvironmentDiffusion) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Environment Diffusion",
            flEnvironmentDiffusion,
            EAXREVERB_MINENVIRONMENTDIFFUSION,
            EAXREVERB_MAXENVIRONMENTDIFFUSION);
    }
}; // EnvironmentDiffusionValidator

struct AirAbsorptionHFValidator {
    void operator()(float const flAirAbsorptionHF) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Air Absorbtion HF",
            flAirAbsorptionHF,
            EAXREVERB_MINAIRABSORPTIONHF,
            EAXREVERB_MAXAIRABSORPTIONHF);
    }
}; // AirAbsorptionHFValidator

struct FlagsValidator2 {
    void operator()(eax_ulong const ulFlags) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Flags",
            ulFlags,
            0_eax_ulong,
            ~EAX2LISTENERFLAGS_RESERVED);
    }
}; // FlagsValidator2

struct AllValidator2 {
    void operator()(const EAX20LISTENERPROPERTIES& all) const
    {
        RoomValidator{}(all.lRoom);
        RoomHFValidator{}(all.lRoomHF);
        RoomRolloffFactorValidator{}(all.flRoomRolloffFactor);
        DecayTimeValidator{}(all.flDecayTime);
        DecayHFRatioValidator{}(all.flDecayHFRatio);
        ReflectionsValidator{}(all.lReflections);
        ReflectionsDelayValidator{}(all.flReflectionsDelay);
        ReverbValidator{}(all.lReverb);
        ReverbDelayValidator{}(all.flReverbDelay);
        EnvironmentValidator1{}(all.dwEnvironment);
        EnvironmentSizeValidator{}(all.flEnvironmentSize);
        EnvironmentDiffusionValidator{}(all.flEnvironmentDiffusion);
        AirAbsorptionHFValidator{}(all.flAirAbsorptionHF);
        FlagsValidator2{}(all.dwFlags);
    }
}; // AllValidator2

struct EnvironmentValidator3 {
    void operator()(eax_ulong const ulEnvironment) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Environment",
            ulEnvironment,
            EAXREVERB_MINENVIRONMENT,
            EAX30REVERB_MAXENVIRONMENT);
    }
}; // EnvironmentValidator1

struct RoomLFValidator {
    void operator()(eax_long const lRoomLF) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Room LF",
            lRoomLF,
            EAXREVERB_MINROOMLF,
            EAXREVERB_MAXROOMLF);
    }
}; // RoomLFValidator

struct DecayLFRatioValidator {
    void operator()(float const flDecayLFRatio) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Decay LF Ratio",
            flDecayLFRatio,
            EAXREVERB_MINDECAYLFRATIO,
            EAXREVERB_MAXDECAYLFRATIO);
    }
}; // DecayLFRatioValidator

struct VectorValidator {
    void operator()(const EAXVECTOR&) const
    {}
}; // VectorValidator

struct EchoTimeValidator {
    void operator()(float const flEchoTime) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Echo Time",
            flEchoTime,
            EAXREVERB_MINECHOTIME,
            EAXREVERB_MAXECHOTIME);
    }
}; // EchoTimeValidator

struct EchoDepthValidator {
    void operator()(float const flEchoDepth) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Echo Depth",
            flEchoDepth,
            EAXREVERB_MINECHODEPTH,
            EAXREVERB_MAXECHODEPTH);
    }
}; // EchoDepthValidator

struct ModulationTimeValidator {
    void operator()(float const flModulationTime) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Modulation Time",
            flModulationTime,
            EAXREVERB_MINMODULATIONTIME,
            EAXREVERB_MAXMODULATIONTIME);
    }
}; // ModulationTimeValidator

struct ModulationDepthValidator {
    void operator()(float const flModulationDepth) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Modulation Depth",
            flModulationDepth,
            EAXREVERB_MINMODULATIONDEPTH,
            EAXREVERB_MAXMODULATIONDEPTH);
    }
}; // ModulationDepthValidator

struct HFReferenceValidator {
    void operator()(float const flHFReference) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "HF Reference",
            flHFReference,
            EAXREVERB_MINHFREFERENCE,
            EAXREVERB_MAXHFREFERENCE);
    }
}; // HFReferenceValidator

struct LFReferenceValidator {
    void operator()(float const flLFReference) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "LF Reference",
            flLFReference,
            EAXREVERB_MINLFREFERENCE,
            EAXREVERB_MAXLFREFERENCE);
    }
}; // LFReferenceValidator

struct FlagsValidator3 {
    void operator()(eax_ulong const ulFlags) const
    {
        eax_validate_range<EaxReverbEffectException>(
            "Flags",
            ulFlags,
            0_eax_ulong,
            ~EAXREVERBFLAGS_RESERVED);
    }
}; // FlagsValidator3

struct AllValidator3 {
    void operator()(const EAXREVERBPROPERTIES& all) const
    {
        EnvironmentValidator3{}(all.ulEnvironment);
        EnvironmentSizeValidator{}(all.flEnvironmentSize);
        EnvironmentDiffusionValidator{}(all.flEnvironmentDiffusion);
        RoomValidator{}(all.lRoom);
        RoomHFValidator{}(all.lRoomHF);
        RoomLFValidator{}(all.lRoomLF);
        DecayTimeValidator{}(all.flDecayTime);
        DecayHFRatioValidator{}(all.flDecayHFRatio);
        DecayLFRatioValidator{}(all.flDecayLFRatio);
        ReflectionsValidator{}(all.lReflections);
        ReflectionsDelayValidator{}(all.flReflectionsDelay);
        VectorValidator{}(all.vReflectionsPan);
        ReverbValidator{}(all.lReverb);
        ReverbDelayValidator{}(all.flReverbDelay);
        VectorValidator{}(all.vReverbPan);
        EchoTimeValidator{}(all.flEchoTime);
        EchoDepthValidator{}(all.flEchoDepth);
        ModulationTimeValidator{}(all.flModulationTime);
        ModulationDepthValidator{}(all.flModulationDepth);
        AirAbsorptionHFValidator{}(all.flAirAbsorptionHF);
        HFReferenceValidator{}(all.flHFReference);
        LFReferenceValidator{}(all.flLFReference);
        RoomRolloffFactorValidator{}(all.flRoomRolloffFactor);
        FlagsValidator3{}(all.ulFlags);
    }
}; // AllValidator3

struct EnvironmentDeferrer2 {
    void operator()(EAX20LISTENERPROPERTIES& props, eax_ulong const dwEnvironment) const
    {
        props = EAX2REVERB_PRESETS[dwEnvironment];
    }
}; // EnvironmentDeferrer2

struct EnvironmentSizeDeferrer2 {
    void operator()(EAX20LISTENERPROPERTIES& props, float const flEnvironmentSize) const
    {
        if (props.flEnvironmentSize == flEnvironmentSize)
        {
            return;
        }

        const auto scale = flEnvironmentSize / props.flEnvironmentSize;
        props.flEnvironmentSize = flEnvironmentSize;

        if ((props.dwFlags & EAX2LISTENERFLAGS_DECAYTIMESCALE) != 0)
        {
            props.flDecayTime = std::clamp(
                props.flDecayTime * scale,
                EAXREVERB_MINDECAYTIME,
                EAXREVERB_MAXDECAYTIME);
        }

        if ((props.dwFlags & EAX2LISTENERFLAGS_REFLECTIONSSCALE) != 0 &&
            (props.dwFlags & EAX2LISTENERFLAGS_REFLECTIONSDELAYSCALE) != 0)
        {
            props.lReflections = std::clamp(
                props.lReflections - gsl::narrow_cast<eax_long>(gain_to_level_mb(scale)),
                EAXREVERB_MINREFLECTIONS,
                EAXREVERB_MAXREFLECTIONS);
        }

        if ((props.dwFlags & EAX2LISTENERFLAGS_REFLECTIONSDELAYSCALE) != 0)
        {
            props.flReflectionsDelay = std::clamp(
                props.flReflectionsDelay * scale,
                EAXREVERB_MINREFLECTIONSDELAY,
                EAXREVERB_MAXREFLECTIONSDELAY);
        }

        if ((props.dwFlags & EAX2LISTENERFLAGS_REVERBSCALE) != 0)
        {
            const auto log_scalar = ((props.dwFlags & EAXREVERBFLAGS_DECAYTIMESCALE) != 0) ? 2'000.0F : 3'000.0F;

            props.lReverb = std::clamp(
                props.lReverb - gsl::narrow_cast<eax_long>(std::log10(scale) * log_scalar),
                EAXREVERB_MINREVERB,
                EAXREVERB_MAXREVERB);
        }

        if ((props.dwFlags & EAX2LISTENERFLAGS_REVERBDELAYSCALE) != 0)
        {
            props.flReverbDelay = std::clamp(
                props.flReverbDelay * scale,
                EAXREVERB_MINREVERBDELAY,
                EAXREVERB_MAXREVERBDELAY);
        }
    }
}; // EnvironmentSizeDeferrer2

struct EnvironmentDeferrer3 {
    void operator()(EAXREVERBPROPERTIES& props, eax_ulong const ulEnvironment) const
    {
        if (ulEnvironment == EAX_ENVIRONMENT_UNDEFINED)
        {
            props.ulEnvironment = EAX_ENVIRONMENT_UNDEFINED;
            return;
        }

        props = EAXREVERB_PRESETS[ulEnvironment];
    }
}; // EnvironmentDeferrer3

struct EnvironmentSizeDeferrer3 {
    void operator()(EAXREVERBPROPERTIES& props, float const flEnvironmentSize) const
    {
        if (props.flEnvironmentSize == flEnvironmentSize)
        {
            return;
        }

        const auto scale = flEnvironmentSize / props.flEnvironmentSize;
        props.ulEnvironment = EAX_ENVIRONMENT_UNDEFINED;
        props.flEnvironmentSize = flEnvironmentSize;

        if ((props.ulFlags & EAXREVERBFLAGS_DECAYTIMESCALE) != 0)
        {
            props.flDecayTime = std::clamp(
                props.flDecayTime * scale,
                EAXREVERB_MINDECAYTIME,
                EAXREVERB_MAXDECAYTIME);
        }

        if ((props.ulFlags & EAXREVERBFLAGS_REFLECTIONSSCALE) != 0 &&
            (props.ulFlags & EAXREVERBFLAGS_REFLECTIONSDELAYSCALE) != 0)
        {
            props.lReflections = std::clamp(
                props.lReflections - gsl::narrow_cast<eax_long>(gain_to_level_mb(scale)),
                EAXREVERB_MINREFLECTIONS,
                EAXREVERB_MAXREFLECTIONS);
        }

        if ((props.ulFlags & EAXREVERBFLAGS_REFLECTIONSDELAYSCALE) != 0)
        {
            props.flReflectionsDelay = std::clamp(
                props.flReflectionsDelay * scale,
                EAXREVERB_MINREFLECTIONSDELAY,
                EAXREVERB_MAXREFLECTIONSDELAY);
        }

        if ((props.ulFlags & EAXREVERBFLAGS_REVERBSCALE) != 0)
        {
            const auto log_scalar = ((props.ulFlags & EAXREVERBFLAGS_DECAYTIMESCALE) != 0) ? 2'000.0F : 3'000.0F;
            props.lReverb = std::clamp(
                props.lReverb - gsl::narrow_cast<eax_long>(std::log10(scale) * log_scalar),
                EAXREVERB_MINREVERB,
                EAXREVERB_MAXREVERB);
        }

        if ((props.ulFlags & EAXREVERBFLAGS_REVERBDELAYSCALE) != 0)
        {
            props.flReverbDelay = std::clamp(
                props.flReverbDelay * scale,
                EAXREVERB_MINREVERBDELAY,
                EAXREVERB_MAXREVERBDELAY);
        }

        if ((props.ulFlags & EAXREVERBFLAGS_ECHOTIMESCALE) != 0)
        {
            props.flEchoTime = std::clamp(
                props.flEchoTime * scale,
                EAXREVERB_MINECHOTIME,
                EAXREVERB_MAXECHOTIME);
        }

        if ((props.ulFlags & EAXREVERBFLAGS_MODULATIONTIMESCALE) != 0)
        {
            props.flModulationTime = std::clamp(
                props.flModulationTime * scale,
                EAXREVERB_MINMODULATIONTIME,
                EAXREVERB_MAXMODULATIONTIME);
        }
    }
}; // EnvironmentSizeDeferrer3

} // namespace

[[noreturn]]
void EaxReverbCommitter::fail(const std::string_view message)
{ throw EaxReverbEffectException{message}; }

void EaxReverbCommitter::translate(const EAX_REVERBPROPERTIES& src, EAXREVERBPROPERTIES& dst) noexcept
{
    assert_check(src.environment <= EAX1REVERB_MAXENVIRONMENT);
    dst = EAXREVERB_PRESETS[src.environment];
    dst.flDecayTime = src.fDecayTime_sec;
    dst.flDecayHFRatio = src.fDamping;
    dst.lReverb = gsl::narrow_cast<int>(std::min(gain_to_level_mb(src.fVolume), 0.0f));
}

void EaxReverbCommitter::translate(const EAX20LISTENERPROPERTIES& src, EAXREVERBPROPERTIES& dst) noexcept
{
    assert_check(src.dwEnvironment <= EAX1REVERB_MAXENVIRONMENT);
    dst = EAXREVERB_PRESETS[src.dwEnvironment];
    dst.ulEnvironment = src.dwEnvironment;
    dst.flEnvironmentSize = src.flEnvironmentSize;
    dst.flEnvironmentDiffusion = src.flEnvironmentDiffusion;
    dst.lRoom = src.lRoom;
    dst.lRoomHF = src.lRoomHF;
    dst.flDecayTime = src.flDecayTime;
    dst.flDecayHFRatio = src.flDecayHFRatio;
    dst.lReflections = src.lReflections;
    dst.flReflectionsDelay = src.flReflectionsDelay;
    dst.lReverb = src.lReverb;
    dst.flReverbDelay = src.flReverbDelay;
    dst.flAirAbsorptionHF = src.flAirAbsorptionHF;
    dst.flRoomRolloffFactor = src.flRoomRolloffFactor;
    dst.ulFlags = src.dwFlags;
}

auto EaxReverbCommitter::commit(const EAX_REVERBPROPERTIES &props) const -> bool
{
    EAXREVERBPROPERTIES dst{};
    translate(props, dst);
    return commit(dst);
}

auto EaxReverbCommitter::commit(const EAX20LISTENERPROPERTIES &props) const -> bool
{
    EAXREVERBPROPERTIES dst{};
    translate(props, dst);
    return commit(dst);
}

auto EaxReverbCommitter::commit(const EAXREVERBPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXREVERBPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    mEaxProps = props;

    const auto size = props.flEnvironmentSize;
    const auto density = (size * size * size) / 16.0f;
    mAlProps = ReverbProps{
        .Density = std::min(density, AL_EAXREVERB_MAX_DENSITY),
        .Diffusion = props.flEnvironmentDiffusion,
        .Gain = level_mb_to_gain(gsl::narrow_cast<float>(props.lRoom)),
        .GainHF = level_mb_to_gain(gsl::narrow_cast<float>(props.lRoomHF)),
        .GainLF = level_mb_to_gain(gsl::narrow_cast<float>(props.lRoomLF)),
        .DecayTime = props.flDecayTime,
        .DecayHFRatio = props.flDecayHFRatio,
        .DecayLFRatio = props.flDecayLFRatio,
        .ReflectionsGain = level_mb_to_gain(gsl::narrow_cast<float>(props.lReflections)),
        .ReflectionsDelay = props.flReflectionsDelay,
        .ReflectionsPan = {props.vReflectionsPan.x, props.vReflectionsPan.y,
            props.vReflectionsPan.z},
        .LateReverbGain = level_mb_to_gain(gsl::narrow_cast<float>(props.lReverb)),
        .LateReverbDelay = props.flReverbDelay,
        .LateReverbPan = {props.vReverbPan.x, props.vReverbPan.y, props.vReverbPan.z},
        .EchoTime = props.flEchoTime,
        .EchoDepth = props.flEchoDepth,
        .ModulationTime = props.flModulationTime,
        .ModulationDepth = props.flModulationDepth,
        .AirAbsorptionGainHF = level_mb_to_gain(props.flAirAbsorptionHF),
        .HFReference = props.flHFReference,
        .LFReference = props.flLFReference,
        .RoomRolloffFactor = props.flRoomRolloffFactor,
        .DecayHFLimit = ((props.ulFlags & EAXREVERBFLAGS_DECAYHFLIMIT) != 0)};
    if(EaxTraceCommits) [[unlikely]]
    {
        const auto &ret = std::get<ReverbProps>(mAlProps);
        TRACE("Reverb commit:\n"
            "  Density: {:f}\n"
            "  Diffusion: {:f}\n"
            "  Gain: {:f}\n"
            "  GainHF: {:f}\n"
            "  GainLF: {:f}\n"
            "  DecayTime: {:f}\n"
            "  DecayHFRatio: {:f}\n"
            "  DecayLFRatio: {:f}\n"
            "  ReflectionsGain: {:f}\n"
            "  ReflectionsDelay: {:f}\n"
            "  ReflectionsPan: [{}, {}, {}]\n"
            "  LateReverbGain: {:f}\n"
            "  LateReverbDelay: {:f}\n"
            "  LateReverbPan: [{}, {}, {}]\n"
            "  EchoTime: {:f}\n"
            "  EchoDepth: {:f}\n"
            "  ModulationTime: {:f}\n"
            "  ModulationDepth: {:f}\n"
            "  AirAbsorptionGainHF: {:f}\n"
            "  HFReference: {:f}\n"
            "  LFReference: {:f}\n"
            "  RoomRolloffFactor: {:f}\n"
            "  DecayHFLimit: {}", ret.Density, ret.Diffusion, ret.Gain, ret.GainHF, ret.GainLF,
            ret.DecayTime, ret.DecayHFRatio, ret.DecayLFRatio, ret.ReflectionsGain,
            ret.ReflectionsDelay, ret.ReflectionsPan[0], ret.ReflectionsPan[1],
            ret.ReflectionsPan[2], ret.LateReverbGain, ret.LateReverbDelay, ret.LateReverbPan[0],
            ret.LateReverbPan[1], ret.LateReverbPan[2], ret.EchoTime, ret.EchoDepth,
            ret.ModulationTime, ret.ModulationDepth, ret.AirAbsorptionGainHF, ret.HFReference,
            ret.LFReference, ret.RoomRolloffFactor, ret.DecayHFLimit ? "true" : "false");
    }

    return true;
}

void EaxReverbCommitter::SetDefaults(EAX_REVERBPROPERTIES &props)
{
    props = EAX1REVERB_PRESETS[EAX_ENVIRONMENT_GENERIC];
}

void EaxReverbCommitter::SetDefaults(EAX20LISTENERPROPERTIES &props)
{
    props = EAX2REVERB_PRESETS[EAX2_ENVIRONMENT_GENERIC];
    props.lRoom = -10'000_eax_long;
}

void EaxReverbCommitter::SetDefaults(EAXREVERBPROPERTIES &props)
{
    props = EAXREVERB_PRESETS[EAX_ENVIRONMENT_GENERIC];
}

void EaxReverbCommitter::SetDefaults(EaxEffectProps &props)
{
    SetDefaults(props.emplace<EAXREVERBPROPERTIES>());
}


void EaxReverbCommitter::Get(const EaxCall &call, const EAX_REVERBPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case DSPROPERTY_EAX_ALL: call.store(props); break;
    case DSPROPERTY_EAX_ENVIRONMENT: call.store(props.environment); break;
    case DSPROPERTY_EAX_VOLUME: call.store(props.fVolume); break;
    case DSPROPERTY_EAX_DECAYTIME: call.store(props.fDecayTime_sec); break;
    case DSPROPERTY_EAX_DAMPING: call.store(props.fDamping); break;
    default: fail_unknown_property_id();
    }
}

void EaxReverbCommitter::Get(const EaxCall &call, const EAX20LISTENERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case DSPROPERTY_EAX20LISTENER_NONE: break;
    case DSPROPERTY_EAX20LISTENER_ALLPARAMETERS: call.store(props); break;
    case DSPROPERTY_EAX20LISTENER_ROOM: call.store(props.lRoom); break;
    case DSPROPERTY_EAX20LISTENER_ROOMHF: call.store(props.lRoomHF); break;
    case DSPROPERTY_EAX20LISTENER_ROOMROLLOFFFACTOR: call.store(props.flRoomRolloffFactor); break;
    case DSPROPERTY_EAX20LISTENER_DECAYTIME: call.store(props.flDecayTime); break;
    case DSPROPERTY_EAX20LISTENER_DECAYHFRATIO: call.store(props.flDecayHFRatio); break;
    case DSPROPERTY_EAX20LISTENER_REFLECTIONS: call.store(props.lReflections); break;
    case DSPROPERTY_EAX20LISTENER_REFLECTIONSDELAY: call.store(props.flReflectionsDelay); break;
    case DSPROPERTY_EAX20LISTENER_REVERB: call.store(props.lReverb); break;
    case DSPROPERTY_EAX20LISTENER_REVERBDELAY: call.store(props.flReverbDelay); break;
    case DSPROPERTY_EAX20LISTENER_ENVIRONMENT: call.store(props.dwEnvironment); break;
    case DSPROPERTY_EAX20LISTENER_ENVIRONMENTSIZE: call.store(props.flEnvironmentSize); break;
    case DSPROPERTY_EAX20LISTENER_ENVIRONMENTDIFFUSION: call.store(props.flEnvironmentDiffusion); break;
    case DSPROPERTY_EAX20LISTENER_AIRABSORPTIONHF: call.store(props.flAirAbsorptionHF); break;
    case DSPROPERTY_EAX20LISTENER_FLAGS: call.store(props.dwFlags); break;
    default: fail_unknown_property_id();
    }
}

void EaxReverbCommitter::Get(const EaxCall &call, const EAXREVERBPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXREVERB_NONE: break;
    case EAXREVERB_ALLPARAMETERS: call.store(props); break;
    case EAXREVERB_ENVIRONMENT: call.store(props.ulEnvironment); break;
    case EAXREVERB_ENVIRONMENTSIZE: call.store(props.flEnvironmentSize); break;
    case EAXREVERB_ENVIRONMENTDIFFUSION: call.store(props.flEnvironmentDiffusion); break;
    case EAXREVERB_ROOM: call.store(props.lRoom); break;
    case EAXREVERB_ROOMHF: call.store(props.lRoomHF); break;
    case EAXREVERB_ROOMLF: call.store(props.lRoomLF); break;
    case EAXREVERB_DECAYTIME: call.store(props.flDecayTime); break;
    case EAXREVERB_DECAYHFRATIO: call.store(props.flDecayHFRatio); break;
    case EAXREVERB_DECAYLFRATIO: call.store(props.flDecayLFRatio); break;
    case EAXREVERB_REFLECTIONS: call.store(props.lReflections); break;
    case EAXREVERB_REFLECTIONSDELAY: call.store(props.flReflectionsDelay); break;
    case EAXREVERB_REFLECTIONSPAN: call.store(props.vReflectionsPan); break;
    case EAXREVERB_REVERB: call.store(props.lReverb); break;
    case EAXREVERB_REVERBDELAY: call.store(props.flReverbDelay); break;
    case EAXREVERB_REVERBPAN: call.store(props.vReverbPan); break;
    case EAXREVERB_ECHOTIME: call.store(props.flEchoTime); break;
    case EAXREVERB_ECHODEPTH: call.store(props.flEchoDepth); break;
    case EAXREVERB_MODULATIONTIME: call.store(props.flModulationTime); break;
    case EAXREVERB_MODULATIONDEPTH: call.store(props.flModulationDepth); break;
    case EAXREVERB_AIRABSORPTIONHF: call.store(props.flAirAbsorptionHF); break;
    case EAXREVERB_HFREFERENCE: call.store(props.flHFReference); break;
    case EAXREVERB_LFREFERENCE: call.store(props.flLFReference); break;
    case EAXREVERB_ROOMROLLOFFFACTOR: call.store(props.flRoomRolloffFactor); break;
    case EAXREVERB_FLAGS: call.store(props.ulFlags); break;
    default: fail_unknown_property_id();
    }
}


void EaxReverbCommitter::Set(const EaxCall &call, EAX_REVERBPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case DSPROPERTY_EAX_ALL: defer<AllValidator1>(call, props); break;
    case DSPROPERTY_EAX_ENVIRONMENT: defer<EnvironmentValidator1>(call, props.environment); break;
    case DSPROPERTY_EAX_VOLUME: defer<VolumeValidator>(call, props.fVolume); break;
    case DSPROPERTY_EAX_DECAYTIME: defer<DecayTimeValidator>(call, props.fDecayTime_sec); break;
    case DSPROPERTY_EAX_DAMPING: defer<DampingValidator>(call, props.fDamping); break;
    default: fail_unknown_property_id();
    }
}

void EaxReverbCommitter::Set(const EaxCall &call, EAX20LISTENERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case DSPROPERTY_EAX20LISTENER_NONE: break;
    case DSPROPERTY_EAX20LISTENER_ALLPARAMETERS: defer<AllValidator2>(call, props); break;
    case DSPROPERTY_EAX20LISTENER_ROOM: defer<RoomValidator>(call, props.lRoom); break;
    case DSPROPERTY_EAX20LISTENER_ROOMHF: defer<RoomHFValidator>(call, props.lRoomHF); break;
    case DSPROPERTY_EAX20LISTENER_ROOMROLLOFFFACTOR: defer<RoomRolloffFactorValidator>(call, props.flRoomRolloffFactor); break;
    case DSPROPERTY_EAX20LISTENER_DECAYTIME: defer<DecayTimeValidator>(call, props.flDecayTime); break;
    case DSPROPERTY_EAX20LISTENER_DECAYHFRATIO: defer<DecayHFRatioValidator>(call, props.flDecayHFRatio); break;
    case DSPROPERTY_EAX20LISTENER_REFLECTIONS: defer<ReflectionsValidator>(call, props.lReflections); break;
    case DSPROPERTY_EAX20LISTENER_REFLECTIONSDELAY: defer<ReflectionsDelayValidator>(call, props.flReverbDelay); break;
    case DSPROPERTY_EAX20LISTENER_REVERB: defer<ReverbValidator>(call, props.lReverb); break;
    case DSPROPERTY_EAX20LISTENER_REVERBDELAY: defer<ReverbDelayValidator>(call, props.flReverbDelay); break;
    case DSPROPERTY_EAX20LISTENER_ENVIRONMENT: defer<EnvironmentValidator1, EnvironmentDeferrer2>(call, props, props.dwEnvironment); break;
    case DSPROPERTY_EAX20LISTENER_ENVIRONMENTSIZE: defer<EnvironmentSizeValidator, EnvironmentSizeDeferrer2>(call, props, props.flEnvironmentSize); break;
    case DSPROPERTY_EAX20LISTENER_ENVIRONMENTDIFFUSION: defer<EnvironmentDiffusionValidator>(call, props.flEnvironmentDiffusion); break;
    case DSPROPERTY_EAX20LISTENER_AIRABSORPTIONHF: defer<AirAbsorptionHFValidator>(call, props.flAirAbsorptionHF); break;
    case DSPROPERTY_EAX20LISTENER_FLAGS: defer<FlagsValidator2>(call, props.dwFlags); break;
    default: fail_unknown_property_id();
    }
}

void EaxReverbCommitter::Set(const EaxCall &call, EAXREVERBPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXREVERB_NONE: break;
    case EAXREVERB_ALLPARAMETERS: defer<AllValidator3>(call, props); break;
    case EAXREVERB_ENVIRONMENT: defer<EnvironmentValidator3, EnvironmentDeferrer3>(call, props, props.ulEnvironment); break;
    case EAXREVERB_ENVIRONMENTSIZE: defer<EnvironmentSizeValidator, EnvironmentSizeDeferrer3>(call, props, props.flEnvironmentSize); break;
    case EAXREVERB_ENVIRONMENTDIFFUSION: defer3<EnvironmentDiffusionValidator>(call, props, props.flEnvironmentDiffusion); break;
    case EAXREVERB_ROOM: defer3<RoomValidator>(call, props, props.lRoom); break;
    case EAXREVERB_ROOMHF: defer3<RoomHFValidator>(call, props, props.lRoomHF); break;
    case EAXREVERB_ROOMLF: defer3<RoomLFValidator>(call, props, props.lRoomLF); break;
    case EAXREVERB_DECAYTIME: defer3<DecayTimeValidator>(call, props, props.flDecayTime); break;
    case EAXREVERB_DECAYHFRATIO: defer3<DecayHFRatioValidator>(call, props, props.flDecayHFRatio); break;
    case EAXREVERB_DECAYLFRATIO: defer3<DecayLFRatioValidator>(call, props, props.flDecayLFRatio); break;
    case EAXREVERB_REFLECTIONS: defer3<ReflectionsValidator>(call, props, props.lReflections); break;
    case EAXREVERB_REFLECTIONSDELAY: defer3<ReflectionsDelayValidator>(call, props, props.flReflectionsDelay); break;
    case EAXREVERB_REFLECTIONSPAN: defer3<VectorValidator>(call, props, props.vReflectionsPan); break;
    case EAXREVERB_REVERB: defer3<ReverbValidator>(call, props, props.lReverb); break;
    case EAXREVERB_REVERBDELAY: defer3<ReverbDelayValidator>(call, props, props.flReverbDelay); break;
    case EAXREVERB_REVERBPAN: defer3<VectorValidator>(call, props, props.vReverbPan); break;
    case EAXREVERB_ECHOTIME: defer3<EchoTimeValidator>(call, props, props.flEchoTime); break;
    case EAXREVERB_ECHODEPTH: defer3<EchoDepthValidator>(call, props, props.flEchoDepth); break;
    case EAXREVERB_MODULATIONTIME: defer3<ModulationTimeValidator>(call, props, props.flModulationTime); break;
    case EAXREVERB_MODULATIONDEPTH: defer3<ModulationDepthValidator>(call, props, props.flModulationDepth); break;
    case EAXREVERB_AIRABSORPTIONHF: defer3<AirAbsorptionHFValidator>(call, props, props.flAirAbsorptionHF); break;
    case EAXREVERB_HFREFERENCE: defer3<HFReferenceValidator>(call, props, props.flHFReference); break;
    case EAXREVERB_LFREFERENCE: defer3<LFReferenceValidator>(call, props, props.flLFReference); break;
    case EAXREVERB_ROOMROLLOFFFACTOR: defer3<RoomRolloffFactorValidator>(call, props, props.flRoomRolloffFactor); break;
    case EAXREVERB_FLAGS: defer3<FlagsValidator3>(call, props, props.ulFlags); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
