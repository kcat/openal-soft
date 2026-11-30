#include "config.h"

#include <string_view>

#include "al/eax/api.h"
#if HAVE_CXXMODULES
import common.std;
import openal;

import eax.call;
import eax.exception;

#else

#include <span>

#include "AL/al.h"

#include "al/eax/call.hpp"
#include "al/eax/exception.hpp"
#endif

namespace {

constexpr auto deferred_flag = 0x80000000U;

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
class EaxCallException final : public EaxException {
public:
    explicit EaxCallException(const std::string_view message) : EaxException{"EAX_CALL", message}
    { }
};

[[nodiscard]]
auto validate_buffer(ALvoid*const property_buffer, ALuint const property_size)
    -> std::span<std::byte>
{
    if(not property_buffer and property_size > 0)
        throw EaxCallException{"Invalid buffer size."};
    return std::span{static_cast<std::byte*>(property_buffer), property_size};
}

} /* namespace */

EaxCall::EaxCall(EaxCallType const type, AL_GUID const& property_set_guid,
    ALuint const property_id, ALuint const property_source_id, ALvoid*const property_buffer,
    ALuint const property_size)
    : mCallType{type}, mIsDeferred{(property_id & deferred_flag) != 0}
    , mPropertyId{property_id & ~deferred_flag}, mPropertySourceId{property_source_id}
    , mPropertyBuffer{validate_buffer(property_buffer, property_size)}
{
    switch(mCallType)
    {
    case EaxCallType::get:
    case EaxCallType::set:
        break;

    default:
        fail("Invalid type.");
    }

    if(property_set_guid == EAXPROPERTYID_EAX40_Context)
    {
        mVersion = 4;
        mPropertySetId = EaxCallPropertySetId::context;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX50_Context)
    {
        mVersion = 5;
        mPropertySetId = EaxCallPropertySetId::context;
    }
    else if(property_set_guid == DSPROPSETID_EAX20_ListenerProperties)
    {
        mVersion = 2;
        mFxSlotIndex = 0u;
        mPropertySetId = EaxCallPropertySetId::fx_slot_effect;
    }
    else if(property_set_guid == DSPROPSETID_EAX30_ListenerProperties)
    {
        mVersion = 3;
        mFxSlotIndex = 0u;
        mPropertySetId = EaxCallPropertySetId::fx_slot_effect;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX40_FXSlot0)
    {
        mVersion = 4;
        mFxSlotIndex = 0u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX50_FXSlot0)
    {
        mVersion = 5;
        mFxSlotIndex = 0u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX40_FXSlot1)
    {
        mVersion = 4;
        mFxSlotIndex = 1u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX50_FXSlot1)
    {
        mVersion = 5;
        mFxSlotIndex = 1u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX40_FXSlot2)
    {
        mVersion = 4;
        mFxSlotIndex = 2u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX50_FXSlot2)
    {
        mVersion = 5;
        mFxSlotIndex = 2u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX40_FXSlot3)
    {
        mVersion = 4;
        mFxSlotIndex = 3u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX50_FXSlot3)
    {
        mVersion = 5;
        mFxSlotIndex = 3u;
        mPropertySetId = EaxCallPropertySetId::fx_slot;
    }
    else if(property_set_guid == DSPROPSETID_EAX20_BufferProperties)
    {
        mVersion = 2;
        mPropertySetId = EaxCallPropertySetId::source;
    }
    else if(property_set_guid == DSPROPSETID_EAX30_BufferProperties)
    {
        mVersion = 3;
        mPropertySetId = EaxCallPropertySetId::source;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX40_Source)
    {
        mVersion = 4;
        mPropertySetId = EaxCallPropertySetId::source;
    }
    else if(property_set_guid == EAXPROPERTYID_EAX50_Source)
    {
        mVersion = 5;
        mPropertySetId = EaxCallPropertySetId::source;
    }
    else if(property_set_guid == DSPROPSETID_EAX_ReverbProperties)
    {
        mVersion = 1;
        mFxSlotIndex = 0u;
        mPropertySetId = EaxCallPropertySetId::fx_slot_effect;
    }
    else if(property_set_guid == DSPROPSETID_EAXBUFFER_ReverbProperties)
    {
        mVersion = 1;
        mPropertySetId = EaxCallPropertySetId::source;
    }
    else
        fail("Unsupported property set id.");

    if(mPropertySetId == EaxCallPropertySetId::context)
    {
        switch(mPropertyId)
        {
        case EAXCONTEXT_LASTERROR:
        case EAXCONTEXT_SPEAKERCONFIG:
        case EAXCONTEXT_EAXSESSION:
            // EAX allow to set "defer" flag on immediate-only properties.
            // If we don't clear our flag then "applyAllUpdates" in EAX context won't be called.
            mIsDeferred = false;
            break;
        }
    }
    else if(mPropertySetId == EaxCallPropertySetId::fx_slot)
    {
        switch(mPropertyId)
        {
        case EAXFXSLOT_NONE:
        case EAXFXSLOT_ALLPARAMETERS:
        case EAXFXSLOT_LOADEFFECT:
        case EAXFXSLOT_VOLUME:
        case EAXFXSLOT_LOCK:
        case EAXFXSLOT_FLAGS:
        case EAXFXSLOT_OCCLUSION:
        case EAXFXSLOT_OCCLUSIONLFRATIO:
            mIsDeferred = false;
            break;
        }
    }

    if(!mIsDeferred && mPropertySetId != EaxCallPropertySetId::fx_slot && mPropertyId != 0)
    {
        if(mPropertyBuffer.data() == nullptr)
            fail("Null property buffer.");

        if(mPropertyBuffer.empty())
            fail("Empty property.");
    }

    if(mPropertySetId == EaxCallPropertySetId::source && mPropertySourceId == 0)
        fail("Null AL source id.");

    if(mPropertySetId == EaxCallPropertySetId::fx_slot && mPropertyId < EAXFXSLOT_NONE)
        mPropertySetId = EaxCallPropertySetId::fx_slot_effect;
}

[[noreturn]] void EaxCall::fail(std::string_view const message)
{
    throw EaxCallException{message};
}

[[noreturn]] void EaxCall::fail_too_small()
{
    fail("Property buffer too small.");
}
