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
#include "core/resampler_limits.hpp"
#include "direct_defs.h"

#if HAVE_CXXMODULES
/* HACK: GCC 16 has an issue with declaring std::array<al::Buffer, 64> after
 * the module imports.
 */
#if !defined(__clang__) && defined(__GNUC__) && __GNUC__ <= 16
#include "al/buffer.h"
namespace {
    using SubListAllocator = al::allocator<std::array<al::Buffer, 64>>;
}
#define BUFFER_SUBLIST_HACK
#endif

import common.std;
import common.stdext;
import openal;

import al.iface;
import alc.context;
import alc.device;
import almalloc;
import core.ambi_utils;
import core.except;
import core.fmt_traits;
import core.logging;
import core.storage_formats;
import core.voice;
import gsl;
import opthelpers;
import vector;
#if ALSOFT_EAX
import eax.alapi;
#endif

#else

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "AL/al.h"
#include "AL/alext.h"

#include "al/buffer.h"
#include "alc/context.hpp"
#include "alc/device.h"
#include "alformat.hpp"
#include "almalloc.hpp"
#include "core/ambi_utils.hpp"
#include "core/except.hpp"
#include "core/fmt_traits.hpp"
#include "core/logging.h"
#include "core/storage_formats.hpp"
#include "core/voice.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "vector.hpp"
#include "zudl.hpp"

#if ALSOFT_EAX
#include <unordered_set>

#include "al/eax/alapi.hpp"
#endif
#endif

namespace {

#if !defined(BUFFER_SUBLIST_HACK)
using SubListAllocator = al::allocator<std::array<al::Buffer, 64>>;
#endif

enum class BufferParamI : ALenum {
    Frequency = AL_FREQUENCY,
    Bits = AL_BITS,
    Channels = AL_CHANNELS,
    Size = AL_SIZE,
    LoopPointsSOFT = AL_LOOP_POINTS_SOFT,
    ByteLengthSOFT = AL_BYTE_LENGTH_SOFT,
    SampleLengthSOFT = AL_SAMPLE_LENGTH_SOFT,
    UnpackBlockAlignmentSOFT = AL_UNPACK_BLOCK_ALIGNMENT_SOFT,
    PackBlockAlignmentSOFT = AL_PACK_BLOCK_ALIGNMENT_SOFT,
    AmbisonicLayoutSOFT = AL_AMBISONIC_LAYOUT_SOFT,
    AmbisonicScalingSOFT = AL_AMBISONIC_SCALING_SOFT,
    UnpackAmbisonicOrderSOFT = AL_UNPACK_AMBISONIC_ORDER_SOFT,
};
enum class BufferParamF : ALenum {
    SecLengthSOFT = AL_SEC_LENGTH_SOFT,
};
enum class BufferParamP : ALenum {
    CallbackFunction = AL_BUFFER_CALLBACK_FUNCTION_SOFT,
    CallbackUserParam = AL_BUFFER_CALLBACK_USER_PARAM_SOFT,
};

[[nodiscard]] constexpr
auto NumValsFromProp(BufferParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case BufferParamI::Frequency:
    case BufferParamI::Bits:
    case BufferParamI::Channels:
    case BufferParamI::Size:
    case BufferParamI::ByteLengthSOFT:
    case BufferParamI::SampleLengthSOFT:
    case BufferParamI::UnpackBlockAlignmentSOFT:
    case BufferParamI::PackBlockAlignmentSOFT:
    case BufferParamI::AmbisonicLayoutSOFT:
    case BufferParamI::AmbisonicScalingSOFT:
    case BufferParamI::UnpackAmbisonicOrderSOFT:
        return 1;
    case BufferParamI::LoopPointsSOFT:
        return 2;
    }
    return 0;
}
[[nodiscard]] constexpr
auto NumValsFromProp(BufferParamF const param) noexcept -> unsigned
{
    switch(param)
    {
    case BufferParamF::SecLengthSOFT: return 1;
    }
    return 0;
}
[[nodiscard]] constexpr
auto NumValsFromProp(BufferParamP const param) noexcept -> unsigned
{
    switch(param)
    {
    case BufferParamP::CallbackFunction:
    case BufferParamP::CallbackUserParam:
        return 1;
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
auto AmbiLayoutFromEnum(ALenum const layout) noexcept -> std::optional<AmbiLayout>
{
    switch(layout)
    {
    case AL_FUMA_SOFT: return AmbiLayout::FuMa;
    case AL_ACN_SOFT: return AmbiLayout::ACN;
    default: return std::nullopt;
    }
}
[[nodiscard]] constexpr
auto EnumFromAmbiLayout(AmbiLayout const layout) -> ALenum
{
    switch(layout)
    {
    case AmbiLayout::FuMa: return AL_FUMA_SOFT;
    case AmbiLayout::ACN: return AL_ACN_SOFT;
    }
    throw std::runtime_error{al::format("Invalid AmbiLayout: {}",
        int{al::to_underlying(layout)})};
}

[[nodiscard]] constexpr
auto AmbiScalingFromEnum(ALenum const scale) noexcept -> std::optional<AmbiScaling>
{
    switch(scale)
    {
    case AL_FUMA_SOFT: return AmbiScaling::FuMa;
    case AL_SN3D_SOFT: return AmbiScaling::SN3D;
    case AL_N3D_SOFT: return AmbiScaling::N3D;
    default: return std::nullopt;
    }
}
[[nodiscard]] constexpr
auto EnumFromAmbiScaling(AmbiScaling const scale) -> ALenum
{
    switch(scale)
    {
    case AmbiScaling::FuMa: return AL_FUMA_SOFT;
    case AmbiScaling::SN3D: return AL_SN3D_SOFT;
    case AmbiScaling::N3D: return AL_N3D_SOFT;
    }
    throw std::runtime_error{al::format("Invalid AmbiScaling: {}",
        int{al::to_underlying(scale)})};
}

#if ALSOFT_EAX
[[nodiscard]] constexpr
auto EaxStorageFromEnum(ALenum const scale) noexcept -> std::optional<EaxStorage>
{
    switch(scale)
    {
    case AL_STORAGE_AUTOMATIC: return EaxStorage::Automatic;
    case AL_STORAGE_ACCESSIBLE: return EaxStorage::Accessible;
    case AL_STORAGE_HARDWARE: return EaxStorage::Hardware;
    default: return std::nullopt;
    }
}
[[nodiscard]] constexpr
auto EnumFromEaxStorage(EaxStorage const storage) -> ALenum
{
    switch(storage)
    {
    case EaxStorage::Automatic: return AL_STORAGE_AUTOMATIC;
    case EaxStorage::Accessible: return AL_STORAGE_ACCESSIBLE;
    case EaxStorage::Hardware: return AL_STORAGE_HARDWARE;
    }
    throw std::runtime_error{al::format("Invalid EaxStorage: {}",
        int{al::to_underlying(storage)})};
}


auto eax_x_ram_check_availability(const al::Device& device, al::Buffer const& buffer,
    ALuint const newsize) noexcept -> bool
{
    auto freemem = device.eax_x_ram_free_size;
    /* If the buffer is currently in "hardware", add its memory to the free
     * pool since it'll be "replaced".
     */
    if(buffer.mEaxXRamIsHardware)
        freemem += buffer.mOriginalSize;
    return freemem >= newsize;
}

void eax_x_ram_apply(al::Device& device, al::Buffer& buffer) noexcept
{
    if(buffer.mEaxXRamIsHardware)
        return;

    if(device.eax_x_ram_free_size >= buffer.mOriginalSize)
    {
        device.eax_x_ram_free_size -= buffer.mOriginalSize;
        buffer.mEaxXRamIsHardware = true;
    }
}

void eax_x_ram_clear(al::Device& al_device, al::Buffer& al_buffer) noexcept
{
    if(al_buffer.mEaxXRamIsHardware)
        al_device.eax_x_ram_free_size += al_buffer.mOriginalSize;
    al_buffer.mEaxXRamIsHardware = false;
}
#endif // ALSOFT_EAX


constexpr auto INVALID_STORAGE_MASK = ~ALbitfieldSOFT{AL_MAP_READ_BIT_SOFT | AL_MAP_WRITE_BIT_SOFT
    | AL_MAP_PERSISTENT_BIT_SOFT | AL_PRESERVE_DATA_BIT_SOFT};
constexpr auto MAP_READ_WRITE_FLAGS = ALbitfieldSOFT{AL_MAP_READ_BIT_SOFT | AL_MAP_WRITE_BIT_SOFT};
constexpr auto INVALID_MAP_FLAGS = ~ALbitfieldSOFT{AL_MAP_READ_BIT_SOFT | AL_MAP_WRITE_BIT_SOFT
    | AL_MAP_PERSISTENT_BIT_SOFT};


[[nodiscard]]
auto EnsureBuffers(al::Device& device, std::size_t const needed) noexcept -> bool
try {
    auto count = std::accumulate(device.BufferList.cbegin(), device.BufferList.cend(), 0_uz,
        [](std::size_t const cur, const BufferSubList &sublist) noexcept -> std::size_t
        { return cur + as_unsigned(std::popcount(sublist.mFreeMask)); });

    while(needed > count)
    {
        if(device.BufferList.size() >= 1_uz<<25) [[unlikely]]
            return false;

        auto sublist = BufferSubList{};
        sublist.mBuffers = SubListAllocator{}.allocate(1);
        device.BufferList.emplace_back(std::move(sublist));
        count += std::tuple_size_v<SubListAllocator::value_type>;
    }
    return true;
}
catch(...) {
    return false;
}

[[nodiscard]]
auto AllocBuffer(al::Device& device) noexcept -> gsl::not_null<al::Buffer*>
{
    auto const sublist = std::ranges::find_if(device.BufferList,
        [](BufferSubList const& slist) { return slist.mFreeMask != 0; });
    auto const lidx = gsl::narrow_cast<ALuint>(std::distance(device.BufferList.begin(), sublist));
    auto const slidx = as_unsigned(std::countr_zero(sublist->mFreeMask));

    auto const buffer = gsl::make_not_null(std::construct_at(&(*sublist->mBuffers)[slidx]));

    /* Add 1 to avoid buffer ID 0. */
    buffer->mId = ((lidx<<6) | slidx) + 1;

    sublist->mFreeMask &= ~(std::uint64_t{1} << slidx);

    return buffer;
}

void FreeBuffer(al::Device& device, al::Buffer& buffer)
{
#if ALSOFT_EAX
    eax_x_ram_clear(device, buffer);
#endif // ALSOFT_EAX

    device.mBufferNames.erase(buffer.mId);

    const auto id = buffer.mId - 1;
    const auto lidx = id >> 6;
    const auto slidx = id & 0x3f;

    std::destroy_at(&buffer);

    device.BufferList[lidx].mFreeMask |= std::uint64_t{1} << slidx;
}

[[nodiscard]]
auto LookupBuffer(std::nothrow_t, al::Device const& device, ALuint const id) noexcept
    -> al::Buffer*
{
    const auto lidx = (id-1) >> 6;
    const auto slidx = (id-1) & 0x3f;

    if(lidx >= device.BufferList.size()) [[unlikely]]
        return nullptr;
    auto &sublist = device.BufferList[lidx];
    if((sublist.mFreeMask & (std::uint64_t{1} << slidx)) != 0) [[unlikely]]
        return nullptr;
    return &(*sublist.mBuffers)[slidx];
}

[[nodiscard]]
auto LookupBuffer(al::Context& context, ALuint const id) -> al::Buffer&
{
    if(auto *const buffer = LookupBuffer(std::nothrow, *context.mALDevice, id)) [[likely]]
        return *buffer;
    context.throw_error(AL_INVALID_NAME, "Invalid buffer ID {}", id);
}

[[nodiscard]]
constexpr auto SanitizeAlignment(FmtType const type, ALuint const align) noexcept -> ALuint
{
    if(align == 0)
    {
        /* Default to 65/64 sample frames per block for compatibility. */
        if(type == FmtType::IMA4)
            return 65;
        if(type == FmtType::MSADPCM)
            return 64;
        return 1;
    }

    if(type == FmtType::IMA4)
    {
        /* IMA4 block alignment must be a multiple of 8, plus 1. */
        if((align&7) == 1) return align;
        return 0;
    }
    if(type == FmtType::MSADPCM)
    {
        /* MSADPCM block alignment must be a multiple of 2. */
        if((align&1) == 0) return align;
        return 0;
    }

    return align;
}


/** Loads the specified data into the buffer, using the specified format. */
void LoadData(al::Context& context, al::Buffer& ALBuf, ALsizei const freq, ALuint const size,
    FmtChannels const DstChannels, FmtType const DstType,
    std::span<std::byte const> const SrcData, ALbitfieldSOFT const access)
{
    if(ALBuf.mRef.load(std::memory_order_relaxed) != 0 || ALBuf.mMappedAccess != 0)
        context.throw_error(AL_INVALID_OPERATION, "Modifying storage for in-use buffer {}",
            ALBuf.mId);

    auto const samplesPerBlock = SanitizeAlignment(DstType, ALBuf.mUnpackAlign);
    if(samplesPerBlock < 1)
        context.throw_error(AL_INVALID_VALUE, "Invalid unpack alignment {} for {} samples",
            ALBuf.mUnpackAlign, NameFromFormat(DstType));

    auto const ambiorder = IsBFormat(DstChannels) ? ALBuf.mUnpackAmbiOrder :
        (IsUHJ(DstChannels) ? 1u : 0u);
    if(ambiorder > 3)
    {
        if(ALBuf.mAmbiLayout == AmbiLayout::FuMa)
            context.throw_error(AL_INVALID_OPERATION,
                "Cannot load {}{} order B-Format data with FuMa layout", ALBuf.mAmbiOrder,
                GetCounterSuffix(ALBuf.mAmbiOrder));
        if(ALBuf.mAmbiScaling == AmbiScaling::FuMa)
            context.throw_error(AL_INVALID_OPERATION,
                "Cannot load {}{} order B-Format data with FuMa scaling", ALBuf.mAmbiOrder,
                GetCounterSuffix(ALBuf.mAmbiOrder));
    }

    if((access&AL_PRESERVE_DATA_BIT_SOFT))
    {
        /* Can only preserve data with the same format and alignment. */
        if(ALBuf.mChannels != DstChannels || ALBuf.mType != DstType)
            context.throw_error(AL_INVALID_VALUE, "Preserving data of mismatched format");
        if(ALBuf.mBlockAlign != samplesPerBlock)
            context.throw_error(AL_INVALID_VALUE, "Preserving data of mismatched alignment");
        if(ALBuf.mAmbiOrder != ambiorder)
            context.throw_error(AL_INVALID_VALUE, "Preserving data of mismatched order");
    }

    /* Convert the size in bytes to blocks using the unpack block alignment. */
    auto const NumChannels = ChannelsFromFmt(DstChannels, ambiorder);
    auto const bytesPerBlock = NumChannels *
        ((DstType == FmtType::IMA4) ? (samplesPerBlock-1u)/2u + 4u :
        (DstType == FmtType::MSADPCM) ? (samplesPerBlock-2u)/2u + 7u :
        (samplesPerBlock * BytesFromFmt(DstType)));
    if((size%bytesPerBlock) != 0)
        context.throw_error(AL_INVALID_VALUE,
            "Data size {} is not a multiple of frame size {} ({} unpack alignment)",
            size, bytesPerBlock, samplesPerBlock);
    auto const blocks = size / bytesPerBlock;

    if(blocks > std::numeric_limits<ALsizei>::max()/samplesPerBlock)
        context.throw_error(AL_OUT_OF_MEMORY,
            "Buffer size overflow, {} blocks x {} samples per block", blocks, samplesPerBlock);
    if(blocks > std::numeric_limits<std::size_t>::max()/bytesPerBlock)
        context.throw_error(AL_OUT_OF_MEMORY,
            "Buffer size overflow, {} frames x {} bytes per frame", blocks, bytesPerBlock);

#if ALSOFT_EAX
    if(ALBuf.mEaxXRamMode == EaxStorage::Hardware)
    {
        auto& device = *context.mALDevice;
        if(!eax_x_ram_check_availability(device, ALBuf, size))
            context.throw_error(AL_OUT_OF_MEMORY, "Out of X-RAM memory (avail: {}, needed: {})",
                device.eax_x_ram_free_size, size);
    }
#endif

    auto const newsize = std::size_t{blocks} * bytesPerBlock;
    auto const needRealloc = std::visit([&ALBuf,DstType,newsize,access]<typename T>(T &datavec)
        -> bool
    {
        using vector_t = std::remove_cvref_t<T>;
        using sample_t = vector_t::value_type;

        /* A new sample type must reallocate. */
        if(DstType != SampleInfo<sample_t>::format())
            return true;

        if(datavec.size() != newsize/sizeof(sample_t))
        {
            if(!(access&AL_PRESERVE_DATA_BIT_SOFT))
                return true;

            /* Reallocate in situ, to preserve existing samples as needed. */
            datavec.resize(newsize, SampleInfo<sample_t>::silence());
            ALBuf.mData = datavec;
        }
        return false;
    }, ALBuf.mDataStorage);
    if(needRealloc)
    {
        auto do_realloc = [&ALBuf,newsize]<typename T>(T value)
        {
            using vector_t = al::vector<T, 16>;
            ALBuf.mData = ALBuf.mDataStorage.emplace<vector_t>(newsize/sizeof(T), value);
        };
        switch(DstType)
        {
        case FmtType::UByte: do_realloc(SampleInfo<std::uint8_t>::silence()); break;
        case FmtType::Short: do_realloc(SampleInfo<std::int16_t>::silence()); break;
        case FmtType::Int: do_realloc(SampleInfo<std::int32_t>::silence()); break;
        case FmtType::Float: do_realloc(SampleInfo<float>::silence()); break;
        case FmtType::Double: do_realloc(SampleInfo<double>::silence()); break;
        case FmtType::Mulaw: do_realloc(SampleInfo<MulawSample>::silence()); break;
        case FmtType::Alaw: do_realloc(SampleInfo<AlawSample>::silence()); break;
        case FmtType::IMA4: do_realloc(SampleInfo<IMA4Data>::silence()); break;
        case FmtType::MSADPCM: do_realloc(SampleInfo<MSADPCMData>::silence()); break;
        }
    }

    auto const bufferbytes = std::visit([](auto&& dataspan) -> std::span<std::byte>
    { return std::as_writable_bytes(dataspan); }, ALBuf.mData);
    std::ranges::copy(SrcData | std::views::take(newsize), bufferbytes.begin());

#if ALSOFT_EAX
    eax_x_ram_clear(*context.mALDevice, ALBuf);
#endif

    ALBuf.mBlockAlign = (DstType == FmtType::IMA4 || DstType == FmtType::MSADPCM) ? samplesPerBlock
        : 1u;

    ALBuf.mOriginalSize = size;

    ALBuf.mAccess = access;

    ALBuf.mSampleRate = gsl::narrow_cast<ALuint>(freq);
    ALBuf.mChannels = DstChannels;
    ALBuf.mType = DstType;
    ALBuf.mAmbiOrder = ambiorder;

    ALBuf.mCallback = nullptr;
    ALBuf.mUserData = nullptr;

    ALBuf.mSampleLen = blocks * samplesPerBlock;
    ALBuf.mLoopStart = 0;
    ALBuf.mLoopEnd = ALBuf.mSampleLen;

#if ALSOFT_EAX
    if(eax_g_is_enabled && ALBuf.mEaxXRamMode == EaxStorage::Hardware)
        eax_x_ram_apply(*context.mALDevice, ALBuf);
#endif
}

/** Prepares the buffer to use the specified callback, using the specified format. */
void PrepareCallback(al::Context& context, al::Buffer& ALBuf, ALsizei const freq,
    FmtChannels const DstChannels, FmtType const DstType, ALBUFFERCALLBACKTYPESOFT const callback,
    void *const userptr)
{
    if(ALBuf.mRef.load(std::memory_order_relaxed) != 0 || ALBuf.mMappedAccess != 0)
        context.throw_error(AL_INVALID_OPERATION, "Modifying callback for in-use buffer {}",
            ALBuf.mId);

    const auto ambiorder = IsBFormat(DstChannels) ? ALBuf.mUnpackAmbiOrder :
        (IsUHJ(DstChannels) ? 1u : 0u);

    const auto samplesPerBlock = SanitizeAlignment(DstType, ALBuf.mUnpackAlign);
    if(samplesPerBlock < 1)
        context.throw_error(AL_INVALID_VALUE, "Invalid unpack alignment {} for {} samples",
            ALBuf.mUnpackAlign, NameFromFormat(DstType));

    const auto bytesPerBlock = ChannelsFromFmt(DstChannels, ambiorder) *
        ((DstType == FmtType::IMA4) ? (samplesPerBlock-1u)/2u + 4u :
        (DstType == FmtType::MSADPCM) ? (samplesPerBlock-2u)/2u + 7u :
        (samplesPerBlock * BytesFromFmt(DstType)));

    /* The maximum number of samples a callback buffer may need to store is a
     * full mixing line * max pitch * channel count, since it may need to hold
     * a full line's worth of sample frames before downsampling. An additional
     * MaxResamplerEdge is needed for "future" samples during resampling (the
     * voice will hold a history for the past samples).
     */
    static constexpr auto line_size = DeviceBase::MixerLineSize*MaxPitch + MaxResamplerEdge;
    const auto line_blocks = (line_size + samplesPerBlock-1u) / samplesPerBlock;

    const auto newsize = line_blocks * bytesPerBlock;
    auto do_realloc = [&ALBuf,newsize]<typename T>(T value)
    {
        using vector_t = al::vector<T,16>;
        ALBuf.mData = ALBuf.mDataStorage.emplace<vector_t>(newsize/sizeof(T), value);
    };
    switch(DstType)
    {
    case FmtType::UByte: do_realloc(SampleInfo<std::uint8_t>::silence()); break;
    case FmtType::Short: do_realloc(SampleInfo<std::int16_t>::silence()); break;
    case FmtType::Int: do_realloc(SampleInfo<std::int32_t>::silence()); break;
    case FmtType::Float: do_realloc(SampleInfo<float>::silence()); break;
    case FmtType::Double: do_realloc(SampleInfo<double>::silence()); break;
    case FmtType::Mulaw: do_realloc(SampleInfo<MulawSample>::silence()); break;
    case FmtType::Alaw: do_realloc(SampleInfo<AlawSample>::silence()); break;
    case FmtType::IMA4: do_realloc(SampleInfo<IMA4Data>::silence()); break;
    case FmtType::MSADPCM: do_realloc(SampleInfo<MSADPCMData>::silence()); break;
    }

#if ALSOFT_EAX
    eax_x_ram_clear(*context.mALDevice, ALBuf);
#endif

    /* The user-supplied callback should be non-blocking, but it could be a
     * problem to annotate the type with the attribute.
     */
    IGNORE_FUNCTION_EFFECTS(
        ALBuf.mCallback = callback;
    )
    ALBuf.mUserData = userptr;

    ALBuf.mOriginalSize = 0;
    ALBuf.mAccess = 0;

    ALBuf.mBlockAlign = (DstType == FmtType::IMA4 || DstType == FmtType::MSADPCM) ? samplesPerBlock
        : 1u;
    ALBuf.mSampleRate = gsl::narrow_cast<ALuint>(freq);
    ALBuf.mChannels = DstChannels;
    ALBuf.mType = DstType;
    ALBuf.mAmbiOrder = ambiorder;

    ALBuf.mSampleLen = 0;
    ALBuf.mLoopStart = 0;
    ALBuf.mLoopEnd = ALBuf.mSampleLen;
}

/** Prepares the buffer to use caller-specified storage. */
void PrepareUserPtr(al::Context& context [[maybe_unused]], al::Buffer& ALBuf, ALsizei const freq,
    FmtChannels const DstChannels, FmtType const DstType, void *const usrdata,
    ALuint const usrdatalen)
{
    if(ALBuf.mRef.load(std::memory_order_relaxed) != 0 || ALBuf.mMappedAccess != 0)
        context.throw_error(AL_INVALID_OPERATION, "Modifying storage for in-use buffer {}",
            ALBuf.mId);

    const auto samplesPerBlock = SanitizeAlignment(DstType, ALBuf.mUnpackAlign);
    if(samplesPerBlock < 1)
        context.throw_error(AL_INVALID_VALUE, "Invalid unpack alignment {} for {} samples",
            ALBuf.mUnpackAlign, NameFromFormat(DstType));

    const auto typealign = std::invoke([DstType]() noexcept -> ALuint
    {
        /* NOTE: This only needs to be the required alignment for the CPU to
         * read/write the given sample type in the mixer.
         */
        switch(DstType)
        {
        case FmtType::UByte: return alignof(ALubyte);
        case FmtType::Short: return alignof(ALshort);
        case FmtType::Int: return alignof(ALint);
        case FmtType::Float: return alignof(ALfloat);
        case FmtType::Double: return alignof(ALdouble);
        case FmtType::Mulaw: return alignof(MulawSample);
        case FmtType::Alaw: return alignof(AlawSample);
        case FmtType::IMA4: break;
        case FmtType::MSADPCM: break;
        }
        return 1;
    });
    /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
    if((reinterpret_cast<uintptr_t>(usrdata) & (typealign-1)) != 0)
        context.throw_error(AL_INVALID_VALUE, "Pointer {} is misaligned for {} samples ({})",
            usrdata, NameFromFormat(DstType), typealign);

    const auto ambiorder = IsBFormat(DstChannels) ? ALBuf.mUnpackAmbiOrder :
        (IsUHJ(DstChannels) ? 1u : 0u);

    /* Convert the size in bytes to blocks using the unpack block alignment. */
    const auto NumChannels = ChannelsFromFmt(DstChannels, ambiorder);
    const auto bytesPerBlock = NumChannels *
        ((DstType == FmtType::IMA4) ? (samplesPerBlock-1u)/2u + 4u :
        (DstType == FmtType::MSADPCM) ? (samplesPerBlock-2u)/2u + 7u :
        (samplesPerBlock * BytesFromFmt(DstType)));
    if((usrdatalen%bytesPerBlock) != 0)
        context.throw_error(AL_INVALID_VALUE,
            "Data size {} is not a multiple of frame size {} ({} unpack alignment)",
            usrdatalen, bytesPerBlock, samplesPerBlock);
    const auto blocks = usrdatalen / bytesPerBlock;

    if(blocks > std::numeric_limits<ALsizei>::max()/samplesPerBlock)
        context.throw_error(AL_OUT_OF_MEMORY,
            "Buffer size overflow, {} blocks x {} samples per block", blocks, samplesPerBlock);
    if(blocks > std::numeric_limits<std::size_t>::max()/bytesPerBlock)
        context.throw_error(AL_OUT_OF_MEMORY,
            "Buffer size overflow, {} frames x {} bytes per frame", blocks, bytesPerBlock);

#if ALSOFT_EAX
    if(ALBuf.mEaxXRamMode == EaxStorage::Hardware)
    {
        auto const& device = *context.mALDevice;
        if(!eax_x_ram_check_availability(device, ALBuf, usrdatalen))
            context.throw_error(AL_OUT_OF_MEMORY, "Out of X-RAM memory (avail: {}, needed: {})",
                device.eax_x_ram_free_size, usrdatalen);
    }
#endif

    auto do_realloc = [&ALBuf,usrdata,usrdatalen]<typename T>(T value [[maybe_unused]])
    {
        ALBuf.mDataStorage.emplace<al::vector<T, 16>>();
        ALBuf.mData = std::span{static_cast<T*>(usrdata), usrdatalen/sizeof(T)};
    };
    switch(DstType)
    {
    case FmtType::UByte: do_realloc(SampleInfo<std::uint8_t>::silence()); break;
    case FmtType::Short: do_realloc(SampleInfo<std::int16_t>::silence()); break;
    case FmtType::Int: do_realloc(SampleInfo<std::int32_t>::silence()); break;
    case FmtType::Float: do_realloc(SampleInfo<float>::silence()); break;
    case FmtType::Double: do_realloc(SampleInfo<double>::silence()); break;
    case FmtType::Mulaw: do_realloc(SampleInfo<MulawSample>::silence()); break;
    case FmtType::Alaw: do_realloc(SampleInfo<AlawSample>::silence()); break;
    case FmtType::IMA4: do_realloc(SampleInfo<IMA4Data>::silence()); break;
    case FmtType::MSADPCM: do_realloc(SampleInfo<MSADPCMData>::silence()); break;
    }

#if ALSOFT_EAX
    eax_x_ram_clear(*context.mALDevice, ALBuf);
#endif

    ALBuf.mCallback = nullptr;
    ALBuf.mUserData = nullptr;

    ALBuf.mOriginalSize = usrdatalen;
    ALBuf.mAccess = 0;

    ALBuf.mBlockAlign = (DstType == FmtType::IMA4 || DstType == FmtType::MSADPCM) ? samplesPerBlock
        : 1u;
    ALBuf.mSampleRate = gsl::narrow_cast<ALuint>(freq);
    ALBuf.mChannels = DstChannels;
    ALBuf.mType = DstType;
    ALBuf.mAmbiOrder = ambiorder;

    ALBuf.mSampleLen = blocks * samplesPerBlock;
    ALBuf.mLoopStart = 0;
    ALBuf.mLoopEnd = ALBuf.mSampleLen;

#if ALSOFT_EAX
    if(ALBuf.mEaxXRamMode == EaxStorage::Hardware)
        eax_x_ram_apply(*context.mALDevice, ALBuf);
#endif
}


struct DecompResult { FmtChannels channels; FmtType type; };
auto DecomposeUserFormat(ALenum const format) noexcept -> std::optional<DecompResult>
{
    struct FormatMap {
        ALenum format;
        DecompResult result;
    };
    static constexpr auto UserFmtList = std::to_array<FormatMap>({
        {AL_FORMAT_MONO8,             {FmtChannels::Mono, FmtType::UByte}  },
        {AL_FORMAT_MONO16,            {FmtChannels::Mono, FmtType::Short}  },
        {AL_FORMAT_MONO_I32,          {FmtChannels::Mono, FmtType::Int}    },
        {AL_FORMAT_MONO_FLOAT32,      {FmtChannels::Mono, FmtType::Float}  },
        {AL_FORMAT_MONO_DOUBLE_EXT,   {FmtChannels::Mono, FmtType::Double} },
        {AL_FORMAT_MONO_IMA4,         {FmtChannels::Mono, FmtType::IMA4}   },
        {AL_FORMAT_MONO_MSADPCM_SOFT, {FmtChannels::Mono, FmtType::MSADPCM}},
        {AL_FORMAT_MONO_MULAW,        {FmtChannels::Mono, FmtType::Mulaw}  },
        {AL_FORMAT_MONO_ALAW_EXT,     {FmtChannels::Mono, FmtType::Alaw}   },

        {AL_FORMAT_STEREO8,             {FmtChannels::Stereo, FmtType::UByte}  },
        {AL_FORMAT_STEREO16,            {FmtChannels::Stereo, FmtType::Short}  },
        {AL_FORMAT_STEREO_I32,          {FmtChannels::Stereo, FmtType::Int}    },
        {AL_FORMAT_STEREO_FLOAT32,      {FmtChannels::Stereo, FmtType::Float}  },
        {AL_FORMAT_STEREO_DOUBLE_EXT,   {FmtChannels::Stereo, FmtType::Double} },
        {AL_FORMAT_STEREO_IMA4,         {FmtChannels::Stereo, FmtType::IMA4}   },
        {AL_FORMAT_STEREO_MSADPCM_SOFT, {FmtChannels::Stereo, FmtType::MSADPCM}},
        {AL_FORMAT_STEREO_MULAW,        {FmtChannels::Stereo, FmtType::Mulaw}  },
        {AL_FORMAT_STEREO_ALAW_EXT,     {FmtChannels::Stereo, FmtType::Alaw}   },

        {AL_FORMAT_REAR8,        {FmtChannels::Rear, FmtType::UByte}},
        {AL_FORMAT_REAR16,       {FmtChannels::Rear, FmtType::Short}},
        {AL_FORMAT_REAR32,       {FmtChannels::Rear, FmtType::Float}},
        {AL_FORMAT_REAR_I32,     {FmtChannels::Rear, FmtType::Int}  },
        {AL_FORMAT_REAR_FLOAT32, {FmtChannels::Rear, FmtType::Float}},
        {AL_FORMAT_REAR_MULAW,   {FmtChannels::Rear, FmtType::Mulaw}},

        {AL_FORMAT_QUAD8_LOKI,  {FmtChannels::Quad, FmtType::UByte}},
        {AL_FORMAT_QUAD16_LOKI, {FmtChannels::Quad, FmtType::Short}},

        {AL_FORMAT_QUAD8,        {FmtChannels::Quad, FmtType::UByte}},
        {AL_FORMAT_QUAD16,       {FmtChannels::Quad, FmtType::Short}},
        {AL_FORMAT_QUAD32,       {FmtChannels::Quad, FmtType::Float}},
        {AL_FORMAT_QUAD_I32,     {FmtChannels::Quad, FmtType::Int}  },
        {AL_FORMAT_QUAD_FLOAT32, {FmtChannels::Quad, FmtType::Float}},
        {AL_FORMAT_QUAD_MULAW,   {FmtChannels::Quad, FmtType::Mulaw}},

        {AL_FORMAT_51CHN8,        {FmtChannels::X51, FmtType::UByte}},
        {AL_FORMAT_51CHN16,       {FmtChannels::X51, FmtType::Short}},
        {AL_FORMAT_51CHN32,       {FmtChannels::X51, FmtType::Float}},
        {AL_FORMAT_51CHN_I32,     {FmtChannels::X51, FmtType::Int}  },
        {AL_FORMAT_51CHN_FLOAT32, {FmtChannels::X51, FmtType::Float}},
        {AL_FORMAT_51CHN_MULAW,   {FmtChannels::X51, FmtType::Mulaw}},

        {AL_FORMAT_61CHN8,        {FmtChannels::X61, FmtType::UByte}},
        {AL_FORMAT_61CHN16,       {FmtChannels::X61, FmtType::Short}},
        {AL_FORMAT_61CHN32,       {FmtChannels::X61, FmtType::Float}},
        {AL_FORMAT_61CHN_I32,     {FmtChannels::X61, FmtType::Int}  },
        {AL_FORMAT_61CHN_FLOAT32, {FmtChannels::X61, FmtType::Float}},
        {AL_FORMAT_61CHN_MULAW,   {FmtChannels::X61, FmtType::Mulaw}},

        {AL_FORMAT_71CHN8,        {FmtChannels::X71, FmtType::UByte}},
        {AL_FORMAT_71CHN16,       {FmtChannels::X71, FmtType::Short}},
        {AL_FORMAT_71CHN32,       {FmtChannels::X71, FmtType::Float}},
        {AL_FORMAT_71CHN_I32,     {FmtChannels::X71, FmtType::Int}  },
        {AL_FORMAT_71CHN_FLOAT32, {FmtChannels::X71, FmtType::Float}},
        {AL_FORMAT_71CHN_MULAW,   {FmtChannels::X71, FmtType::Mulaw}},

        {AL_FORMAT_BFORMAT2D_8,       {FmtChannels::BFormat2D, FmtType::UByte}},
        {AL_FORMAT_BFORMAT2D_16,      {FmtChannels::BFormat2D, FmtType::Short}},
        {AL_FORMAT_BFORMAT2D_I32,     {FmtChannels::BFormat2D, FmtType::Int}  },
        {AL_FORMAT_BFORMAT2D_FLOAT32, {FmtChannels::BFormat2D, FmtType::Float}},
        {AL_FORMAT_BFORMAT2D_MULAW,   {FmtChannels::BFormat2D, FmtType::Mulaw}},

        {AL_FORMAT_BFORMAT3D_8,       {FmtChannels::BFormat3D, FmtType::UByte}},
        {AL_FORMAT_BFORMAT3D_16,      {FmtChannels::BFormat3D, FmtType::Short}},
        {AL_FORMAT_BFORMAT3D_I32,     {FmtChannels::BFormat3D, FmtType::Int}  },
        {AL_FORMAT_BFORMAT3D_FLOAT32, {FmtChannels::BFormat3D, FmtType::Float}},
        {AL_FORMAT_BFORMAT3D_MULAW,   {FmtChannels::BFormat3D, FmtType::Mulaw}},

        {AL_FORMAT_UHJ2CHN8_SOFT,        {FmtChannels::UHJ2, FmtType::UByte}  },
        {AL_FORMAT_UHJ2CHN16_SOFT,       {FmtChannels::UHJ2, FmtType::Short}  },
        {AL_FORMAT_UHJ2CHN_I32_SOFT,     {FmtChannels::UHJ2, FmtType::Int}    },
        {AL_FORMAT_UHJ2CHN_FLOAT32_SOFT, {FmtChannels::UHJ2, FmtType::Float}  },
        {AL_FORMAT_UHJ2CHN_MULAW_SOFT,   {FmtChannels::UHJ2, FmtType::Mulaw}  },
        {AL_FORMAT_UHJ2CHN_ALAW_SOFT,    {FmtChannels::UHJ2, FmtType::Alaw}   },
        {AL_FORMAT_UHJ2CHN_IMA4_SOFT,    {FmtChannels::UHJ2, FmtType::IMA4}   },
        {AL_FORMAT_UHJ2CHN_MSADPCM_SOFT, {FmtChannels::UHJ2, FmtType::MSADPCM}},

        {AL_FORMAT_UHJ3CHN8_SOFT,        {FmtChannels::UHJ3, FmtType::UByte}},
        {AL_FORMAT_UHJ3CHN16_SOFT,       {FmtChannels::UHJ3, FmtType::Short}},
        {AL_FORMAT_UHJ3CHN_I32_SOFT,     {FmtChannels::UHJ3, FmtType::Int}  },
        {AL_FORMAT_UHJ3CHN_FLOAT32_SOFT, {FmtChannels::UHJ3, FmtType::Float}},
        {AL_FORMAT_UHJ3CHN_MULAW_SOFT,   {FmtChannels::UHJ3, FmtType::Mulaw}},
        {AL_FORMAT_UHJ3CHN_ALAW_SOFT,    {FmtChannels::UHJ3, FmtType::Alaw} },

        {AL_FORMAT_UHJ4CHN8_SOFT,        {FmtChannels::UHJ4, FmtType::UByte}},
        {AL_FORMAT_UHJ4CHN16_SOFT,       {FmtChannels::UHJ4, FmtType::Short}},
        {AL_FORMAT_UHJ4CHN_I32_SOFT,     {FmtChannels::UHJ4, FmtType::Int}  },
        {AL_FORMAT_UHJ4CHN_FLOAT32_SOFT, {FmtChannels::UHJ4, FmtType::Float}},
        {AL_FORMAT_UHJ4CHN_MULAW_SOFT,   {FmtChannels::UHJ4, FmtType::Mulaw}},
        {AL_FORMAT_UHJ4CHN_ALAW_SOFT,    {FmtChannels::UHJ4, FmtType::Alaw} },
    });

    if(const auto iter = std::ranges::find(UserFmtList, format, &FormatMap::format);
        iter != UserFmtList.end())
        return iter->result;
    return std::nullopt;
}


void alGenBuffers_(al::Context& context, ALsizei const n, ALuint *const buffers) noexcept
try {
    if(n < 0)
        context.throw_error(AL_INVALID_VALUE, "Generating {} buffers", n);
    if(n <= 0) [[unlikely]] return;

    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    const auto bids = std::views::counted(buffers, n);
    if(!EnsureBuffers(device, bids.size()))
        context.throw_error(AL_OUT_OF_MEMORY, "Failed to allocate {} buffer{}", n,
            (n==1) ? "" : "s");

    std::ranges::generate(bids, [&device]{ return AllocBuffer(device)->mId; });
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alDeleteBuffers_(al::Context& context, ALsizei const n, const ALuint *const buffers) noexcept
try {
    if(n < 0)
        context.throw_error(AL_INVALID_VALUE, "Deleting {} buffers", n);
    if(n <= 0) [[unlikely]] return;

    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    /* First try to find any buffers that are invalid or in-use. */
    auto const bids = std::views::counted(buffers, n);
    std::ranges::for_each(bids, [&context](ALuint const bid)
    {
        if(!bid) return;
        auto const& albuf = LookupBuffer(context, bid);
        if(albuf.mRef.load(std::memory_order_relaxed) != 0)
            context.throw_error(AL_INVALID_OPERATION, "Deleting in-use buffer {}", bid);
    });

    /* All good. Delete non-0 buffer IDs. */
    std::ranges::for_each(bids, [&device](ALuint const bid) -> void
    {
        if(auto *const buffer = LookupBuffer(std::nothrow, device, bid))
            FreeBuffer(device, *buffer);
    });
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

auto alIsBuffer_(al::Context& context, ALuint const buffer) noexcept -> ALboolean
{
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};
    if(buffer == 0 || LookupBuffer(std::nothrow, device, buffer) != nullptr)
        return AL_TRUE;
    return AL_FALSE;
}


void alBufferStorageSOFT_(al::Context& context, ALuint const buffer, ALenum const format,
    void const *const data, ALsizei const size, ALsizei const freq, ALbitfieldSOFT const flags)
    noexcept
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto& albuf = LookupBuffer(context, buffer);
    if(size < 0)
        context.throw_error(AL_INVALID_VALUE, "Negative storage size {}", size);
    if(freq < 1)
        context.throw_error(AL_INVALID_VALUE, "Invalid sample rate {}", freq);
    if((flags&INVALID_STORAGE_MASK) != 0)
        context.throw_error(AL_INVALID_VALUE, "Invalid storage flags {:#x}",
            flags&INVALID_STORAGE_MASK);
    if((flags&AL_MAP_PERSISTENT_BIT_SOFT) && !(flags&MAP_READ_WRITE_FLAGS))
        context.throw_error(AL_INVALID_VALUE,
            "Declaring persistently mapped storage without read or write access");

    auto const usrfmt = DecomposeUserFormat(format);
    if(!usrfmt)
        context.throw_error(AL_INVALID_ENUM, "Invalid format {:#04x}", as_unsigned(format));

    auto *const bdata = static_cast<const std::byte*>(data);
    auto const usize = gsl::narrow<ALuint>(size);
    LoadData(context, albuf, freq, usize, usrfmt->channels, usrfmt->type,
        std::span{bdata, bdata ? usize : 0u}, flags);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alBufferData_(al::Context& context, ALuint const buffer, ALenum const format,
    void const *const data, ALsizei const size, ALsizei const freq) noexcept
{
    alBufferStorageSOFT_(context, buffer, format, data, size, freq, 0);
}

void alBufferDataStatic_(al::Context& context, ALuint const buffer, ALenum const format,
    void *const data, ALsizei const size, ALsizei const freq) noexcept
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto& albuf = LookupBuffer(context, buffer);
    if(size < 0)
        context.throw_error(AL_INVALID_VALUE, "Negative storage size {}", size);
    if(freq < 1)
        context.throw_error(AL_INVALID_VALUE, "Invalid sample rate {}", freq);

    auto const usrfmt = DecomposeUserFormat(format);
    if(!usrfmt)
        context.throw_error(AL_INVALID_ENUM, "Invalid format {:#04x}", as_unsigned(format));

    PrepareUserPtr(context, albuf, freq, usrfmt->channels, usrfmt->type, data,
        gsl::narrow<ALuint>(size));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alBufferCallbackSOFT_(al::Context& context, ALuint const buffer, ALenum const format,
    ALsizei const freq, ALBUFFERCALLBACKTYPESOFT const callback, void *const userptr) noexcept
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto& albuf = LookupBuffer(context, buffer);
    if(freq < 1)
        context.throw_error(AL_INVALID_VALUE, "Invalid sample rate {}", freq);
    if(callback == nullptr)
        context.throw_error(AL_INVALID_VALUE, "NULL callback");

    auto usrfmt = DecomposeUserFormat(format);
    if(!usrfmt)
        context.throw_error(AL_INVALID_ENUM, "Invalid format {:#04x}", as_unsigned(format));

    PrepareCallback(context, albuf, freq, usrfmt->channels, usrfmt->type, callback, userptr);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alBufferSubDataSOFT_(al::Context& context, ALuint const buffer, ALenum const format,
    void const *const data, ALsizei const offset, ALsizei const length) noexcept
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto& albuf = LookupBuffer(context, buffer);

    auto const usrfmt = DecomposeUserFormat(format);
    if(!usrfmt)
        context.throw_error(AL_INVALID_ENUM, "Invalid format {:#04x}", as_unsigned(format));

    const auto unpack_align = albuf.mUnpackAlign;
    const auto align = SanitizeAlignment(usrfmt->type, unpack_align);
    if(align < 1)
        context.throw_error(AL_INVALID_VALUE, "Invalid unpack alignment {}", unpack_align);
    if(usrfmt->channels != albuf.mChannels || usrfmt->type != albuf.mType)
        context.throw_error(AL_INVALID_ENUM, "Unpacking data with mismatched format");
    if(align != albuf.mBlockAlign)
        context.throw_error(AL_INVALID_VALUE,
            "Unpacking data with alignment {} does not match original alignment {}", align,
            albuf.mBlockAlign);
    if(albuf.isBFormat() && albuf.mUnpackAmbiOrder != albuf.mAmbiOrder)
        context.throw_error(AL_INVALID_VALUE, "Unpacking data with mismatched ambisonic order");
    if(albuf.mMappedAccess != 0)
        context.throw_error(AL_INVALID_OPERATION, "Unpacking data into mapped buffer {}", buffer);

    const auto num_chans = albuf.channelsFromFmt();
    const auto byte_align = (albuf.mType == FmtType::IMA4) ? ((align-1u)/2u + 4u) * num_chans :
        (albuf.mType == FmtType::MSADPCM) ? ((align-2u)/2u + 7u) * num_chans :
        (align * albuf.bytesFromFmt() * num_chans);

    if(offset < 0 || length < 0)
        context.throw_error(AL_INVALID_VALUE, "Invalid data sub-range {} + {} on buffer {}",
            offset, length, buffer);
    auto const uoffset = gsl::narrow<std::size_t>(offset);
    auto const ulength = gsl::narrow<std::size_t>(length);
    if(uoffset > albuf.mOriginalSize || ulength > albuf.mOriginalSize - uoffset)
        context.throw_error(AL_INVALID_VALUE, "Invalid data sub-range {} + {} on buffer {}",
            offset, length, buffer);
    if((uoffset%byte_align) != 0)
        context.throw_error(AL_INVALID_VALUE,
            "Sub-range offset {} is not a multiple of frame size {} ({} unpack alignment)",
            offset, byte_align, align);
    if((ulength%byte_align) != 0)
        context.throw_error(AL_INVALID_VALUE,
            "Sub-range length {} is not a multiple of frame size {} ({} unpack alignment)",
            length, byte_align, align);

    auto bufferbytes = std::visit([](auto &datavec)
    { return std::as_writable_bytes(datavec); }, albuf.mData);
    std::ranges::copy(std::views::counted(static_cast<std::byte const*>(data), length),
        (bufferbytes | std::views::drop(offset)).begin());
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


auto alMapBufferSOFT_(al::Context& context, ALuint const buffer, ALsizei const offset,
    ALsizei const length, ALbitfieldSOFT const access) noexcept -> void*
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto& albuf = LookupBuffer(context, buffer);
    if((access&INVALID_MAP_FLAGS) != 0)
        context.throw_error(AL_INVALID_VALUE, "Invalid map flags {:#x}",
            access&INVALID_MAP_FLAGS);
    if(!(access&MAP_READ_WRITE_FLAGS))
        context.throw_error(AL_INVALID_VALUE, "Mapping buffer {} without read or write access",
            buffer);

    auto const unavailable = (albuf.mAccess^access) & access;
    if(albuf.mRef.load(std::memory_order_relaxed) != 0 && !(access&AL_MAP_PERSISTENT_BIT_SOFT))
        context.throw_error(AL_INVALID_OPERATION,
            "Mapping in-use buffer {} without persistent mapping", buffer);
    if(albuf.mMappedAccess != 0)
        context.throw_error(AL_INVALID_OPERATION, "Mapping already-mapped buffer {}", buffer);
    if((unavailable&AL_MAP_READ_BIT_SOFT))
        context.throw_error(AL_INVALID_VALUE, "Mapping buffer {} for reading without read access",
            buffer);
    if((unavailable&AL_MAP_WRITE_BIT_SOFT))
        context.throw_error(AL_INVALID_VALUE,
            "Mapping buffer {} for writing without write access", buffer);
    if((unavailable&AL_MAP_PERSISTENT_BIT_SOFT))
        context.throw_error(AL_INVALID_VALUE,
            "Mapping buffer {} persistently without persistent access", buffer);
    if(offset < 0 || length <= 0)
        context.throw_error(AL_INVALID_VALUE, "Mapping invalid range {} + {} for buffer {}",
            offset, length, buffer);
    auto const uoffset = gsl::narrow<std::size_t>(offset);
    if(uoffset >= albuf.mOriginalSize
        || gsl::narrow<std::size_t>(length) > albuf.mOriginalSize - uoffset)
        context.throw_error(AL_INVALID_VALUE, "Mapping invalid range {} + {} for buffer {}",
            offset, length, buffer);

    auto *const retval = std::visit([uoffset](auto& datavec)
    { return &std::as_writable_bytes(datavec)[uoffset]; }, albuf.mData);
    albuf.mMappedAccess = access;
    albuf.mMappedOffset = offset;
    albuf.mMappedSize = length;
    return retval;
}
catch(al::base_exception&) {
    return nullptr;
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
    return nullptr;
}

void alUnmapBufferSOFT_(al::Context& context, ALuint const buffer) noexcept
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto& albuf = LookupBuffer(context, buffer);
    if(albuf.mMappedAccess == 0)
        context.throw_error(AL_INVALID_OPERATION, "Unmapping unmapped buffer {}", buffer);

    albuf.mMappedAccess = 0;
    albuf.mMappedOffset = 0;
    albuf.mMappedSize = 0;
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alFlushMappedBufferSOFT_(al::Context& context, ALuint const buffer, ALsizei const offset,
    ALsizei const length) noexcept
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto const& albuf = LookupBuffer(context, buffer);
    if(!(albuf.mMappedAccess&AL_MAP_WRITE_BIT_SOFT))
        context.throw_error(AL_INVALID_OPERATION,
            "Flushing buffer {} while not mapped for writing", buffer);
    if(offset < albuf.mMappedOffset || length <= 0
        || offset >= albuf.mMappedOffset+albuf.mMappedSize
        || length > albuf.mMappedOffset+albuf.mMappedSize-offset)
        context.throw_error(AL_INVALID_VALUE, "Flushing invalid range {}+{} on buffer {}", offset,
            length, buffer);

    /* FIXME: Need to use some method of double-buffering for the mixer and app
     * to hold separate memory, which can be safely transferred asynchronously.
     * Currently we just say the app shouldn't write where OpenAL's reading,
     * and hope for the best...
     */
    std::atomic_thread_fence(std::memory_order_seq_cst);
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alBufferfvzSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALfloat const*const valptr [[maybe_unused]], std::size_t const count [[maybe_unused]]) noexcept
try {
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    std::ignore = LookupBuffer(context, buffer);
    /* Query only */

    context.throw_error(AL_INVALID_ENUM, "Invalid buffer float property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alBufferf_(al::Context& context, ALuint const buffer, ALenum const param, ALfloat const value)
    noexcept
{
    alBufferfvzSOFT_(context, buffer, param, &value, 1);
}

void alBuffer3f_(al::Context& context, ALuint const buffer, ALenum const param,
    ALfloat const value1, ALfloat const value2, ALfloat const value3) noexcept
try {
    if(NumValsFromProp(BufferParamF{param}) == 3)
    {
        auto const vals = std::array{value1, value2, value3};
        return alBufferfvzSOFT_(context, buffer, param, vals.data(), vals.size());
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid buffer 3-float property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alBufferfv_(al::Context& context, ALuint const buffer, ALenum const param,
    ALfloat const*const values) noexcept
try {
    if(auto const count = NumValsFromProp(BufferParamF{param}); count > 0)
        alBufferfvzSOFT_(context, buffer, param, values, count);
    else
        context.throw_error(AL_INVALID_ENUM, "Invalid buffer float property {:#04x}",
            as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alBufferivzSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint const*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto& albuf = LookupBuffer(context, buffer);
    switch(BufferParamI{param})
    {
    case BufferParamI::Frequency:
    case BufferParamI::Bits:
    case BufferParamI::Channels:
    case BufferParamI::Size:
    case BufferParamI::ByteLengthSOFT:
    case BufferParamI::SampleLengthSOFT:
        context.throw_error(AL_INVALID_OPERATION, "Setting read-only buffer property {:#04x}",
            as_unsigned(param));

    case BufferParamI::UnpackBlockAlignmentSOFT:
        CheckSize(1);
        if(values[0] < 0)
            context.throw_error(AL_INVALID_VALUE, "Invalid unpack block alignment {}", values[0]);
        albuf.mUnpackAlign = gsl::narrow_cast<ALuint>(values[0]);
        return;

    case BufferParamI::PackBlockAlignmentSOFT:
        CheckSize(1);
        if(values[0] < 0)
            context.throw_error(AL_INVALID_VALUE, "Invalid pack block alignment {}", values[0]);
        albuf.mPackAlign = gsl::narrow_cast<ALuint>(values[0]);
        return;

    case BufferParamI::AmbisonicLayoutSOFT:
        CheckSize(1);
        if(albuf.mRef.load(std::memory_order_relaxed) != 0)
            context.throw_error(AL_INVALID_OPERATION,
                "Modifying in-use buffer {}'s ambisonic layout", buffer);
        if(const auto layout = AmbiLayoutFromEnum(values[0]))
        {
            if(layout.value() == AmbiLayout::FuMa && albuf.mAmbiOrder > 3)
                context.throw_error(AL_INVALID_OPERATION,
                    "Cannot set FuMa layout for {}{} order B-Format data", albuf.mAmbiOrder,
                    GetCounterSuffix(albuf.mAmbiOrder));
            albuf.mAmbiLayout = layout.value();
            return;
        }
        context.throw_error(AL_INVALID_VALUE, "Invalid unpack ambisonic layout {:#04x}",
            as_unsigned(values[0]));

    case BufferParamI::AmbisonicScalingSOFT:
        CheckSize(1);
        if(albuf.mRef.load(std::memory_order_relaxed) != 0)
            context.throw_error(AL_INVALID_OPERATION,
                "Modifying in-use buffer {}'s ambisonic scaling", buffer);
        if(const auto scaling = AmbiScalingFromEnum(values[0]))
        {
            if(scaling.value() == AmbiScaling::FuMa && albuf.mAmbiOrder > 3)
                context.throw_error(AL_INVALID_OPERATION,
                    "Cannot set FuMa scaling for {}{} order B-Format data", albuf.mAmbiOrder,
                    GetCounterSuffix(albuf.mAmbiOrder));
            albuf.mAmbiScaling = scaling.value();
            return;
        }
        context.throw_error(AL_INVALID_VALUE, "Invalid unpack ambisonic scaling {:#04x}",
            as_unsigned(values[0]));

    case BufferParamI::UnpackAmbisonicOrderSOFT:
        CheckSize(1);
        if(values[0] < 1 or values[0] > 14)
            context.throw_error(AL_INVALID_VALUE, "Invalid unpack ambisonic order {}", values[0]);
        albuf.mUnpackAmbiOrder = gsl::narrow_cast<ALuint>(values[0]);
        return;

    case BufferParamI::LoopPointsSOFT:
        CheckSize(2);
        if(albuf.mRef.load(std::memory_order_relaxed) != 0)
            context.throw_error(AL_INVALID_OPERATION, "Modifying in-use buffer {}'s loop points",
                buffer);
        if(values[0] < 0 or values[0] >= values[1]
            or gsl::narrow_cast<ALuint>(values[1]) > albuf.mSampleLen)
            context.throw_error(AL_INVALID_VALUE,
                "Invalid loop point range {} -> {} on buffer {}", values[0], values[1], buffer);

        albuf.mLoopStart = gsl::narrow_cast<ALuint>(values[0]);
        albuf.mLoopEnd = gsl::narrow_cast<ALuint>(values[1]);
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid buffer integer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alBufferi_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint const value) noexcept
{
    alBufferivzSOFT_(context, buffer, param, &value, 1);
}

void alBuffer3i_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint const value1, ALint const value2, ALint const value3) noexcept
try {
    if(NumValsFromProp(BufferParamI{param}) == 3)
    {
        auto const vals = std::array{value1, value2, value3};
        return alBufferivzSOFT_(context, buffer, param, vals.data(), vals.size());
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid buffer 3-integer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alBufferiv_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint const*const values) noexcept
try {
    if(auto const count = NumValsFromProp(BufferParamI{param}); count > 0)
        alBufferivzSOFT_(context, buffer, param, values, count);
    else
        context.throw_error(AL_INVALID_ENUM, "Invalid buffer integer property {:#04x}",
            as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alGetBufferfvzSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALfloat*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto const& albuf = LookupBuffer(context, buffer);
    switch(BufferParamF{param})
    {
    case BufferParamF::SecLengthSOFT:
        CheckSize(1);
        values[0] = (albuf.mSampleRate < 1) ? 0.0f :
            (gsl::narrow_cast<float>(albuf.mSampleLen)/gsl::narrow_cast<float>(albuf.mSampleRate));
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid buffer float property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetBufferf_(al::Context& context, ALuint const buffer, ALenum const param,
    ALfloat*const value) noexcept
{
    alGetBufferfvzSOFT_(context, buffer, param, value, 1);
}

void alGetBuffer3f_(al::Context& context, ALuint const buffer, ALenum const param,
    ALfloat*const value1, ALfloat*const value2, ALfloat*const value3) noexcept
try {
    if(!value1 || !value2 || !value3)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    if(NumValsFromProp(BufferParamF{param}) == 3)
    {
        auto vals = std::array<ALfloat, 3>{};
        alGetBufferfvzSOFT_(context, buffer, param, vals.data(), vals.size());
        std::ranges::copy(vals, std::views::transform(std::array{value1, value2, value3},
            al::dereference{}).begin());
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid buffer 3-float property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetBufferfv_(al::Context& context, ALuint const buffer, ALenum const param,
    ALfloat*const values) noexcept
try {
    if (auto const count = NumValsFromProp(BufferParamF{param}); count > 0)
        alGetBufferfvzSOFT_(context, buffer, param, values, count);
    else
        context.throw_error(AL_INVALID_ENUM, "Invalid buffer float property {:#04x}",
            as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alGetBufferivzSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint*const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto const& albuf = LookupBuffer(context, buffer);

    switch(BufferParamI{param})
    {
    case BufferParamI::Frequency:
        CheckSize(1);
        values[0] = gsl::narrow_cast<ALint>(albuf.mSampleRate);
        return;

    case BufferParamI::Bits:
        CheckSize(1);
        values[0] = (albuf.mType == FmtType::IMA4 || albuf.mType == FmtType::MSADPCM) ? 4
            : gsl::narrow_cast<ALint>(albuf.bytesFromFmt() * 8u);
        return;

    case BufferParamI::Channels:
        CheckSize(1);
        values[0] = gsl::narrow_cast<ALint>(albuf.channelsFromFmt());
        return;

    case BufferParamI::Size:
        CheckSize(1);
        if(albuf.mCallback)
            values[0] = 0;
        else
            values[0] = std::visit([](auto &dataspan) -> ALint
                { return gsl::narrow_cast<ALint>(dataspan.size_bytes()); },
                albuf.mData);
        return;

    case BufferParamI::ByteLengthSOFT:
        CheckSize(1);
        values[0] = gsl::narrow_cast<ALint>(albuf.mSampleLen / albuf.mBlockAlign
            * albuf.blockSizeFromFmt());
        return;

    case BufferParamI::SampleLengthSOFT:
        CheckSize(1);
        values[0] = gsl::narrow_cast<ALint>(albuf.mSampleLen);
        return;

    case BufferParamI::UnpackBlockAlignmentSOFT:
        CheckSize(1);
        values[0] = gsl::narrow_cast<ALint>(albuf.mUnpackAlign);
        return;

    case BufferParamI::PackBlockAlignmentSOFT:
        CheckSize(1);
        values[0] = gsl::narrow_cast<ALint>(albuf.mPackAlign);
        return;

    case BufferParamI::AmbisonicLayoutSOFT:
        CheckSize(1);
        values[0] = EnumFromAmbiLayout(albuf.mAmbiLayout);
        return;

    case BufferParamI::AmbisonicScalingSOFT:
        CheckSize(1);
        values[0] = EnumFromAmbiScaling(albuf.mAmbiScaling);
        return;

    case BufferParamI::UnpackAmbisonicOrderSOFT:
        CheckSize(1);
        values[0] = gsl::narrow_cast<ALint>(albuf.mUnpackAmbiOrder);
        return;

    case BufferParamI::LoopPointsSOFT:
        CheckSize(2);
        values[0] = gsl::narrow_cast<ALint>(albuf.mLoopStart);
        values[1] = gsl::narrow_cast<ALint>(albuf.mLoopEnd);
        break;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid buffer integer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetBufferi_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint*const value) noexcept
{
    alGetBufferivzSOFT_(context, buffer, param, value, 1);
}

void alGetBuffer3i_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint*const value1, ALint*const value2, ALint*const value3) noexcept
try {
    if(!value1 || !value2 || !value3)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    if(NumValsFromProp(BufferParamI{param}) == 3)
    {
        auto vals = std::array<ALint, 3>{};
        alGetBufferivzSOFT_(context, buffer, param, vals.data(), vals.size());
        std::ranges::copy(vals, std::views::transform(std::array{value1, value2, value3},
            al::dereference{}).begin());
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid buffer 3-integer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetBufferiv_(al::Context& context, ALuint const buffer, ALenum const param,
    ALint*const values) noexcept
try {
    if(auto const count = NumValsFromProp(BufferParamI{param}); count > 0)
        alGetBufferivzSOFT_(context, buffer, param, values, count);
    else
        context.throw_error(AL_INVALID_ENUM, "Invalid buffer integer property {:#04x}",
            as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


void alGetBufferPtrvzSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALvoid**const valptr, std::size_t const count) noexcept
try {
    if(!valptr)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    auto const values = std::span{valptr, count};
    auto const CheckSize = GetSizeChecker(context, param, values);

    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto const& albuf = LookupBuffer(context, buffer);
    switch(BufferParamP{param})
    {
    case BufferParamP::CallbackFunction:
        CheckSize(1);
        /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
        values[0] = reinterpret_cast<void*>(albuf.mCallback);
        return;
    case BufferParamP::CallbackUserParam:
        CheckSize(1);
        values[0] = albuf.mUserData;
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid buffer pointer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetBufferPtrSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALvoid**const value) noexcept
{
    alGetBufferPtrvzSOFT_(context, buffer, param, value, 1);
}

void alGetBuffer3PtrSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALvoid**const value1, ALvoid**const value2, ALvoid**const value3) noexcept
try {
    if(!value1 || !value2 || !value3)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");
    if(NumValsFromProp(BufferParamP{param}) == 3)
    {
        auto vals = std::array<ALvoid*, 3>{};
        alGetBufferPtrvzSOFT_(context, buffer, param, vals.data(), vals.size());
        std::ranges::copy(vals, std::views::transform(std::array{value1, value2, value3},
            al::dereference{}).begin());
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid buffer 3-pointer property {:#04x}",
        as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}

void alGetBufferPtrvSOFT_(al::Context& context, ALuint const buffer, ALenum const param,
    ALvoid**const values) noexcept
try {
    if(auto const count = NumValsFromProp(BufferParamP{param}); count > 0)
        alGetBufferPtrvzSOFT_(context, buffer, param, values, count);
    else
        context.throw_error(AL_INVALID_ENUM, "Invalid buffer pointer property {:#04x}",
            as_unsigned(param));
}
catch(al::base_exception&) {
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
}


#if ALSOFT_EAX
auto EAXSetBufferMode_(al::Context& context, ALsizei const n, ALuint const *const buffers,
    ALint const value) noexcept -> ALboolean
try {
    if(!eax_g_is_enabled)
        context.throw_error(AL_INVALID_OPERATION, "EAX not enabled");

    const auto storage = EaxStorageFromEnum(value);
    if(!storage)
        context.throw_error(AL_INVALID_ENUM, "Unsupported X-RAM mode {:#x}", as_unsigned(value));

    if(n == 0)
        return AL_TRUE;

    if(n < 0)
        context.throw_error(AL_INVALID_VALUE, "Buffer count {} out of range", n);
    if(!buffers)
        context.throw_error(AL_INVALID_VALUE, "Null AL buffers");

    auto &device = *context.mALDevice;
    auto const devlock = std::lock_guard{device.BufferLock};

    /* Special-case setting a single buffer, to avoid extraneous allocations. */
    if(n == 1)
    {
        auto const bufid = *buffers;
        if(bufid == AL_NONE)
            return AL_TRUE;

        auto& buffer = LookupBuffer(context, bufid);

        /* TODO: Is the store location allowed to change for in-use buffers, or
         * only when not set/queued on a source?
         */

        if(*storage == EaxStorage::Hardware)
        {
            if(!buffer.mEaxXRamIsHardware
                && buffer.mOriginalSize > device.eax_x_ram_free_size)
                context.throw_error(AL_OUT_OF_MEMORY,
                    "Out of X-RAM memory (need: {}, avail: {})", buffer.mOriginalSize,
                    device.eax_x_ram_free_size);

            eax_x_ram_apply(device, buffer);
        }
        else
            eax_x_ram_clear(device, buffer);
        buffer.mEaxXRamMode = *storage;
        return AL_TRUE;
    }

    /* Validate the buffers. */
    auto buflist = std::unordered_set<gsl::not_null<al::Buffer*>>{};
    for(ALuint const bufid : std::views::counted(buffers, n))
    {
        if(bufid == AL_NONE)
            continue;

        auto& buffer = LookupBuffer(context, bufid);

        /* TODO: Is the store location allowed to change for in-use buffers, or
         * only when not set/queued on a source?
         */

        buflist.emplace(&buffer);
    }

    if(*storage == EaxStorage::Hardware)
    {
        auto total_needed = 0_uz;
        for(auto const &buffer : buflist | std::views::transform(al::dereference{}))
        {
            if(!buffer.mEaxXRamIsHardware)
            {
                std::size_t newtotal;
                if(al::ckd_add(&newtotal, buffer.mOriginalSize, total_needed))
                    context.throw_error(AL_OUT_OF_MEMORY, "Size overflow ({} + {})",
                        buffer.mOriginalSize, total_needed);
                total_needed = newtotal;
            }
        }
        if(total_needed > device.eax_x_ram_free_size)
            context.throw_error(AL_OUT_OF_MEMORY, "Out of X-RAM memory (need: {}, avail: {})",
                total_needed, device.eax_x_ram_free_size);
    }

    /* Update the mode. */
    for(auto &buffer : buflist | std::views::transform(al::dereference{}))
    {
        if(*storage == EaxStorage::Hardware)
            eax_x_ram_apply(device, buffer);
        else
            eax_x_ram_clear(device, buffer);
        buffer.mEaxXRamMode = *storage;
    }

    return AL_TRUE;
}
catch(al::base_exception&) {
    return AL_FALSE;
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
    return AL_FALSE;
}

auto EAXGetBufferMode_(al::Context& context, ALuint const buffer, ALint *const pReserved) noexcept
    -> ALenum
try {
    if(!eax_g_is_enabled)
        context.throw_error(AL_INVALID_OPERATION, "EAX not enabled.");

    if(pReserved)
        context.throw_error(AL_INVALID_VALUE, "Non-null reserved parameter");

    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    auto const& al_buffer = LookupBuffer(context, buffer);
    return EnumFromEaxStorage(al_buffer.mEaxXRamMode);
}
catch(al::base_exception&) {
    return AL_NONE;
}
catch(std::exception& e) {
    ERR("Caught exception: {}", e.what());
    return AL_NONE;
}
#endif /* ALSOFT_EAX */

} // namespace

DECL_FUNC(AL_API, void, alGenBuffers, ALsizei,n, ALuint*,buffers)
DECL_FUNC(AL_API, void, alDeleteBuffers, ALsizei,n, const ALuint*,buffers)
DECL_FUNC(AL_API, ALboolean, alIsBuffer, ALuint,buffer)

DECL_FUNC(AL_API, void, alBufferData, ALuint,buffer, ALenum,format, const ALvoid*,data, ALsizei,size, ALsizei,freq)
DECL_FUNCEXT(AL_API, void, alBufferStorage,SOFT, ALuint,buffer, ALenum,format, const ALvoid*,data, ALsizei,size, ALsizei,freq, ALbitfieldSOFT,flags)
DECL_FUNC(FORCE_ALIGN, void, alBufferDataStatic, ALuint,buffer, ALenum,format, ALvoid*,data, ALsizei,size, ALsizei,freq)
DECL_FUNCEXT(AL_API, void, alBufferCallback,SOFT, ALuint,buffer, ALenum,format, ALsizei,freq, ALBUFFERCALLBACKTYPESOFT,callback, ALvoid*,userptr)
DECL_FUNCEXT(AL_API, void, alBufferSubData,SOFT, ALuint,buffer, ALenum,format, const ALvoid*,data, ALsizei,offset, ALsizei,length)

DECL_FUNCEXT(AL_API, void*, alMapBuffer,SOFT, ALuint,buffer, ALsizei,offset, ALsizei,length, ALbitfieldSOFT,access)
DECL_FUNCEXT(AL_API, void, alUnmapBuffer,SOFT, ALuint,buffer)
DECL_FUNCEXT(AL_API, void, alFlushMappedBuffer,SOFT, ALuint,buffer, ALsizei,offset, ALsizei,length)

DECL_FUNC(AL_API, void, alBufferf, ALuint,buffer, ALenum,param, ALfloat,value)
DECL_FUNC(AL_API, void, alBuffer3f, ALuint,buffer, ALenum,param, ALfloat,value1, ALfloat,value2, ALfloat,value3)
DECL_FUNC(AL_API, void, alBufferfv, ALuint,buffer, ALenum,param, const ALfloat*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alBufferfvz,SOFT, ALuint,buffer, ALenum,param, const ALfloat*,valptr, std::size_t,count)

DECL_FUNC(AL_API, void, alBufferi, ALuint,buffer, ALenum,param, ALint,value)
DECL_FUNC(AL_API, void, alBuffer3i, ALuint,buffer, ALenum,param, ALint,value1, ALint,value2, ALint,value3)
DECL_FUNC(AL_API, void, alBufferiv, ALuint,buffer, ALenum,param, const ALint*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alBufferivz,SOFT, ALuint,buffer, ALenum,param, const ALint*,valptr, std::size_t,count)

DECL_FUNC(AL_API, void, alGetBufferf, ALuint,buffer, ALenum,param, ALfloat*,value)
DECL_FUNC(AL_API, void, alGetBuffer3f, ALuint,buffer, ALenum,param, ALfloat*,value1, ALfloat*,value2, ALfloat*,value3)
DECL_FUNC(AL_API, void, alGetBufferfv, ALuint,buffer, ALenum,param, ALfloat*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetBufferfvz,SOFT, ALuint,buffer, ALenum,param, ALfloat*,valptr, std::size_t,count)

DECL_FUNC(AL_API, void, alGetBufferi, ALuint,buffer, ALenum,param, ALint*,value)
DECL_FUNC(AL_API, void, alGetBuffer3i, ALuint,buffer, ALenum,param, ALint*,value1, ALint*,value2, ALint*,value3)
DECL_FUNC(AL_API, void, alGetBufferiv, ALuint,buffer, ALenum,param, ALint*,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetBufferivz,SOFT, ALuint,buffer, ALenum,param, ALint*,valptr, std::size_t,count)

DECL_FUNCEXT(AL_API, void, alGetBufferPtr,SOFT, ALuint,buffer, ALenum,param, ALvoid**,value)
DECL_FUNCEXT(AL_API, void, alGetBuffer3Ptr,SOFT, ALuint,buffer, ALenum,param, ALvoid**,value1, ALvoid**,value2, ALvoid**,value3)
DECL_FUNCEXT(AL_API, void, alGetBufferPtrv,SOFT, ALuint,buffer, ALenum,param, ALvoid**,values)
DECL_FUNCEXT(FORCE_ALIGN, void, alGetBufferPtrvz,SOFT, ALuint,buffer, ALenum,param, ALvoid**,valptr, std::size_t,count)

#if ALSOFT_EAX
DECL_FUNC(FORCE_ALIGN, ALboolean, EAXSetBufferMode, ALsizei,n, const ALuint*,buffers, ALint,value)
DECL_FUNC(FORCE_ALIGN, ALenum, EAXGetBufferMode, ALuint,buffer, ALint*,pReserved)
#endif // ALSOFT_EAX


AL_API void AL_APIENTRY alBufferSamplesSOFT(ALuint /*buffer*/, ALuint /*samplerate*/,
    ALenum /*internalformat*/, ALsizei /*samples*/, ALenum /*channels*/, ALenum /*type*/,
    const ALvoid* /*data*/) noexcept
{
    const auto context = GetContextRef();
    if(!context) [[unlikely]] return;

    context->setError(AL_INVALID_OPERATION, "alBufferSamplesSOFT not supported");
}

AL_API void AL_APIENTRY alBufferSubSamplesSOFT(ALuint /*buffer*/, ALsizei /*offset*/,
    ALsizei /*samples*/, ALenum /*channels*/, ALenum /*type*/, const ALvoid* /*data*/) noexcept
{
    const auto context = GetContextRef();
    if(!context) [[unlikely]] return;

    context->setError(AL_INVALID_OPERATION, "alBufferSubSamplesSOFT not supported");
}

AL_API void AL_APIENTRY alGetBufferSamplesSOFT(ALuint /*buffer*/, ALsizei /*offset*/,
    ALsizei /*samples*/, ALenum /*channels*/, ALenum /*type*/, ALvoid* /*data*/) noexcept
{
    const auto context = GetContextRef();
    if(!context) [[unlikely]] return;

    context->setError(AL_INVALID_OPERATION, "alGetBufferSamplesSOFT not supported");
}

AL_API auto AL_APIENTRY alIsBufferFormatSupportedSOFT(ALenum /*format*/) noexcept -> ALboolean
{
    const auto context = GetContextRef();
    if(!context) [[unlikely]] return AL_FALSE;

    context->setError(AL_INVALID_OPERATION, "alIsBufferFormatSupportedSOFT not supported");
    return AL_FALSE;
}


void al::Buffer::SetName(al::Context& context, ALuint const id, std::string_view const name)
{
    auto& device = *context.mALDevice;
    auto const buflock = std::lock_guard{device.BufferLock};

    std::ignore = LookupBuffer(context, id);
    device.mBufferNames.insert_or_assign(id, name);
}


BufferSubList::~BufferSubList()
{
    if(!mBuffers)
        return;

    auto usemask = ~mFreeMask;
    while(usemask != 0)
    {
        auto const idx = std::countr_zero(usemask);
        std::destroy_at(std::to_address(mBuffers->begin() + idx));
        usemask &= ~(std::uint64_t{1} << as_unsigned(idx));
    }
    mFreeMask = ~usemask;
    SubListAllocator{}.deallocate(mBuffers, 1);
    mBuffers = nullptr;
}
