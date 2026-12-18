
#include "config.h"

#if ALSOFT_EAX
#include "al/eax/api.h"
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
import gsl;
import numeric;
import opthelpers;

#else

#include <string_view>
#include <variant>

#include "AL/al.h"
#include "AL/efx.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "core/effects/base.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {
    enum class DistortionParamF : ALenum {
        Edge = AL_DISTORTION_EDGE,
        Gain = AL_DISTORTION_GAIN,
        LowpassCutoff = AL_DISTORTION_LOWPASS_CUTOFF,
        EqCenter = AL_DISTORTION_EQCENTER,
        EqBandwidth = AL_DISTORTION_EQBANDWIDTH,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(DistortionParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case DistortionParamF::Edge:
        case DistortionParamF::Gain:
        case DistortionParamF::LowpassCutoff:
        case DistortionParamF::EqCenter:
        case DistortionParamF::EqBandwidth:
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

void DistortionEffectHandler::SetParam(al::Context& context, DistortionProps&, ALenum const param, int const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid distortion integer property {:#04x}", as_unsigned(param)); }

void DistortionEffectHandler::SetParam(al::Context& context, DistortionProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, DistortionParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(DistortionParamF{param})
    {
    case DistortionParamF::Edge:
        CheckSize(1);
        if(!(values[0] >= AL_DISTORTION_MIN_EDGE and values[0] <= AL_DISTORTION_MAX_EDGE))
            context.throw_error(AL_INVALID_VALUE, "Distortion edge out of range");
        props.Edge = values[0];
        return;

    case DistortionParamF::Gain:
        CheckSize(1);
        if(!(values[0] >= AL_DISTORTION_MIN_GAIN and values[0] <= AL_DISTORTION_MAX_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Distortion gain out of range");
        props.Gain = values[0];
        return;

    case DistortionParamF::LowpassCutoff:
        CheckSize(1);
        if(!(values[0] >= AL_DISTORTION_MIN_LOWPASS_CUTOFF
            and values[0] <= AL_DISTORTION_MAX_LOWPASS_CUTOFF))
            context.throw_error(AL_INVALID_VALUE, "Distortion low-pass cutoff out of range");
        props.LowpassCutoff = values[0];
        return;

    case DistortionParamF::EqCenter:
        CheckSize(1);
        if(!(values[0] >= AL_DISTORTION_MIN_EQCENTER and values[0] <= AL_DISTORTION_MAX_EQCENTER))
            context.throw_error(AL_INVALID_VALUE, "Distortion EQ center out of range");
        props.EQCenter = values[0];
        return;

    case DistortionParamF::EqBandwidth:
        CheckSize(1);
        if(!(values[0] >= AL_DISTORTION_MIN_EQBANDWIDTH
            and values[0] <= AL_DISTORTION_MAX_EQBANDWIDTH))
            context.throw_error(AL_INVALID_VALUE, "Distortion EQ bandwidth out of range");
        props.EQBandwidth = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid distortion float property {:#04x}",
        as_unsigned(param));
}

void DistortionEffectHandler::GetParam(al::Context& context, DistortionProps const&, ALenum const param, int*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid distortion integer property {:#04x}", as_unsigned(param)); }

void DistortionEffectHandler::GetParam(al::Context& context, DistortionProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, DistortionParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(DistortionParamF{param})
    {
    case DistortionParamF::Edge: CheckSize(1); values[0] = props.Edge; return;
    case DistortionParamF::Gain: CheckSize(1); values[0] = props.Gain; return;
    case DistortionParamF::LowpassCutoff: CheckSize(1); values[0] = props.LowpassCutoff; return;
    case DistortionParamF::EqCenter: CheckSize(1); values[0] = props.EQCenter; return;
    case DistortionParamF::EqBandwidth: CheckSize(1); values[0] = props.EQBandwidth; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid distortion float property {:#04x}",
        as_unsigned(param));
}


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxDistortionException final : EaxException {
    explicit EaxDistortionException(std::string_view const message)
        : EaxException{"EAX_DISTORTION_EFFECT", message}
    { }
};

struct EdgeValidator {
    void operator()(float const flEdge) const
    {
        eax_validate_range<EaxDistortionException>(
            "Edge",
            flEdge,
            EAXDISTORTION_MINEDGE,
            EAXDISTORTION_MAXEDGE);
    }
}; // EdgeValidator

struct GainValidator {
    void operator()(eax_long const lGain) const
    {
        eax_validate_range<EaxDistortionException>(
            "Gain",
            lGain,
            EAXDISTORTION_MINGAIN,
            EAXDISTORTION_MAXGAIN);
    }
}; // GainValidator

struct LowPassCutOffValidator {
    void operator()(float const flLowPassCutOff) const
    {
        eax_validate_range<EaxDistortionException>(
            "Low-pass Cut-off",
            flLowPassCutOff,
            EAXDISTORTION_MINLOWPASSCUTOFF,
            EAXDISTORTION_MAXLOWPASSCUTOFF);
    }
}; // LowPassCutOffValidator

struct EqCenterValidator {
    void operator()(float const flEQCenter) const
    {
        eax_validate_range<EaxDistortionException>(
            "EQ Center",
            flEQCenter,
            EAXDISTORTION_MINEQCENTER,
            EAXDISTORTION_MAXEQCENTER);
    }
}; // EqCenterValidator

struct EqBandwidthValidator {
    void operator()(float const flEQBandwidth) const
    {
        eax_validate_range<EaxDistortionException>(
            "EQ Bandwidth",
            flEQBandwidth,
            EAXDISTORTION_MINEQBANDWIDTH,
            EAXDISTORTION_MAXEQBANDWIDTH);
    }
}; // EqBandwidthValidator

struct AllValidator {
    void operator()(const EAXDISTORTIONPROPERTIES& all) const
    {
        EdgeValidator{}(all.flEdge);
        GainValidator{}(all.lGain);
        LowPassCutOffValidator{}(all.flLowPassCutOff);
        EqCenterValidator{}(all.flEQCenter);
        EqBandwidthValidator{}(all.flEQBandwidth);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxDistortionCommitter::fail(std::string_view const message)
{ throw EaxDistortionException{message}; }

template<>
auto EaxDistortionCommitter::commit(const EAXDISTORTIONPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXDISTORTIONPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    mEaxProps = props;
    mAlProps = DistortionProps{
        .Edge = props.flEdge,
        .Gain = level_mb_to_gain(gsl::narrow_cast<float>(props.lGain)),
        .LowpassCutoff = props.flLowPassCutOff,
        .EQCenter = props.flEQCenter,
        .EQBandwidth = props.flEdge};

    return true;
}

template<>
void EaxDistortionCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXDISTORTIONPROPERTIES{
        .flEdge = EAXDISTORTION_DEFAULTEDGE,
        .lGain = EAXDISTORTION_DEFAULTGAIN,
        .flLowPassCutOff = EAXDISTORTION_DEFAULTLOWPASSCUTOFF,
        .flEQCenter = EAXDISTORTION_DEFAULTEQCENTER,
        .flEQBandwidth = EAXDISTORTION_DEFAULTEQBANDWIDTH};
}

template<>
void EaxDistortionCommitter::Get(const EaxCall &call, const EAXDISTORTIONPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXDISTORTION_NONE: break;
    case EAXDISTORTION_ALLPARAMETERS: call.store(props); break;
    case EAXDISTORTION_EDGE: call.store(props.flEdge); break;
    case EAXDISTORTION_GAIN: call.store(props.lGain); break;
    case EAXDISTORTION_LOWPASSCUTOFF: call.store(props.flLowPassCutOff); break;
    case EAXDISTORTION_EQCENTER: call.store(props.flEQCenter); break;
    case EAXDISTORTION_EQBANDWIDTH: call.store(props.flEQBandwidth); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxDistortionCommitter::Set(const EaxCall &call, EAXDISTORTIONPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXDISTORTION_NONE: break;
    case EAXDISTORTION_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXDISTORTION_EDGE: defer<EdgeValidator>(call, props.flEdge); break;
    case EAXDISTORTION_GAIN: defer<GainValidator>(call, props.lGain); break;
    case EAXDISTORTION_LOWPASSCUTOFF: defer<LowPassCutOffValidator>(call, props.flLowPassCutOff); break;
    case EAXDISTORTION_EQCENTER: defer<EqCenterValidator>(call, props.flEQCenter); break;
    case EAXDISTORTION_EQBANDWIDTH: defer<EqBandwidthValidator>(call, props.flEQBandwidth); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
