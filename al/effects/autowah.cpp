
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

#include "AL/efx.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "core/effects/base.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {
    enum class AutowahParamF : ALenum {
        AttackTime = AL_AUTOWAH_ATTACK_TIME,
        ReleaseTime = AL_AUTOWAH_RELEASE_TIME,
        Resonance = AL_AUTOWAH_RESONANCE,
        PeakGain = AL_AUTOWAH_PEAK_GAIN,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(AutowahParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case AutowahParamF::AttackTime:
        case AutowahParamF::ReleaseTime:
        case AutowahParamF::Resonance:
        case AutowahParamF::PeakGain:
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

void AutowahEffectHandler::SetParam(al::Context& context, AutowahProps&, ALenum const param, int const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid autowah integer property {:#04x}", as_unsigned(param)); }

void AutowahEffectHandler::SetParam(al::Context& context, AutowahProps& props, ALenum const param,
    float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, AutowahParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(AutowahParamF{param})
    {
    case AutowahParamF::AttackTime:
        CheckSize(1);
        if(!(values[0] >= AL_AUTOWAH_MIN_ATTACK_TIME and values[0] <= AL_AUTOWAH_MAX_ATTACK_TIME))
            context.throw_error(AL_INVALID_VALUE, "Autowah attack time out of range");
        props.AttackTime = values[0];
        return;

    case AutowahParamF::ReleaseTime:
        CheckSize(1);
        if(!(values[0] >= AL_AUTOWAH_MIN_RELEASE_TIME
            and values[0] <= AL_AUTOWAH_MAX_RELEASE_TIME))
            context.throw_error(AL_INVALID_VALUE, "Autowah release time out of range");
        props.ReleaseTime = values[0];
        return;

    case AutowahParamF::Resonance:
        CheckSize(1);
        if(!(values[0] >= AL_AUTOWAH_MIN_RESONANCE and values[0] <= AL_AUTOWAH_MAX_RESONANCE))
            context.throw_error(AL_INVALID_VALUE, "Autowah resonance out of range");
        props.Resonance = values[0];
        return;

    case AutowahParamF::PeakGain:
        CheckSize(1);
        if(!(values[0] >= AL_AUTOWAH_MIN_PEAK_GAIN and values[0] <= AL_AUTOWAH_MAX_PEAK_GAIN))
            context.throw_error(AL_INVALID_VALUE, "Autowah peak gain out of range");
        props.PeakGain = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid autowah float property {:#04x}",
        as_unsigned(param));
}

void AutowahEffectHandler::GetParam(al::Context& context, AutowahProps const&, ALenum const param, int*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid autowah integer property {:#04x}", as_unsigned(param)); }

void AutowahEffectHandler::GetParam(al::Context& context, AutowahProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, AutowahParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(AutowahParamF{param})
    {
    case AutowahParamF::AttackTime: CheckSize(1); values[0] = props.AttackTime; return;
    case AutowahParamF::ReleaseTime: CheckSize(1); values[0] = props.ReleaseTime; return;
    case AutowahParamF::Resonance: CheckSize(1); values[0] = props.Resonance; return;
    case AutowahParamF::PeakGain: CheckSize(1); values[0] = props.PeakGain; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid autowah float property {:#04x}",
        as_unsigned(param));
}

#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxAutowahException final : EaxException {
    explicit EaxAutowahException(std::string_view const message)
        : EaxException{"EAX_AUTOWAH_EFFECT", message}
    { }
};

struct AttackTimeValidator {
    void operator()(float flAttackTime) const
    {
        eax_validate_range<EaxAutowahException>(
            "Attack Time",
            flAttackTime,
            EAXAUTOWAH_MINATTACKTIME,
            EAXAUTOWAH_MAXATTACKTIME);
    }
}; // AttackTimeValidator

struct ReleaseTimeValidator {
    void operator()(float flReleaseTime) const
    {
        eax_validate_range<EaxAutowahException>(
            "Release Time",
            flReleaseTime,
            EAXAUTOWAH_MINRELEASETIME,
            EAXAUTOWAH_MAXRELEASETIME);
    }
}; // ReleaseTimeValidator

struct ResonanceValidator {
    void operator()(eax_long const lResonance) const
    {
        eax_validate_range<EaxAutowahException>(
            "Resonance",
            lResonance,
            EAXAUTOWAH_MINRESONANCE,
            EAXAUTOWAH_MAXRESONANCE);
    }
}; // ResonanceValidator

struct PeakLevelValidator {
    void operator()(eax_long const lPeakLevel) const
    {
        eax_validate_range<EaxAutowahException>(
            "Peak Level",
            lPeakLevel,
            EAXAUTOWAH_MINPEAKLEVEL,
            EAXAUTOWAH_MAXPEAKLEVEL);
    }
}; // PeakLevelValidator

struct AllValidator {
    void operator()(const EAXAUTOWAHPROPERTIES& all) const
    {
        AttackTimeValidator{}(all.flAttackTime);
        ReleaseTimeValidator{}(all.flReleaseTime);
        ResonanceValidator{}(all.lResonance);
        PeakLevelValidator{}(all.lPeakLevel);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxAutowahCommitter::fail(std::string_view const message)
{ throw EaxAutowahException{message}; }

template<>
auto EaxAutowahCommitter::commit(const EAXAUTOWAHPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXAUTOWAHPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    mEaxProps = props;
    mAlProps = AutowahProps{
        .AttackTime = props.flAttackTime,
        .ReleaseTime = props.flReleaseTime,
        .Resonance = level_mb_to_gain(gsl::narrow_cast<float>(props.lResonance)),
        .PeakGain = level_mb_to_gain(gsl::narrow_cast<float>(props.lPeakLevel))};

    return true;
}

template<>
void EaxAutowahCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXAUTOWAHPROPERTIES{
        .flAttackTime = EAXAUTOWAH_DEFAULTATTACKTIME,
        .flReleaseTime = EAXAUTOWAH_DEFAULTRELEASETIME,
        .lResonance = EAXAUTOWAH_DEFAULTRESONANCE,
        .lPeakLevel = EAXAUTOWAH_DEFAULTPEAKLEVEL};
}

template<>
void EaxAutowahCommitter::Get(const EaxCall &call, const EAXAUTOWAHPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXAUTOWAH_NONE: break;
    case EAXAUTOWAH_ALLPARAMETERS: call.store(props); break;
    case EAXAUTOWAH_ATTACKTIME: call.store(props.flAttackTime); break;
    case EAXAUTOWAH_RELEASETIME: call.store(props.flReleaseTime); break;
    case EAXAUTOWAH_RESONANCE: call.store(props.lResonance); break;
    case EAXAUTOWAH_PEAKLEVEL: call.store(props.lPeakLevel); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxAutowahCommitter::Set(const EaxCall &call, EAXAUTOWAHPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXAUTOWAH_NONE: break;
    case EAXAUTOWAH_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXAUTOWAH_ATTACKTIME: defer<AttackTimeValidator>(call, props.flAttackTime); break;
    case EAXAUTOWAH_RELEASETIME: defer<ReleaseTimeValidator>(call, props.flReleaseTime); break;
    case EAXAUTOWAH_RESONANCE: defer<ResonanceValidator>(call, props.lResonance); break;
    case EAXAUTOWAH_PEAKLEVEL: defer<PeakLevelValidator>(call, props.lPeakLevel); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
