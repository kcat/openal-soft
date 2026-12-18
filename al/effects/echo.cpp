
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
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {
    static_assert(EchoMaxDelay >= AL_ECHO_MAX_DELAY, "Echo max delay too short");
    static_assert(EchoMaxLRDelay >= AL_ECHO_MAX_LRDELAY, "Echo max left-right delay too short");

    enum class EchoParamF : ALenum {
        Delay = AL_ECHO_DELAY,
        LRDelay = AL_ECHO_LRDELAY,
        Damping = AL_ECHO_DAMPING,
        Feedback = AL_ECHO_FEEDBACK,
        Spread = AL_ECHO_SPREAD,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(EchoParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case EchoParamF::Delay:
        case EchoParamF::LRDelay:
        case EchoParamF::Damping:
        case EchoParamF::Feedback:
        case EchoParamF::Spread:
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

void EchoEffectHandler::SetParam(al::Context& context, EchoProps&, ALenum const param, int const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid echo integer property {:#04x}", as_unsigned(param)); }
void EchoEffectHandler::SetParam(al::Context& context, EchoProps& props, ALenum const param,
    float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, EchoParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(EchoParamF{param})
    {
    case EchoParamF::Delay:
        CheckSize(1);
        if(!(values[0] >= AL_ECHO_MIN_DELAY and values[0] <= AL_ECHO_MAX_DELAY))
            context.throw_error(AL_INVALID_VALUE, "Echo delay out of range");
        props.Delay = values[0];
        return;

    case EchoParamF::LRDelay:
        CheckSize(1);
        if(!(values[0] >= AL_ECHO_MIN_LRDELAY and values[0] <= AL_ECHO_MAX_LRDELAY))
            context.throw_error(AL_INVALID_VALUE, "Echo LR delay out of range");
        props.LRDelay = values[0];
        return;

    case EchoParamF::Damping:
        CheckSize(1);
        if(!(values[0] >= AL_ECHO_MIN_DAMPING and values[0] <= AL_ECHO_MAX_DAMPING))
            context.throw_error(AL_INVALID_VALUE, "Echo damping out of range");
        props.Damping = values[0];
        return;

    case EchoParamF::Feedback:
        CheckSize(1);
        if(!(values[0] >= AL_ECHO_MIN_FEEDBACK and values[0] <= AL_ECHO_MAX_FEEDBACK))
            context.throw_error(AL_INVALID_VALUE, "Echo feedback out of range");
        props.Feedback = values[0];
        return;

    case EchoParamF::Spread:
        CheckSize(1);
        if(!(values[0] >= AL_ECHO_MIN_SPREAD and values[0] <= AL_ECHO_MAX_SPREAD))
            context.throw_error(AL_INVALID_VALUE, "Echo spread out of range");
        props.Spread = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid echo float property {:#04x}",
        as_unsigned(param));
}

void EchoEffectHandler::GetParam(al::Context& context, EchoProps const&, ALenum const param, int*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid echo integer property {:#04x}", as_unsigned(param)); }
void EchoEffectHandler::GetParam(al::Context& context, EchoProps const& props, ALenum const param,
    float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, EchoParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(EchoParamF{param})
    {
    case EchoParamF::Delay: CheckSize(1); values[0] = props.Delay; return;
    case EchoParamF::LRDelay: CheckSize(1); values[0] = props.LRDelay; return;
    case EchoParamF::Damping: CheckSize(1); values[0] = props.Damping; return;
    case EchoParamF::Feedback: CheckSize(1); values[0] = props.Feedback; return;
    case EchoParamF::Spread: CheckSize(1); values[0] = props.Spread; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid echo float property {:#04x}",
        as_unsigned(param));
}


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxEchoException final : EaxException {
    explicit EaxEchoException(std::string_view const message)
        : EaxException{"EAX_ECHO_EFFECT", message}
    { }
};

struct DelayValidator {
    void operator()(float const flDelay) const
    {
        eax_validate_range<EaxEchoException>(
            "Delay",
            flDelay,
            EAXECHO_MINDELAY,
            EAXECHO_MAXDELAY);
    }
}; // DelayValidator

struct LrDelayValidator {
    void operator()(float const flLRDelay) const
    {
        eax_validate_range<EaxEchoException>(
            "LR Delay",
            flLRDelay,
            EAXECHO_MINLRDELAY,
            EAXECHO_MAXLRDELAY);
    }
}; // LrDelayValidator

struct DampingValidator {
    void operator()(float const flDamping) const
    {
        eax_validate_range<EaxEchoException>(
            "Damping",
            flDamping,
            EAXECHO_MINDAMPING,
            EAXECHO_MAXDAMPING);
    }
}; // DampingValidator

struct FeedbackValidator {
    void operator()(float const flFeedback) const
    {
        eax_validate_range<EaxEchoException>(
            "Feedback",
            flFeedback,
            EAXECHO_MINFEEDBACK,
            EAXECHO_MAXFEEDBACK);
    }
}; // FeedbackValidator

struct SpreadValidator {
    void operator()(float const flSpread) const
    {
        eax_validate_range<EaxEchoException>(
            "Spread",
            flSpread,
            EAXECHO_MINSPREAD,
            EAXECHO_MAXSPREAD);
    }
}; // SpreadValidator

struct AllValidator {
    void operator()(const EAXECHOPROPERTIES& all) const
    {
        DelayValidator{}(all.flDelay);
        LrDelayValidator{}(all.flLRDelay);
        DampingValidator{}(all.flDamping);
        FeedbackValidator{}(all.flFeedback);
        SpreadValidator{}(all.flSpread);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxEchoCommitter::fail(std::string_view const message)
{ throw EaxEchoException{message}; }

template<>
auto EaxEchoCommitter::commit(const EAXECHOPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXECHOPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    mEaxProps = props;
    mAlProps = EchoProps{
        .Delay = props.flDelay,
        .LRDelay = props.flLRDelay,
        .Damping = props.flDamping,
        .Feedback = props.flFeedback,
        .Spread = props.flSpread};

    return true;
}

template<>
void EaxEchoCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXECHOPROPERTIES{
        .flDelay = EAXECHO_DEFAULTDELAY,
        .flLRDelay = EAXECHO_DEFAULTLRDELAY,
        .flDamping = EAXECHO_DEFAULTDAMPING,
        .flFeedback = EAXECHO_DEFAULTFEEDBACK,
        .flSpread = EAXECHO_DEFAULTSPREAD};
}

template<>
void EaxEchoCommitter::Get(const EaxCall &call, const EAXECHOPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXECHO_NONE: break;
    case EAXECHO_ALLPARAMETERS: call.store(props); break;
    case EAXECHO_DELAY: call.store(props.flDelay); break;
    case EAXECHO_LRDELAY: call.store(props.flLRDelay); break;
    case EAXECHO_DAMPING: call.store(props.flDamping); break;
    case EAXECHO_FEEDBACK: call.store(props.flFeedback); break;
    case EAXECHO_SPREAD: call.store(props.flSpread); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxEchoCommitter::Set(const EaxCall &call, EAXECHOPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXECHO_NONE: break;
    case EAXECHO_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXECHO_DELAY: defer<DelayValidator>(call, props.flDelay); break;
    case EAXECHO_LRDELAY: defer<LrDelayValidator>(call, props.flLRDelay); break;
    case EAXECHO_DAMPING: defer<DampingValidator>(call, props.flDamping); break;
    case EAXECHO_FEEDBACK: defer<FeedbackValidator>(call, props.flFeedback); break;
    case EAXECHO_SPREAD: defer<SpreadValidator>(call, props.flSpread); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
