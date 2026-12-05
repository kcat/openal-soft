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

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>

#include "althrd_setname.h"

#include <sys/soundcard.h>

/*
 * The OSS documentation talks about SOUND_MIXER_READ, but the header
 * only contains MIXER_READ. Play safe. Same for WRITE.
 */
#ifndef SOUND_MIXER_READ
#define SOUND_MIXER_READ MIXER_READ
#endif
#ifndef SOUND_MIXER_WRITE
#define SOUND_MIXER_WRITE MIXER_WRITE
#endif

#if (defined(SOUND_VERSION) && (SOUND_VERSION < 0x040000)) || !defined(SNDCTL_AUDIOINFO)
#define ALC_OSS_COMPAT
#endif

/*
 * FreeBSD strongly discourages the use of specific devices,
 * such as those returned in oss_audioinfo.devnode
 */
#ifdef __FreeBSD__
#define ALC_OSS_DEVNODE_TRUC
#endif

#if HAVE_CXXMODULES
import common.std;

import alc.alconfig;
import alc.events;
import backends.base;
import backends.exception;
import core.devformat;
import core.device;
import core.helpers;
import core.logging;
import format;
import gsl;
import numeric;
import ringbuffer;

#else

#include <algorithm>
#include <atomic>
#include <bit>
#include <exception>
#include <functional>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "alc/alconfig.hpp"
#include "alc/backends/base.hpp"
#include "alc/backends/exception.hpp"
#include "alc/events.hpp"
#include "alformat.hpp"
#include "core/devformat.hpp"
#include "core/device.h"
#include "core/helpers.hpp"
#include "core/logging.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "ringbuffer.hpp"
#endif

namespace {

using namespace std::string_literals;
using namespace std::string_view_literals;

[[nodiscard]] constexpr auto GetDefaultName() noexcept { return "OSS Default"sv; }

auto DefaultPlayback = "/dev/dsp"s; /* NOLINT(cert-err58-cpp) */
auto DefaultCapture = "/dev/dsp"s; /* NOLINT(cert-err58-cpp) */

struct DevMap {
    std::string name;
    std::string device_name;
};

std::vector<DevMap> PlaybackDevices;
std::vector<DevMap> CaptureDevices;

class FileHandle {
    int mFd{-1};

public:
    FileHandle() = default;
    FileHandle(const FileHandle&) = delete;
    FileHandle(FileHandle&& rhs) noexcept : mFd{std::exchange(rhs.mFd, -1)} { }
    ~FileHandle() { if(mFd != -1) ::close(mFd); }

    auto operator=(const FileHandle&) -> FileHandle& = delete;
    auto operator=(FileHandle&& rhs) noexcept -> FileHandle&
    {
        close();
        mFd = std::exchange(rhs.mFd, -1);
        return *this;
    }

    template<typename ...Args>
    [[nodiscard]] auto open(gsl::czstring const fname, Args&& ...args) -> bool
    {
        close();
        /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg) */
        mFd = ::open(fname, std::forward<Args>(args)...);
        return mFd != -1;
    }
    void close()
    {
        if(mFd != -1)
            ::close(mFd);
        mFd = -1;
    }

    template<typename ...Args>
    [[nodiscard]] auto ioctl(Args&& ...args) const
    {
        /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg) */
        return ::ioctl(mFd, std::forward<Args>(args)...);
    }

    [[nodiscard]] auto read(std::span<std::byte> const bytes) const
    { return ::read(mFd, bytes.data(), bytes.size()); }

    [[nodiscard]] auto write(std::span<std::byte const> const bytes) const
    { return ::write(mFd, bytes.data(), bytes.size()); }

    [[nodiscard]] auto get() const noexcept -> int { return mFd; }
};


#ifdef ALC_OSS_COMPAT

#define DSP_CAP_OUTPUT 0x00020000
#define DSP_CAP_INPUT 0x00010000
void ALCossListPopulate(std::vector<DevMap> &devlist, int type)
{
    devlist.emplace_back(std::string{GetDefaultName()},
        (type==DSP_CAP_INPUT) ? DefaultCapture : DefaultPlayback);
}

#else

[[nodiscard]] constexpr
auto get_strview(std::ranges::contiguous_range auto&& str) noexcept -> std::string_view
{ return {std::ranges::begin(str), std::ranges::find(str, '\0')}; }

void ALCossListAppend(std::vector<DevMap> &list, std::string_view handle, std::string_view path)
{
#ifdef ALC_OSS_DEVNODE_TRUC
    for(auto pos = path.find('.'); pos < path.size(); pos = path.find('.', pos+1))
    {
        if(auto const endlen = path.size() - pos; handle.size() >= endlen)
        {
            if(handle.ends_with(path.substr(pos)))
                handle = handle.substr(0, handle.size() - endlen);
            path = path.substr(0, pos);
            break;
        }
    }
#endif
    if(path.empty())
        return;

    if(std::ranges::find(list, path, &DevMap::device_name) != list.end())
        return;

    if(handle.empty())
        handle = path;

    auto count = 1;
    auto newname = std::string{handle};
    while(std::ranges::find(list, newname, &DevMap::name) != list.end())
        newname = al::format("{} #{}", handle, ++count);

    const auto &entry = list.emplace_back(std::move(newname), std::string{path});
    TRACE(R"(Got device "{}", "{}")", entry.name, entry.device_name);
}

void ALCossListPopulate(std::vector<DevMap> &devlist, int const type_flag)
{
    /* Make sure to move the default device to the start of the devlist (or
     * adding the default if it doesn't exist) before returning.
     */
    auto _ = gsl::finally([&devlist, type_flag]
    {
        auto const &defdev = (type_flag == DSP_CAP_INPUT) ? DefaultCapture : DefaultPlayback;
        if(auto const iter = std::ranges::find(devlist, defdev, &DevMap::device_name);
            iter != devlist.end())
            std::ranges::rotate(devlist.begin(), iter, iter+1);
        else
            devlist.insert(devlist.begin(), DevMap{std::string{GetDefaultName()}, defdev});
        devlist.shrink_to_fit();
    });

    auto si = oss_sysinfo{};
    auto file = FileHandle{};
    if(!file.open("/dev/mixer", O_RDONLY))
    {
        TRACE("Could not open /dev/mixer: {}", std::generic_category().message(errno));
        return;
    }

    if(file.ioctl(SNDCTL_SYSINFO, &si) == -1)
    {
        TRACE("SNDCTL_SYSINFO failed: {}", std::generic_category().message(errno));
        return;
    }

    for(auto const i : std::views::iota(0, si.numaudios))
    {
        auto ai = oss_audioinfo{};
        ai.dev = i;
        if(file.ioctl(SNDCTL_AUDIOINFO, &ai) == -1)
        {
            ERR("SNDCTL_AUDIOINFO ({}) failed: {}", i, std::generic_category().message(errno));
            continue;
        }
        if(!(ai.caps&type_flag) || ai.devnode[0] == '\0')
            continue;

        auto const handle = (ai.handle[0] != '\0') ? get_strview(ai.handle) : get_strview(ai.name);
        ALCossListAppend(devlist, handle, get_strview(ai.devnode));
    }
}

#endif

[[nodiscard]] constexpr auto log2i(unsigned const x) -> unsigned
{
    if(x > 0)
        return as_unsigned(std::bit_width(x) - 1);
    return 0u;
}


struct OSSPlayback final : BackendBase {
    using BackendBase::BackendBase;
    ~OSSPlayback() override;

    void mixerProc();

    void open(std::string_view name) override;
    auto reset() -> bool override;
    void start() override;
    void stop() override;

    FileHandle mFd;

    std::vector<std::byte> mMixData;

    std::atomic<bool> mKillNow{true};
    std::thread mThread;
};

OSSPlayback::~OSSPlayback() = default;


void OSSPlayback::mixerProc()
{
    SetRTPriority();
    althrd_setname(GetMixerThreadName());

    const auto frame_step = std::size_t{mDevice.channelsFromFmt()};
    const auto frame_size = std::size_t{mDevice.frameSizeFromFmt()};

    while(!mKillNow.load(std::memory_order_acquire)
        && mDevice.Connected.load(std::memory_order_acquire))
    {
        auto pollitem = pollfd{};
        pollitem.fd = mFd.get();
        pollitem.events = POLLOUT;

        if(const auto pret = poll(&pollitem, 1, 1000); pret < 0)
        {
            if(errno == EINTR || errno == EAGAIN)
                continue;
            const auto errstr = std::generic_category().message(errno);
            ERR("poll failed: {}", errstr);
            mDevice.handleDisconnect("Failed waiting for playback buffer: {}", errstr);
            break;
        }
        else if(pret == 0) /* NOLINT(*-else-after-return) 'pret' is local to the if/else blocks */
        {
            WARN("poll timeout");
            continue;
        }

        auto write_buf = std::span{mMixData};
        mDevice.renderSamples(write_buf.data(),
            gsl::narrow_cast<unsigned>(write_buf.size()/frame_size), frame_step);
        while(!write_buf.empty() && !mKillNow.load(std::memory_order_acquire))
        {
            const auto wrote = mFd.write(write_buf);
            if(wrote < 0)
            {
                if(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                    continue;
                const auto errstr = std::generic_category().message(errno);
                ERR("write failed: {}", errstr);
                mDevice.handleDisconnect("Failed writing playback samples: {}", errstr);
                break;
            }

            write_buf = write_buf.subspan(gsl::narrow_cast<std::size_t>(wrote));
        }
    }
}


void OSSPlayback::open(std::string_view name)
{
    const auto *devname = DefaultPlayback.c_str();
    if(name.empty())
        name = GetDefaultName();
    else
    {
        if(PlaybackDevices.empty())
            ALCossListPopulate(PlaybackDevices, DSP_CAP_OUTPUT);

        const auto iter = std::ranges::find(PlaybackDevices, name, &DevMap::name);
        if(iter == PlaybackDevices.end())
            throw al::backend_exception{al::backend_error::NoDevice,
                "Device name \"{}\" not found", name};
        devname = iter->device_name.c_str();
    }

    if(not mFd.open(devname, O_WRONLY))
        throw al::backend_exception{al::backend_error::NoDevice, "Could not open {}: {}", devname,
            std::generic_category().message(errno)};

    mDeviceName = name;
}

auto OSSPlayback::reset() -> bool
{
    auto ossFormat = int{};
    switch(mDevice.FmtType)
    {
    case DevFmtType::Byte:
        ossFormat = AFMT_S8;
        break;
    case DevFmtType::UByte:
        ossFormat = AFMT_U8;
        break;
    case DevFmtType::UShort:
    case DevFmtType::Int:
    case DevFmtType::UInt:
    case DevFmtType::Float:
        mDevice.FmtType = DevFmtType::Short;
        [[fallthrough]];
    case DevFmtType::Short:
        ossFormat = AFMT_S16_NE;
        break;
    }

    auto numChannels = mDevice.channelsFromFmt();
    auto ossSpeed = mDevice.mSampleRate;
    auto frameSize = numChannels * mDevice.bytesFromFmt();
    /* Number of periods in the upper 16 bits. */
    auto numFragmentsLogSize = ((mDevice.mBufferSize + mDevice.mUpdateSize/2)
        / mDevice.mUpdateSize) << 16u;
    /* According to the OSS spec, 16 bytes is the minimum period size. */
    numFragmentsLogSize |= std::max(log2i(mDevice.mUpdateSize * frameSize), 4u);

    auto info = audio_buf_info{};
#define CHECKERR(func) if((func) < 0)                                         \
    throw al::backend_exception{al::backend_error::DeviceError, #func " failed: {}", \
        std::generic_category().message(errno)};
    /* Don't fail if SETFRAGMENT fails. We can handle just about anything
     * that's reported back via GETOSPACE.
     */
    std::ignore = mFd.ioctl(SNDCTL_DSP_SETFRAGMENT, &numFragmentsLogSize);
    CHECKERR(mFd.ioctl(SNDCTL_DSP_SETFMT, &ossFormat));
    CHECKERR(mFd.ioctl(SNDCTL_DSP_CHANNELS, &numChannels));
    CHECKERR(mFd.ioctl(SNDCTL_DSP_SPEED, &ossSpeed));
    CHECKERR(mFd.ioctl(SNDCTL_DSP_GETOSPACE, &info));
#undef CHECKERR

    if(mDevice.channelsFromFmt() != numChannels)
    {
        ERR("Failed to set {}, got {} channels instead", DevFmtChannelsString(mDevice.FmtChans),
            numChannels);
        return false;
    }

    if(!((ossFormat == AFMT_S8 && mDevice.FmtType == DevFmtType::Byte)
        || (ossFormat == AFMT_U8 && mDevice.FmtType == DevFmtType::UByte)
        || (ossFormat == AFMT_S16_NE && mDevice.FmtType == DevFmtType::Short)))
    {
        ERR("Failed to set {} samples, got OSS format {:#x}", DevFmtTypeString(mDevice.FmtType),
            as_unsigned(ossFormat));
        return false;
    }

    mDevice.mSampleRate = ossSpeed;
    mDevice.mUpdateSize = gsl::narrow_cast<unsigned>(info.fragsize) / frameSize;
    mDevice.mBufferSize = gsl::narrow_cast<unsigned>(info.fragments) * mDevice.mUpdateSize;

    setDefaultChannelOrder();

    mMixData.resize(std::size_t{mDevice.mUpdateSize} * mDevice.frameSizeFromFmt());

    return true;
}

void OSSPlayback::start()
{
    try {
        mKillNow.store(false, std::memory_order_release);
        mThread = std::thread{&OSSPlayback::mixerProc, this};
    }
    catch(std::exception& e) {
        throw al::backend_exception{al::backend_error::DeviceError,
            "Failed to start mixing thread: {}", e.what()};
    }
}

void OSSPlayback::stop()
{
    if(mKillNow.exchange(true, std::memory_order_acq_rel) || !mThread.joinable())
        return;
    mThread.join();

    if(mFd.ioctl(SNDCTL_DSP_RESET) != 0)
        ERR("Error resetting device: {}", std::generic_category().message(errno));
}


struct OSSCapture final : BackendBase {
    using BackendBase::BackendBase;
    ~OSSCapture() override;

    void recordProc() const;

    void open(std::string_view name) override;
    void start() override;
    void stop() override;
    void captureSamples(std::span<std::byte> outbuffer) override;
    auto availableSamples() -> std::size_t override;

    FileHandle mFd;

    RingBufferPtr<std::byte> mRing;

    std::atomic<bool> mKillNow{true};
    std::thread mThread;
};

OSSCapture::~OSSCapture() = default;


void OSSCapture::recordProc() const
{
    SetRTPriority();
    althrd_setname(GetRecordThreadName());

    auto const frame_size = std::size_t{mDevice.frameSizeFromFmt()};
    while(!mKillNow.load(std::memory_order_acquire))
    {
        auto pollitem = pollfd{};
        pollitem.fd = mFd.get();
        pollitem.events = POLLIN;

        if(auto const pret = poll(&pollitem, 1, 1000); pret < 0)
        {
            if(errno == EINTR || errno == EAGAIN)
                continue;
            auto const errstr = std::generic_category().message(errno);
            ERR("poll failed: {}", errstr);
            mDevice.handleDisconnect("Failed to check capture samples: {}", errstr);
            break;
        }
        else if(pret == 0) /* NOLINT(*-else-after-return) 'pret' is local to the if/else blocks */
        {
            WARN("poll timeout");
            continue;
        }

        if(auto const vec = mRing->getWriteVector(); !vec[0].empty())
        {
            auto const amt = mFd.read(vec[0]);
            if(amt < 0)
            {
                auto const errstr = std::generic_category().message(errno);
                ERR("read failed: {}", errstr);
                mDevice.handleDisconnect("Failed reading capture samples: {}", errstr);
                break;
            }
            mRing->writeAdvance(gsl::narrow_cast<std::size_t>(amt) / frame_size);
        }
    }
}


void OSSCapture::open(std::string_view name)
{
    auto *devname = DefaultCapture.c_str();
    if(name.empty())
        name = GetDefaultName();
    else
    {
        if(CaptureDevices.empty())
            ALCossListPopulate(CaptureDevices, DSP_CAP_INPUT);

        auto const iter = std::ranges::find(CaptureDevices, name, &DevMap::name);
        if(iter == CaptureDevices.end())
            throw al::backend_exception{al::backend_error::NoDevice,
                "Device name \"{}\" not found", name};
        devname = iter->device_name.c_str();
    }

    if(not mFd.open(devname, O_RDONLY))
        throw al::backend_exception{al::backend_error::NoDevice, "Could not open {}: {}", devname,
            std::generic_category().message(errno)};

    auto ossFormat = int{};
    switch(mDevice.FmtType)
    {
    case DevFmtType::Byte:
        ossFormat = AFMT_S8;
        break;
    case DevFmtType::UByte:
        ossFormat = AFMT_U8;
        break;
    case DevFmtType::Short:
        ossFormat = AFMT_S16_NE;
        break;
    case DevFmtType::UShort:
    case DevFmtType::Int:
    case DevFmtType::UInt:
    case DevFmtType::Float:
        throw al::backend_exception{al::backend_error::DeviceError,
            "{} capture samples not supported", DevFmtTypeString(mDevice.FmtType)};
    }

    auto numChannels = mDevice.channelsFromFmt();
    auto frameSize = numChannels * mDevice.bytesFromFmt();
    auto ossSpeed = mDevice.mSampleRate;
    /* according to the OSS spec, 16 bytes are the minimum */
    constexpr auto periods = 4u;
    const auto log2FragmentSize = std::max(log2i(mDevice.mBufferSize * frameSize / periods), 4u);
    auto numFragmentsLogSize = (periods << 16) | log2FragmentSize;

    auto info = audio_buf_info{};
#define CHECKERR(func) if((func) < 0) {                                       \
    throw al::backend_exception{al::backend_error::DeviceError, #func " failed: {}", \
        std::generic_category().message(errno)};                              \
}
    CHECKERR(mFd.ioctl(SNDCTL_DSP_SETFRAGMENT, &numFragmentsLogSize));
    CHECKERR(mFd.ioctl(SNDCTL_DSP_SETFMT, &ossFormat));
    CHECKERR(mFd.ioctl(SNDCTL_DSP_CHANNELS, &numChannels));
    CHECKERR(mFd.ioctl(SNDCTL_DSP_SPEED, &ossSpeed));
    CHECKERR(mFd.ioctl(SNDCTL_DSP_GETISPACE, &info));
#undef CHECKERR

    if(mDevice.channelsFromFmt() != numChannels)
        throw al::backend_exception{al::backend_error::DeviceError,
            "Failed to set {}, got {} channels instead", DevFmtChannelsString(mDevice.FmtChans),
            numChannels};

    if(!((ossFormat == AFMT_S8 && mDevice.FmtType == DevFmtType::Byte)
        || (ossFormat == AFMT_U8 && mDevice.FmtType == DevFmtType::UByte)
        || (ossFormat == AFMT_S16_NE && mDevice.FmtType == DevFmtType::Short)))
        throw al::backend_exception{al::backend_error::DeviceError,
            "Failed to set {} samples, got OSS format {:#x}", DevFmtTypeString(mDevice.FmtType),
            as_unsigned(ossFormat)};

    mRing = RingBuffer<std::byte>::Create(mDevice.mBufferSize, frameSize, false);

    mDeviceName = name;
}

void OSSCapture::start()
{
    try {
        mKillNow.store(false, std::memory_order_release);
        mThread = std::thread{&OSSCapture::recordProc, this};
    }
    catch(std::exception& e) {
        throw al::backend_exception{al::backend_error::DeviceError,
            "Failed to start recording thread: {}", e.what()};
    }
}

void OSSCapture::stop()
{
    if(mKillNow.exchange(true, std::memory_order_acq_rel) || !mThread.joinable())
        return;
    mThread.join();

    if(mFd.ioctl(SNDCTL_DSP_RESET) != 0)
        ERR("Error resetting device: {}", std::generic_category().message(errno));
}

void OSSCapture::captureSamples(std::span<std::byte> outbuffer)
{ std::ignore = mRing->read(outbuffer); }

auto OSSCapture::availableSamples() -> std::size_t
{ return mRing->readSpace(); }

} // namespace

auto OSSBackendFactory::init() -> bool
{
    if(auto devopt = ConfigValueStr({}, "oss", "device"))
        DefaultPlayback = std::move(*devopt);
    if(auto capopt = ConfigValueStr({}, "oss", "capture"))
        DefaultCapture = std::move(*capopt);

    return true;
}

auto OSSBackendFactory::querySupport(BackendType const type) -> bool
{ return (type == BackendType::Playback || type == BackendType::Capture); }

auto OSSBackendFactory::queryEventSupport(alc::EventType const event, BackendType const type)
    -> alc::EventSupport
{ return BackendFactory::queryEventSupport(event, type); }

auto OSSBackendFactory::enumerate(BackendType const type) -> std::vector<std::string>
{
    auto outnames = std::vector<std::string>{};
    auto add_device = [&outnames](const DevMap &entry) -> void
    {
        if(struct stat buf{}; stat(entry.device_name.c_str(), &buf) == 0)
            outnames.emplace_back(entry.name);
    };

    switch(type)
    {
    case BackendType::Playback:
        PlaybackDevices.clear();
        ALCossListPopulate(PlaybackDevices, DSP_CAP_OUTPUT);
        outnames.reserve(PlaybackDevices.size());
        std::ranges::for_each(PlaybackDevices, add_device);
        break;

    case BackendType::Capture:
        CaptureDevices.clear();
        ALCossListPopulate(CaptureDevices, DSP_CAP_INPUT);
        outnames.reserve(CaptureDevices.size());
        std::ranges::for_each(CaptureDevices, add_device);
        break;
    }

    return outnames;
}

auto OSSBackendFactory::createBackend(DeviceBase &device, BackendType const type) -> BackendPtr
{
    if(type == BackendType::Playback)
        return BackendPtr{new OSSPlayback{device}};
    if(type == BackendType::Capture)
        return BackendPtr{new OSSCapture{device}};
    return nullptr;
}

auto OSSBackendFactory::getFactory() -> BackendFactory&
{
    static auto factory = OSSBackendFactory{};
    return factory;
}
