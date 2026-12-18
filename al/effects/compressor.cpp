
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
    enum class CompressorParamI : ALenum {
        OnOff = AL_COMPRESSOR_ONOFF,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(CompressorParamI const param) noexcept -> unsigned
    {
        switch(param)
        {
        case CompressorParamI::OnOff: return 1;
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

void CompressorEffectHandler::SetParam(al::Context& context, CompressorProps& props,
    ALenum const param, int const*const vals, std::optional<std::size_t> count)
{
    auto const values = span_from(vals, count, CompressorParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(CompressorParamI{param})
    {
    case CompressorParamI::OnOff:
        CheckSize(1);
        if(!(values[0] >= AL_COMPRESSOR_MIN_ONOFF && values[0] <= AL_COMPRESSOR_MAX_ONOFF))
            context.throw_error(AL_INVALID_VALUE, "Compressor state out of range");
        props.OnOff = (values[0] != AL_FALSE);
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid compressor integer property {:#04x}",
        as_unsigned(param));
}
void CompressorEffectHandler::SetParam(al::Context& context, CompressorProps&, ALenum const param, float const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid compressor float property {:#04x}", as_unsigned(param)); }

void CompressorEffectHandler::GetParam(al::Context& context, CompressorProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, CompressorParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(CompressorParamI{param})
    {
    case CompressorParamI::OnOff: CheckSize(1); values[0] = props.OnOff; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid compressor integer property {:#04x}",
        as_unsigned(param));
}
void CompressorEffectHandler::GetParam(al::Context& context, CompressorProps const&, ALenum const param, float*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid compressor float property {:#04x}", as_unsigned(param)); }


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxCompressorException final : EaxException {
    explicit EaxCompressorException(std::string_view const message)
        : EaxException{"EAX_COMPRESSOR_EFFECT", message}
    { }
};

struct OnOffValidator {
    void operator()(eax_ulong const ulOnOff) const
    {
        eax_validate_range<EaxCompressorException>(
            "On-Off",
            ulOnOff,
            EAXAGCCOMPRESSOR_MINONOFF,
            EAXAGCCOMPRESSOR_MAXONOFF);
    }
}; // OnOffValidator

struct AllValidator {
    void operator()(const EAXAGCCOMPRESSORPROPERTIES& all) const
    {
        OnOffValidator{}(all.ulOnOff);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxCompressorCommitter::fail(std::string_view const message)
{ throw EaxCompressorException{message}; }

template<>
auto EaxCompressorCommitter::commit(const EAXAGCCOMPRESSORPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXAGCCOMPRESSORPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    mEaxProps = props;
    mAlProps = CompressorProps{.OnOff = props.ulOnOff != 0};

    return true;
}

template<>
void EaxCompressorCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXAGCCOMPRESSORPROPERTIES{.ulOnOff = EAXAGCCOMPRESSOR_DEFAULTONOFF};
}

template<>
void EaxCompressorCommitter::Get(const EaxCall &call, const EAXAGCCOMPRESSORPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXAGCCOMPRESSOR_NONE: break;
    case EAXAGCCOMPRESSOR_ALLPARAMETERS: call.store(props); break;
    case EAXAGCCOMPRESSOR_ONOFF: call.store(props.ulOnOff); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxCompressorCommitter::Set(const EaxCall &call, EAXAGCCOMPRESSORPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXAGCCOMPRESSOR_NONE: break;
    case EAXAGCCOMPRESSOR_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXAGCCOMPRESSOR_ONOFF: defer<OnOffValidator>(call, props.ulOnOff); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
