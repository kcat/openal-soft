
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
import format;
import numeric;
import opthelpers;

#else

#include <optional>
#include <stdexcept>
#include <string_view>
#include <variant>

#include "AL/al.h"
#include "AL/efx.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "alformat.hpp"
#include "core/effects/base.hpp"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {

enum class FShifterParamI : ALenum {
    LeftDirection = AL_FREQUENCY_SHIFTER_LEFT_DIRECTION,
    RightDirection = AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION,
};
enum class FShifterParamF : ALenum {
    Frequency = AL_FREQUENCY_SHIFTER_FREQUENCY,
};

[[nodiscard]] constexpr
auto NumValsFromProp(FShifterParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case FShifterParamI::LeftDirection:
    case FShifterParamI::RightDirection:
        return 1;
    }
    return 0;
}
[[nodiscard]] constexpr
auto NumValsFromProp(FShifterParamF const param) noexcept -> unsigned
{
    switch(param)
    {
    case FShifterParamF::Frequency: return 1;
    }
    return 0;
}

[[nodiscard]] constexpr
auto span_from(auto*const vals, std::optional<std::size_t> const& count, auto const param) noexcept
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

constexpr std::optional<FShifterDirection> DirectionFromEmum(ALenum value) noexcept
{
    switch(value)
    {
    case AL_FREQUENCY_SHIFTER_DIRECTION_DOWN: return FShifterDirection::Down;
    case AL_FREQUENCY_SHIFTER_DIRECTION_UP: return FShifterDirection::Up;
    case AL_FREQUENCY_SHIFTER_DIRECTION_OFF: return FShifterDirection::Off;
    }
    return std::nullopt;
}
constexpr ALenum EnumFromDirection(FShifterDirection dir)
{
    switch(dir)
    {
    case FShifterDirection::Down: return AL_FREQUENCY_SHIFTER_DIRECTION_DOWN;
    case FShifterDirection::Up: return AL_FREQUENCY_SHIFTER_DIRECTION_UP;
    case FShifterDirection::Off: return AL_FREQUENCY_SHIFTER_DIRECTION_OFF;
    }
    throw std::runtime_error{al::format("Invalid direction: {}", al::to_underlying(dir))};
}

} // namespace

void FshifterEffectHandler::SetParam(al::Context& context, FshifterProps& props,
    ALenum const param, int const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FShifterParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FShifterParamI{param})
    {
    case FShifterParamI::LeftDirection:
        CheckSize(1);
        if(auto const diropt = DirectionFromEmum(values[0]))
            props.LeftDirection = *diropt;
        else
            context.throw_error(AL_INVALID_VALUE,
                "Unsupported frequency shifter left direction: {:#04x}", as_unsigned(values[0]));
        return;

    case FShifterParamI::RightDirection:
        CheckSize(1);
        if(auto const diropt = DirectionFromEmum(values[0]))
            props.RightDirection = *diropt;
        else
            context.throw_error(AL_INVALID_VALUE,
                "Unsupported frequency shifter right direction: {:#04x}", as_unsigned(values[0]));
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid frequency shifter integer property {:#04x}",
        as_unsigned(param));
}

void FshifterEffectHandler::SetParam(al::Context& context, FshifterProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FShifterParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FShifterParamF{param})
    {
    case FShifterParamF::Frequency:
        CheckSize(1);
        if(!(values[0] >= AL_FREQUENCY_SHIFTER_MIN_FREQUENCY
            and values[0] <= AL_FREQUENCY_SHIFTER_MAX_FREQUENCY))
            context.throw_error(AL_INVALID_VALUE, "Frequency shifter frequency out of range");
        props.Frequency = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid frequency shifter float property {:#04x}",
        as_unsigned(param));
}

void FshifterEffectHandler::GetParam(al::Context& context, FshifterProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FShifterParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FShifterParamI{param})
    {
    case FShifterParamI::LeftDirection:
        CheckSize(1);
        values[0] = EnumFromDirection(props.LeftDirection);
        return;
    case FShifterParamI::RightDirection:
        CheckSize(1);
        values[0] = EnumFromDirection(props.RightDirection);
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid frequency shifter integer property {:#04x}",
        as_unsigned(param));
}

void FshifterEffectHandler::GetParam(al::Context& context, FshifterProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FShifterParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FShifterParamF{param})
    {
    case FShifterParamF::Frequency: CheckSize(1); values[0] = props.Frequency; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid frequency shifter float property {:#04x}",
        as_unsigned(param));
}


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxFrequencyShifterException final : EaxException {
    explicit EaxFrequencyShifterException(std::string_view const message)
        : EaxException{"EAX_FREQUENCY_SHIFTER_EFFECT", message}
    { }
};

struct FrequencyValidator {
    void operator()(float const flFrequency) const
    {
        eax_validate_range<EaxFrequencyShifterException>(
            "Frequency",
            flFrequency,
            EAXFREQUENCYSHIFTER_MINFREQUENCY,
            EAXFREQUENCYSHIFTER_MAXFREQUENCY);
    }
}; // FrequencyValidator

struct LeftDirectionValidator {
    void operator()(eax_ulong const ulLeftDirection) const
    {
        eax_validate_range<EaxFrequencyShifterException>(
            "Left Direction",
            ulLeftDirection,
            EAXFREQUENCYSHIFTER_MINLEFTDIRECTION,
            EAXFREQUENCYSHIFTER_MAXLEFTDIRECTION);
    }
}; // LeftDirectionValidator

struct RightDirectionValidator {
    void operator()(eax_ulong const ulRightDirection) const
    {
        eax_validate_range<EaxFrequencyShifterException>(
            "Right Direction",
            ulRightDirection,
            EAXFREQUENCYSHIFTER_MINRIGHTDIRECTION,
            EAXFREQUENCYSHIFTER_MAXRIGHTDIRECTION);
    }
}; // RightDirectionValidator

struct AllValidator {
    void operator()(const EAXFREQUENCYSHIFTERPROPERTIES& all) const
    {
        FrequencyValidator{}(all.flFrequency);
        LeftDirectionValidator{}(all.ulLeftDirection);
        RightDirectionValidator{}(all.ulRightDirection);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxFrequencyShifterCommitter::fail(std::string_view const message)
{ throw EaxFrequencyShifterException{message}; }

template<>
auto EaxFrequencyShifterCommitter::commit(const EAXFREQUENCYSHIFTERPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXFREQUENCYSHIFTERPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    static constexpr auto get_direction = [](eax_ulong const dir) noexcept
    {
        switch(dir)
        {
        case EAX_FREQUENCYSHIFTER_DOWN: return FShifterDirection::Down;
        case EAX_FREQUENCYSHIFTER_UP: return FShifterDirection::Up;
        default: break;
        }
        return FShifterDirection::Off;
    };

    mEaxProps = props;
    mAlProps = FshifterProps{
        .Frequency = props.flFrequency,
        .LeftDirection = get_direction(props.ulLeftDirection),
        .RightDirection = get_direction(props.ulRightDirection)};

    return true;
}

template<>
void EaxFrequencyShifterCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXFREQUENCYSHIFTERPROPERTIES{
        .flFrequency = EAXFREQUENCYSHIFTER_DEFAULTFREQUENCY,
        .ulLeftDirection = EAXFREQUENCYSHIFTER_DEFAULTLEFTDIRECTION,
        .ulRightDirection = EAXFREQUENCYSHIFTER_DEFAULTRIGHTDIRECTION};
}

template<>
void EaxFrequencyShifterCommitter::Get(const EaxCall &call, const EAXFREQUENCYSHIFTERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXFREQUENCYSHIFTER_NONE: break;
    case EAXFREQUENCYSHIFTER_ALLPARAMETERS: call.store(props); break;
    case EAXFREQUENCYSHIFTER_FREQUENCY: call.store(props.flFrequency); break;
    case EAXFREQUENCYSHIFTER_LEFTDIRECTION: call.store(props.ulLeftDirection); break;
    case EAXFREQUENCYSHIFTER_RIGHTDIRECTION: call.store(props.ulRightDirection); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxFrequencyShifterCommitter::Set(const EaxCall &call, EAXFREQUENCYSHIFTERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXFREQUENCYSHIFTER_NONE: break;
    case EAXFREQUENCYSHIFTER_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXFREQUENCYSHIFTER_FREQUENCY: defer<FrequencyValidator>(call, props.flFrequency); break;
    case EAXFREQUENCYSHIFTER_LEFTDIRECTION: defer<LeftDirectionValidator>(call, props.ulLeftDirection); break;
    case EAXFREQUENCYSHIFTER_RIGHTDIRECTION: defer<RightDirectionValidator>(call, props.ulRightDirection); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
