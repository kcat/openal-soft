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

#include <cerrno>

#include "althrd_setname.h"

#if HAVE_CXXMODULES
import common.std;

import alc.alconfig;
import alc.events;
import alstring;
import backends.base;
import backends.exception;
import core.ambi_utils;
import core.devformat;
import core.device;
import core.logging;
import filesystem;
import gsl;
import zudl;

#else

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <ostream>
#include <span>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include "alc/alconfig.hpp"
#include "alc/backends/base.hpp"
#include "alc/backends/exception.hpp"
#include "alc/events.hpp"
#include "alstring.h"
#include "core/ambidefs.h"
#include "core/devformat.hpp"
#include "core/device.h"
#include "core/logging.h"
#include "filesystem.h"
#include "gsl/gsl"
#include "zudl.hpp"
#endif


namespace {

using namespace std::string_view_literals;
using std::chrono::seconds;
using std::chrono::milliseconds;
using std::chrono::nanoseconds;

[[nodiscard]] constexpr auto GetDeviceName() noexcept { return "Wave File Writer"sv; }

constexpr auto SUBTYPE_PCM = std::bit_cast<std::array<char,16>>(std::to_array<std::uint8_t>({
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa,
    0x00, 0x38, 0x9b, 0x71}));
constexpr auto SUBTYPE_FLOAT = std::bit_cast<std::array<char,16>>(std::to_array<std::uint8_t>({
    0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa,
    0x00, 0x38, 0x9b, 0x71}));

constexpr auto SUBTYPE_BFORMAT_PCM = std::bit_cast<std::array<char,16>>(
    std::to_array<std::uint8_t>({
        0x01, 0x00, 0x00, 0x00, 0x21, 0x07, 0xd3, 0x11, 0x86, 0x44, 0xc8, 0xc1,
        0xca, 0x00, 0x00, 0x00}));
constexpr auto SUBTYPE_BFORMAT_FLOAT = std::bit_cast<std::array<char,16>>(
    std::to_array<std::uint8_t>({
        0x03, 0x00, 0x00, 0x00, 0x21, 0x07, 0xd3, 0x11, 0x86, 0x44, 0xc8, 0xc1,
        0xca, 0x00, 0x00, 0x00}));

constexpr auto MonoChannels = 0x04u;
constexpr auto StereoChannels = 0x01u | 0x02u;
constexpr auto QuadChannels = 0x01u | 0x02u | 0x10u | 0x20u;
constexpr auto X51Channels = 0x01u | 0x02u | 0x04u | 0x08u | 0x200u | 0x400u;
constexpr auto X61Channels = 0x01u | 0x02u | 0x04u | 0x08u | 0x100u | 0x200u | 0x400u;
constexpr auto X71Channels = 0x01u | 0x02u | 0x04u | 0x08u | 0x010u | 0x020u | 0x200u | 0x400u;
constexpr auto X714Channels = 0x01u | 0x02u | 0x04u | 0x08u | 0x010u | 0x020u | 0x200u | 0x400u | 0x1000u | 0x4000u | 0x8000u | 0x20000u;


void fwrite16le(std::uint16_t const val, std::ostream &f)
{
    auto data = std::bit_cast<std::array<char,2>>(val);
    if constexpr(std::endian::native != std::endian::little)
        std::ranges::reverse(data);
    f.write(data.data(), std::ssize(data));
}

void fwrite32le(std::uint32_t const val, std::ostream &f)
{
    auto data = std::bit_cast<std::array<char,4>>(val);
    if constexpr(std::endian::native != std::endian::little)
        std::ranges::reverse(data);
    f.write(data.data(), std::ssize(data));
}

void fwrite16be(std::uint16_t const val, std::ostream &f)
{
    auto data = std::bit_cast<std::array<char,2>>(val);
    if constexpr(std::endian::native != std::endian::big)
        std::ranges::reverse(data);
    f.write(data.data(), std::ssize(data));
}

void fwrite32be(std::uint32_t const val, std::ostream &f)
{
    auto data = std::bit_cast<std::array<char,4>>(val);
    if constexpr(std::endian::native != std::endian::big)
        std::ranges::reverse(data);
    f.write(data.data(), std::ssize(data));
}

void fwrite64be(std::uint64_t const val, std::ostream &f)
{
    auto data = std::bit_cast<std::array<char,8>>(val);
    if constexpr(std::endian::native != std::endian::big)
        std::ranges::reverse(data);
    f.write(data.data(), std::ssize(data));
}


struct WaveBackend final : BackendBase {
    using BackendBase::BackendBase;
    ~WaveBackend() override;

    void mixerProc();

    void open(std::string_view name) override;
    bool reset() override;
    void start() override;
    void stop() override;

    fs::ofstream mFile;
    std::streamoff mDataStart{-1};

    std::vector<char> mBuffer;
    bool mCAFOutput{};

    std::atomic<bool> mKillNow{true};
    std::thread mThread;
};

WaveBackend::~WaveBackend() = default;

void WaveBackend::mixerProc()
{
    auto const restTime = milliseconds{mDevice.mUpdateSize*1000/mDevice.mSampleRate / 2};

    althrd_setname(GetMixerThreadName());

    auto const frameStep = std::size_t{mDevice.channelsFromFmt()};
    auto const frameSize = std::size_t{mDevice.frameSizeFromFmt()};

    auto done = std::int64_t{0};
    auto start = std::chrono::steady_clock::now();
    while(!mKillNow.load(std::memory_order_acquire)
        && mDevice.Connected.load(std::memory_order_acquire))
    {
        auto now = std::chrono::steady_clock::now();

        /* This converts from nanoseconds to nanosamples, then to samples. */
        auto const avail = std::int64_t{std::chrono::duration_cast<seconds>((now-start)
            * mDevice.mSampleRate).count()};
        if(avail-done < mDevice.mUpdateSize)
        {
            std::this_thread::sleep_for(restTime);
            continue;
        }
        while(avail-done >= mDevice.mUpdateSize)
        {
            mDevice.renderSamples(mBuffer.data(), mDevice.mUpdateSize, frameStep);
            done += mDevice.mUpdateSize;

            if constexpr(std::endian::native != std::endian::little)
            {
                if(!mCAFOutput)
                {
                    auto const bytesize = mDevice.bytesFromFmt();

                    if(bytesize == 2)
                    {
                        auto const len = mBuffer.size() & ~1_uz;
                        for(auto i=0_uz;i < len;i+=2)
                            std::swap(mBuffer[i], mBuffer[i+1]);
                    }
                    else if(bytesize == 4)
                    {
                        auto const len = mBuffer.size() & ~3_uz;
                        for(auto i=0_uz;i < len;i+=4)
                        {
                            std::swap(mBuffer[i  ], mBuffer[i+3]);
                            std::swap(mBuffer[i+1], mBuffer[i+2]);
                        }
                    }
                }
            }

            auto const buffer = std::span{mBuffer}.first(mDevice.mUpdateSize*frameSize);
            if(!mFile.write(buffer.data(), std::ssize(buffer)))
            {
                ERR("Error writing to file");
                mDevice.handleDisconnect("Failed to write playback samples");
                break;
            }
        }

        /* For every completed second, increment the start time and reduce the
         * samples done. This prevents the difference between the start time
         * and current time from growing too large, while maintaining the
         * correct number of samples to render.
         */
        if(done >= mDevice.mSampleRate)
        {
            auto const s = seconds{done / mDevice.mSampleRate};
            done %= mDevice.mSampleRate;
            start += s;
        }
    }
}

void WaveBackend::open(std::string_view name)
{
    auto fname = ConfigValueStr({}, "wave", "file");
    if(!fname) throw al::backend_exception{al::backend_error::NoDevice,
        "No wave output filename"};

    if(name.empty())
        name = GetDeviceName();
    else if(name != GetDeviceName())
        throw al::backend_exception{al::backend_error::NoDevice, "Device name \"{}\" not found",
            name};

    mFile.open(fs::path(al::char_as_u8(*fname)), std::ios_base::binary);
    if(!mFile.is_open())
        throw al::backend_exception{al::backend_error::DeviceError, "Could not open file '{}': {}",
            *fname, std::generic_category().message(errno)};

    mDeviceName = name;
}

auto WaveBackend::reset() -> bool
{
    mCAFOutput = false;
    if(const auto formatopt = ConfigValueStr({}, "wave"sv, "format"sv))
    {
        if(al::ci_equal(*formatopt, "caf"sv))
            mCAFOutput = true;
        else if(al::ci_nequal(*formatopt, "wav"sv))
            WARN("Unsupported wave file format: \"{}\"", *formatopt);
    }

    if(ConfigValueBool({}, "wave", "bformat").value_or(false))
    {
        mDevice.FmtChans = DevFmtChannels::Ambi3D;
        mDevice.mAmbiOrder = std::max(mDevice.mAmbiOrder, 1u);
    }

    switch(mDevice.FmtType)
    {
    case DevFmtType::Byte:
    case DevFmtType::UByte:
        if(!mCAFOutput)
            mDevice.FmtType = DevFmtType::UByte;
        else
            mDevice.FmtType = DevFmtType::Byte;
        break;
    case DevFmtType::UShort:
        mDevice.FmtType = DevFmtType::Short;
        break;
    case DevFmtType::UInt:
        mDevice.FmtType = DevFmtType::Int;
        break;
    case DevFmtType::Short:
    case DevFmtType::Int:
    case DevFmtType::Float:
        break;
    }
    auto chanmask = 0u;
    auto isbformat = false;
    switch(mDevice.FmtChans)
    {
    case DevFmtChannels::Mono:   chanmask = MonoChannels; break;
    case DevFmtChannels::Stereo: chanmask = StereoChannels; break;
    case DevFmtChannels::Quad:   chanmask = QuadChannels; break;
    case DevFmtChannels::X51: chanmask = X51Channels; break;
    case DevFmtChannels::X61: chanmask = X61Channels; break;
    case DevFmtChannels::X71: chanmask = X71Channels; break;
    case DevFmtChannels::X7144:
        mDevice.FmtChans = DevFmtChannels::X714;
        [[fallthrough]];
    case DevFmtChannels::X714:
        chanmask = X714Channels;
        break;
    /* NOTE: Same as 7.1. */
    case DevFmtChannels::X3D71:
        chanmask = X71Channels;
        break;
    case DevFmtChannels::Ambi3D:
        if(!mCAFOutput)
        {
            /* .amb output requires FuMa */
            mDevice.mAmbiOrder = std::min(mDevice.mAmbiOrder, 3u);
            mDevice.mAmbiLayout = DevAmbiLayout::FuMa;
            mDevice.mAmbiScale = DevAmbiScaling::FuMa;
        }
        else
        {
            /* .ambix output requires ACN+SN3D */
            mDevice.mAmbiOrder = std::min(mDevice.mAmbiOrder, unsigned{MaxAmbiOrder});
            mDevice.mAmbiLayout = DevAmbiLayout::ACN;
            mDevice.mAmbiScale = DevAmbiScaling::SN3D;
        }
        isbformat = true;
        break;
    }
    const auto bytes = mDevice.bytesFromFmt();
    const auto channels = mDevice.channelsFromFmt();

    mFile.seekp(0);
    mFile.clear();

    if(!mCAFOutput)
    {
        mFile.write("RIFF", 4);
        fwrite32le(0xFFFFFFFFu, mFile); // 'RIFF' header len; filled in at stop
        mFile.write("WAVE", 4);

        mFile.write("fmt ", 4);
        fwrite32le(40, mFile); // 'fmt ' header len; 40 bytes for EXTENSIBLE

        // 16-bit val, format type id (extensible: 0xFFFE)
        fwrite16le(0xFFFE, mFile);
        // 16-bit val, channel count
        fwrite16le(gsl::narrow<std::uint16_t>(channels), mFile);
        // 32-bit val, frequency
        fwrite32le(std::uint32_t{mDevice.mSampleRate}, mFile);
        // 32-bit val, bytes per second
        fwrite32le(std::uint32_t{mDevice.mSampleRate * channels * bytes}, mFile);
        // 16-bit val, frame size
        fwrite16le(gsl::narrow<std::uint16_t>(channels * bytes), mFile);
        // 16-bit val, bits per sample
        fwrite16le(gsl::narrow<std::uint16_t>(bytes * 8), mFile);
        // 16-bit val, extra byte count
        fwrite16le(22, mFile);
        // 16-bit val, valid bits per sample
        fwrite16le(gsl::narrow<std::uint16_t>(bytes * 8), mFile);
        // 32-bit val, channel mask
        fwrite32le(std::uint32_t{chanmask}, mFile);
        // 16 byte GUID, sub-type format
        mFile.write((mDevice.FmtType == DevFmtType::Float) ?
            (isbformat ? SUBTYPE_BFORMAT_FLOAT.data() : SUBTYPE_FLOAT.data()) :
            (isbformat ? SUBTYPE_BFORMAT_PCM.data() : SUBTYPE_PCM.data()), 16);

        mFile.write("data", 4);
        fwrite32le(~std::uint32_t{0}, mFile); // 'data' header len; filled in at stop

        mDataStart = mFile.tellp();
    }
    else
    {
        /* 32-bit uint, mFileType */
        mFile.write("caff", 4);
        /* 16-bit uint, mFileVersion */
        fwrite16be(1, mFile);
        /* 16-bit uint, mFileFlags */
        fwrite16be(0, mFile);

        /* Audio Description chunk */
        mFile.write("desc", 4);
        fwrite64be(32, mFile);
        /* 64-bit double, mSampleRate */
        fwrite64be(std::bit_cast<std::uint64_t>(gsl::narrow_cast<double>(mDevice.mSampleRate)),
            mFile);
        /* 32-bit uint, mFormatID */
        mFile.write("lpcm", 4);

        const auto flags = std::invoke([this]() -> std::uint32_t
        {
            switch(mDevice.FmtType)
            {
            case DevFmtType::Byte:
            case DevFmtType::UByte:
                break;
            case DevFmtType::Short:
            case DevFmtType::UShort:
            case DevFmtType::Int:
            case DevFmtType::UInt:
                if constexpr(std::endian::native == std::endian::little)
                    return 2; /* kCAFLinearPCMFormatFlagIsLittleEndian */
                else
                    break;
            case DevFmtType::Float:
                if constexpr(std::endian::native == std::endian::little)
                    return 3; /* kCAFLinearPCMFormatFlagIsFloat | kCAFLinearPCMFormatFlagIsLittleEndian */
                else
                    return 1; /* kCAFLinearPCMFormatFlagIsFloat */
            }
            return 0;
        });

        /* 32-bit uint, mFormatFlags */
        fwrite32be(flags, mFile);
        /* 32-bit uint, mBytesPerPacket */
        fwrite32be(std::uint32_t{bytes*channels}, mFile);
        /* 32-bit uint, mFramesPerPacket */
        fwrite32be(1, mFile);
        /* 32-bit uint, mChannelsPerFrame */
        fwrite32be(std::uint32_t{channels}, mFile);
        /* 32-bit uint, mBitsPerChannel */
        fwrite32be(std::uint32_t{bytes*8}, mFile);

        if(chanmask != 0)
        {
            /* Channel Layout chunk */
            mFile.write("chan", 4);
            fwrite64be(12, mFile);

            /* 32-bit uint, mChannelLayoutTag */
            fwrite32be(0x10000, mFile); /* kCAFChannelLayoutTag_UseChannelBitmap */
            /* 32-bit uint, mChannelBitmap */
            fwrite32be(std::uint32_t{chanmask}, mFile); /* Same as WFX, thankfully. */
            /* 32-bit uint, mNumberChannelDescriptions */
            fwrite32be(0, mFile);
        }

        /* Audio Data chunk */
        mFile.write("data", 4);
        fwrite64be(~std::uint64_t{0}, mFile); /* filled in at stop */

        mDataStart = mFile.tellp();
        /* 32-bit uint, mEditCount */
        fwrite32be(0, mFile);
    }

    if(!mFile)
    {
        ERR("Error writing header: {}", std::generic_category().message(errno));
        return false;
    }

    setDefaultWFXChannelOrder();

    mBuffer.resize(std::size_t{mDevice.frameSizeFromFmt()} * mDevice.mUpdateSize);

    return true;
}

void WaveBackend::start()
{
    try {
        mKillNow.store(false, std::memory_order_release);
        mThread = std::thread{&WaveBackend::mixerProc, this};
    }
    catch(std::exception& e) {
        throw al::backend_exception{al::backend_error::DeviceError,
            "Failed to start mixing thread: {}", e.what()};
    }
}

void WaveBackend::stop()
{
    if(mKillNow.exchange(true, std::memory_order_acq_rel) || !mThread.joinable())
        return;
    mThread.join();

    if(mDataStart > 0)
    {
        auto const size = std::streamoff{mFile.tellp()};
        if(size > mDataStart)
        {
            auto const dataLen = size - mDataStart;
            if(!mCAFOutput)
            {
                if(mFile.seekp(4)) // 'WAVE' header len
                    fwrite32le(gsl::narrow<std::uint32_t>(size-8), mFile);
                if(mFile.seekp(mDataStart-4)) // 'data' header len
                    fwrite32le(gsl::narrow<std::uint32_t>(dataLen), mFile);
            }
            else
            {
                if(mFile.seekp(mDataStart-8)) // 'data' header len
                    fwrite64be(gsl::narrow<std::uint64_t>(dataLen), mFile);
            }
            mFile.seekp(0, std::ios_base::end);
        }
    }
}

} // namespace


auto WaveBackendFactory::init() -> bool
{ return true; }

auto WaveBackendFactory::querySupport(BackendType const type) -> bool
{ return type == BackendType::Playback; }

auto WaveBackendFactory::queryEventSupport(alc::EventType const event, BackendType const type)
    -> alc::EventSupport
{ return BackendFactory::queryEventSupport(event, type); }

auto WaveBackendFactory::enumerate(BackendType const type) -> std::vector<std::string>
{
    switch(type)
    {
    case BackendType::Playback:
        return std::vector{std::string{GetDeviceName()}};
    case BackendType::Capture:
        break;
    }
    return {};
}

auto WaveBackendFactory::createBackend(DeviceBase &device, BackendType const type) -> BackendPtr
{
    if(type == BackendType::Playback)
        return BackendPtr{new WaveBackend{device}};
    return nullptr;
}

auto WaveBackendFactory::getFactory() -> BackendFactory&
{
    static WaveBackendFactory factory{};
    return factory;
}
