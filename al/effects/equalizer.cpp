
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
    enum class EqualizerParamF : ALenum {
        LowGain = AL_EQUALIZER_LOW_GAIN,
        LowCutoff = AL_EQUALIZER_LOW_CUTOFF,
        Mid1Gain = AL_EQUALIZER_MID1_GAIN,
        Mid1Center = AL_EQUALIZER_MID1_CENTER,
        Mid1Width = AL_EQUALIZER_MID1_WIDTH,
        Mid2Gain = AL_EQUALIZER_MID2_GAIN,
        Mid2Center = AL_EQUALIZER_MID2_CENTER,
        Mid2Width = AL_EQUALIZER_MID2_WIDTH,
        HighGain = AL_EQUALIZER_HIGH_GAIN,
        HighCutoff = AL_EQUALIZER_HIGH_CUTOFF,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(EqualizerParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case EqualizerParamF::LowGain:
        case EqualizerParamF::LowCutoff:
        case EqualizerParamF::Mid1Gain:
        case EqualizerParamF::Mid1Center:
        case EqualizerParamF::Mid1Width:
        case EqualizerParamF::Mid2Gain:
        case EqualizerParamF::Mid2Center:
        case EqualizerParamF::Mid2Width:
        case EqualizerParamF::HighGain:
        case EqualizerParamF::HighCutoff:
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

void EqualizerEffectHandler::SetParam(al::Context& context, EqualizerProps&, ALenum const param, int const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid equalizer integer property {:#04x}", as_unsigned(param)); }
void EqualizerEffectHandler::SetParam(al::Context& context, EqualizerProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, EqualizerParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(EqualizerParamF{param})
    {
    case EqualizerParamF::LowGain:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_LOW_GAIN and values[0] <= AL_EQUALIZER_MAX_LOW_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Equalizer low-band gain out of range");
        props.LowGain = values[0];
        return;

    case EqualizerParamF::LowCutoff:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_LOW_CUTOFF
            and values[0] <= AL_EQUALIZER_MAX_LOW_CUTOFF))
            context.throw_error(AL_INVALID_VALUE, "Equalizer low-band cutoff out of range");
        props.LowCutoff = values[0];
        return;

    case EqualizerParamF::Mid1Gain:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_MID1_GAIN and values[0] <= AL_EQUALIZER_MAX_MID1_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Equalizer mid1-band gain out of range");
        props.Mid1Gain = values[0];
        return;

    case EqualizerParamF::Mid1Center:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_MID1_CENTER
            and values[0] <= AL_EQUALIZER_MAX_MID1_CENTER))
            context.throw_error(AL_INVALID_VALUE, "Equalizer mid1-band center out of range");
        props.Mid1Center = values[0];
        return;

    case EqualizerParamF::Mid1Width:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_MID1_WIDTH
            and values[0] <= AL_EQUALIZER_MAX_MID1_WIDTH))
            context.throw_error(AL_INVALID_VALUE, "Equalizer mid1-band width out of range");
        props.Mid1Width = values[0];
        return;

    case EqualizerParamF::Mid2Gain:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_MID2_GAIN and values[0] <= AL_EQUALIZER_MAX_MID2_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Equalizer mid2-band gain out of range");
        props.Mid2Gain = values[0];
        return;

    case EqualizerParamF::Mid2Center:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_MID2_CENTER
            and values[0] <= AL_EQUALIZER_MAX_MID2_CENTER))
            context.throw_error(AL_INVALID_VALUE, "Equalizer mid2-band center out of range");
        props.Mid2Center = values[0];
        return;

    case EqualizerParamF::Mid2Width:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_MID2_WIDTH
            and values[0] <= AL_EQUALIZER_MAX_MID2_WIDTH))
            context.throw_error(AL_INVALID_VALUE, "Equalizer mid2-band width out of range");
        props.Mid2Width = values[0];
        return;

    case EqualizerParamF::HighGain:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_HIGH_GAIN and values[0] <= AL_EQUALIZER_MAX_HIGH_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Equalizer high-band gain out of range");
        props.HighGain = values[0];
        return;

    case EqualizerParamF::HighCutoff:
        CheckSize(1);
        if(!(values[0] >= AL_EQUALIZER_MIN_HIGH_CUTOFF
            and values[0] <= AL_EQUALIZER_MAX_HIGH_CUTOFF))
            context.throw_error(AL_INVALID_VALUE, "Equalizer high-band cutoff out of range");
        props.HighCutoff = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid equalizer float property {:#04x}",
        as_unsigned(param));
}

void EqualizerEffectHandler::GetParam(al::Context& context, EqualizerProps const&, ALenum const param, int*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid equalizer integer property {:#04x}", as_unsigned(param)); }
void EqualizerEffectHandler::GetParam(al::Context& context, EqualizerProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, EqualizerParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(EqualizerParamF{param})
    {
    case EqualizerParamF::LowGain: CheckSize(1); values[0] = props.LowGain; return;
    case EqualizerParamF::LowCutoff: CheckSize(1); values[0] = props.LowCutoff; return;
    case EqualizerParamF::Mid1Gain: CheckSize(1); values[0] = props.Mid1Gain; return;
    case EqualizerParamF::Mid1Center: CheckSize(1); values[0] = props.Mid1Center; return;
    case EqualizerParamF::Mid1Width: CheckSize(1); values[0] = props.Mid1Width; return;
    case EqualizerParamF::Mid2Gain: CheckSize(1); values[0] = props.Mid2Gain; return;
    case EqualizerParamF::Mid2Center: CheckSize(1); values[0] = props.Mid2Center; return;
    case EqualizerParamF::Mid2Width: CheckSize(1); values[0] = props.Mid2Width; return;
    case EqualizerParamF::HighGain: CheckSize(1); values[0] = props.HighGain; return;
    case EqualizerParamF::HighCutoff: CheckSize(1); values[0] = props.HighCutoff; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid equalizer float property {:#04x}",
        as_unsigned(param));
}


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxEqualizerException final : EaxException {
    explicit EaxEqualizerException(std::string_view const message)
        : EaxException{"EAX_EQUALIZER_EFFECT", message}
    { }
};

struct LowGainValidator {
    void operator()(eax_long const lLowGain) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Low Gain",
            lLowGain,
            EAXEQUALIZER_MINLOWGAIN,
            EAXEQUALIZER_MAXLOWGAIN);
    }
}; // LowGainValidator

struct LowCutOffValidator {
    void operator()(float const flLowCutOff) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Low Cutoff",
            flLowCutOff,
            EAXEQUALIZER_MINLOWCUTOFF,
            EAXEQUALIZER_MAXLOWCUTOFF);
    }
}; // LowCutOffValidator

struct Mid1GainValidator {
    void operator()(eax_long const lMid1Gain) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Mid1 Gain",
            lMid1Gain,
            EAXEQUALIZER_MINMID1GAIN,
            EAXEQUALIZER_MAXMID1GAIN);
    }
}; // Mid1GainValidator

struct Mid1CenterValidator {
    void operator()(float const flMid1Center) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Mid1 Center",
            flMid1Center,
            EAXEQUALIZER_MINMID1CENTER,
            EAXEQUALIZER_MAXMID1CENTER);
    }
}; // Mid1CenterValidator

struct Mid1WidthValidator {
    void operator()(float const flMid1Width) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Mid1 Width",
            flMid1Width,
            EAXEQUALIZER_MINMID1WIDTH,
            EAXEQUALIZER_MAXMID1WIDTH);
    }
}; // Mid1WidthValidator

struct Mid2GainValidator {
    void operator()(eax_long const lMid2Gain) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Mid2 Gain",
            lMid2Gain,
            EAXEQUALIZER_MINMID2GAIN,
            EAXEQUALIZER_MAXMID2GAIN);
    }
}; // Mid2GainValidator

struct Mid2CenterValidator {
    void operator()(float const flMid2Center) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Mid2 Center",
            flMid2Center,
            EAXEQUALIZER_MINMID2CENTER,
            EAXEQUALIZER_MAXMID2CENTER);
    }
}; // Mid2CenterValidator

struct Mid2WidthValidator {
    void operator()(float const flMid2Width) const
    {
        eax_validate_range<EaxEqualizerException>(
            "Mid2 Width",
            flMid2Width,
            EAXEQUALIZER_MINMID2WIDTH,
            EAXEQUALIZER_MAXMID2WIDTH);
    }
}; // Mid2WidthValidator

struct HighGainValidator {
    void operator()(eax_long const lHighGain) const
    {
        eax_validate_range<EaxEqualizerException>(
            "High Gain",
            lHighGain,
            EAXEQUALIZER_MINHIGHGAIN,
            EAXEQUALIZER_MAXHIGHGAIN);
    }
}; // HighGainValidator

struct HighCutOffValidator {
    void operator()(float const flHighCutOff) const
    {
        eax_validate_range<EaxEqualizerException>(
            "High Cutoff",
            flHighCutOff,
            EAXEQUALIZER_MINHIGHCUTOFF,
            EAXEQUALIZER_MAXHIGHCUTOFF);
    }
}; // HighCutOffValidator

struct AllValidator {
    void operator()(const EAXEQUALIZERPROPERTIES& all) const
    {
        LowGainValidator{}(all.lLowGain);
        LowCutOffValidator{}(all.flLowCutOff);
        Mid1GainValidator{}(all.lMid1Gain);
        Mid1CenterValidator{}(all.flMid1Center);
        Mid1WidthValidator{}(all.flMid1Width);
        Mid2GainValidator{}(all.lMid2Gain);
        Mid2CenterValidator{}(all.flMid2Center);
        Mid2WidthValidator{}(all.flMid2Width);
        HighGainValidator{}(all.lHighGain);
        HighCutOffValidator{}(all.flHighCutOff);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxEqualizerCommitter::fail(std::string_view const message)
{ throw EaxEqualizerException{message}; }

template<>
auto EaxEqualizerCommitter::commit(const EAXEQUALIZERPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXEQUALIZERPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    mEaxProps = props;
    mAlProps = EqualizerProps{
        .LowCutoff = props.flLowCutOff,
        .LowGain = level_mb_to_gain(gsl::narrow_cast<float>(props.lLowGain)),
        .Mid1Center = props.flMid1Center,
        .Mid1Gain = level_mb_to_gain(gsl::narrow_cast<float>(props.lMid1Gain)),
        .Mid1Width = props.flMid1Width,
        .Mid2Center = props.flMid2Center,
        .Mid2Gain = level_mb_to_gain(gsl::narrow_cast<float>(props.lMid2Gain)),
        .Mid2Width = props.flMid2Width,
        .HighCutoff = props.flHighCutOff,
        .HighGain = level_mb_to_gain(gsl::narrow_cast<float>(props.lHighGain))};

    return true;
}

template<>
void EaxEqualizerCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXEQUALIZERPROPERTIES{
        .lLowGain = EAXEQUALIZER_DEFAULTLOWGAIN,
        .flLowCutOff = EAXEQUALIZER_DEFAULTLOWCUTOFF,
        .lMid1Gain = EAXEQUALIZER_DEFAULTMID1GAIN,
        .flMid1Center = EAXEQUALIZER_DEFAULTMID1CENTER,
        .flMid1Width = EAXEQUALIZER_DEFAULTMID1WIDTH,
        .lMid2Gain = EAXEQUALIZER_DEFAULTMID2GAIN,
        .flMid2Center = EAXEQUALIZER_DEFAULTMID2CENTER,
        .flMid2Width = EAXEQUALIZER_DEFAULTMID2WIDTH,
        .lHighGain = EAXEQUALIZER_DEFAULTHIGHGAIN,
        .flHighCutOff = EAXEQUALIZER_DEFAULTHIGHCUTOFF};
}

template<>
void EaxEqualizerCommitter::Get(const EaxCall &call, const EAXEQUALIZERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXEQUALIZER_NONE: break;
    case EAXEQUALIZER_ALLPARAMETERS: call.store(props); break;
    case EAXEQUALIZER_LOWGAIN: call.store(props.lLowGain); break;
    case EAXEQUALIZER_LOWCUTOFF: call.store(props.flLowCutOff); break;
    case EAXEQUALIZER_MID1GAIN: call.store(props.lMid1Gain); break;
    case EAXEQUALIZER_MID1CENTER: call.store(props.flMid1Center); break;
    case EAXEQUALIZER_MID1WIDTH: call.store(props.flMid1Width); break;
    case EAXEQUALIZER_MID2GAIN: call.store(props.lMid2Gain); break;
    case EAXEQUALIZER_MID2CENTER: call.store(props.flMid2Center); break;
    case EAXEQUALIZER_MID2WIDTH: call.store(props.flMid2Width); break;
    case EAXEQUALIZER_HIGHGAIN: call.store(props.lHighGain); break;
    case EAXEQUALIZER_HIGHCUTOFF: call.store(props.flHighCutOff); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxEqualizerCommitter::Set(const EaxCall &call, EAXEQUALIZERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXEQUALIZER_NONE: break;
    case EAXEQUALIZER_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXEQUALIZER_LOWGAIN: defer<LowGainValidator>(call, props.lLowGain); break;
    case EAXEQUALIZER_LOWCUTOFF: defer<LowCutOffValidator>(call, props.flLowCutOff); break;
    case EAXEQUALIZER_MID1GAIN: defer<Mid1GainValidator>(call, props.lMid1Gain); break;
    case EAXEQUALIZER_MID1CENTER: defer<Mid1CenterValidator>(call, props.flMid1Center); break;
    case EAXEQUALIZER_MID1WIDTH: defer<Mid1WidthValidator>(call, props.flMid1Width); break;
    case EAXEQUALIZER_MID2GAIN: defer<Mid2GainValidator>(call, props.lMid2Gain); break;
    case EAXEQUALIZER_MID2CENTER: defer<Mid2CenterValidator>(call, props.flMid2Center); break;
    case EAXEQUALIZER_MID2WIDTH: defer<Mid2WidthValidator>(call, props.flMid2Width); break;
    case EAXEQUALIZER_HIGHGAIN: defer<HighGainValidator>(call, props.lHighGain); break;
    case EAXEQUALIZER_HIGHCUTOFF: defer<HighCutOffValidator>(call, props.flHighCutOff); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
