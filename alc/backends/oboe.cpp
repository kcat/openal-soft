
#include "config.h"

#include "oboe/Oboe.h"

#if HAVE_CXXMODULES
import common.std;

import alc.events;
import alstring;
import backends.base;
import backends.exception;
import core.devformat;
import core.device;
import core.logging;
import gsl;
import numeric;
import ringbuffer;

#else

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "alc/backends/base.hpp"
#include "alc/backends/exception.hpp"
#include "alc/events.hpp"
#include "alstring.h"
#include "core/devformat.hpp"
#include "core/device.h"
#include "core/logging.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "ringbuffer.hpp"
#endif


namespace {

using namespace std::string_view_literals;

[[nodiscard]] constexpr auto GetDeviceName() noexcept { return "Oboe Default"sv; }


struct OboePlayback final : BackendBase, oboe::AudioStreamCallback {
    using BackendBase::BackendBase;
    ~OboePlayback() override;

    std::shared_ptr<oboe::AudioStream> mStream;

    auto onAudioReady(oboe::AudioStream *oboeStream, void *audioData, int32_t numFrames)
        -> oboe::DataCallbackResult override;

    void onErrorAfterClose(oboe::AudioStream* /* audioStream */, oboe::Result /* error */) override;

    void open(std::string_view name) override;
    auto reset() -> bool override;
    void start() override;
    void stop() override;
};


OboePlayback::~OboePlayback()
{
    if(mStream)
        mStream->close();
}


auto OboePlayback::onAudioReady(oboe::AudioStream *const oboeStream, void *const audioData,
    int32_t const numFrames) -> oboe::DataCallbackResult
{
    mDevice.renderSamples(audioData, gsl::narrow_cast<uint32_t>(numFrames),
        gsl::narrow_cast<uint32_t>(oboeStream->getChannelCount()));
    return oboe::DataCallbackResult::Continue;
}

void OboePlayback::onErrorAfterClose(oboe::AudioStream*, oboe::Result const error)
{
    if(error == oboe::Result::ErrorDisconnected)
        mDevice.handleDisconnect("Oboe AudioStream was disconnected: {}",
            oboe::convertToText(error));
    TRACE("Error was {}", oboe::convertToText(error));
}

void OboePlayback::open(std::string_view name)
{
    if(name.empty())
        name = GetDeviceName();
    else if(name != GetDeviceName())
        throw al::backend_exception{al::backend_error::NoDevice, "Device name \"{}\" not found",
            name};

    /* Open a basic output stream, just to ensure it can work. */
    auto stream = std::shared_ptr<oboe::AudioStream>{};
    const auto result = oboe::AudioStreamBuilder{}.setDirection(oboe::Direction::Output)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->openStream(stream);
    if(result != oboe::Result::OK)
        throw al::backend_exception{al::backend_error::DeviceError, "Failed to create stream: {}",
            oboe::convertToText(result)};

    stream->close();

    mDeviceName = name;
}

auto OboePlayback::reset() -> bool
{
    if(mStream)
    {
        mStream->close();
        mStream.reset();
    }

    auto builder = oboe::AudioStreamBuilder{};
    builder.setDirection(oboe::Direction::Output);
    builder.setPerformanceMode(oboe::PerformanceMode::LowLatency);
    builder.setUsage(oboe::Usage::Game);
    /* Don't let Oboe convert. We should be able to handle anything it gives
     * back.
     */
    builder.setSampleRateConversionQuality(oboe::SampleRateConversionQuality::None);
    builder.setChannelConversionAllowed(false);
    builder.setFormatConversionAllowed(false);
    builder.setCallback(this);

    if(mDevice.mFlags.test(DeviceFlag::FrequencyRequest))
    {
        builder.setSampleRateConversionQuality(oboe::SampleRateConversionQuality::High);
        builder.setSampleRate(gsl::narrow_cast<int32_t>(mDevice.mSampleRate));
    }
    if(mDevice.mFlags.test(DeviceFlag::ChannelsRequest))
    {
        /* Only use mono or stereo at user request. There's no telling what
         * other counts may be inferred as.
         */
        builder.setChannelCount((mDevice.FmtChans==DevFmtChannels::Mono) ? oboe::ChannelCount::Mono
            : (mDevice.FmtChans==DevFmtChannels::Stereo) ? oboe::ChannelCount::Stereo
            : oboe::ChannelCount::Unspecified);
    }
    if(mDevice.mFlags.test(DeviceFlag::SampleTypeRequest))
    {
        oboe::AudioFormat format{oboe::AudioFormat::Unspecified};
        switch(mDevice.FmtType)
        {
        case DevFmtType::Byte:
        case DevFmtType::UByte:
        case DevFmtType::Short:
        case DevFmtType::UShort:
            format = oboe::AudioFormat::I16;
            break;
        case DevFmtType::Int:
        case DevFmtType::UInt:
#if OBOE_VERSION_MAJOR > 1 || (OBOE_VERSION_MAJOR == 1 && OBOE_VERSION_MINOR >= 6)
            format = oboe::AudioFormat::I32;
            break;
#endif
        case DevFmtType::Float:
            format = oboe::AudioFormat::Float;
            break;
        }
        builder.setFormat(format);
    }

    auto result = builder.openStream(mStream);
    /* If the format failed, try asking for the defaults. */
    while(result == oboe::Result::ErrorInvalidFormat)
    {
        if(builder.getFormat() != oboe::AudioFormat::Unspecified)
            builder.setFormat(oboe::AudioFormat::Unspecified);
        else if(builder.getSampleRate() != oboe::kUnspecified)
            builder.setSampleRate(oboe::kUnspecified);
        else if(builder.getChannelCount() != oboe::ChannelCount::Unspecified)
            builder.setChannelCount(oboe::ChannelCount::Unspecified);
        else
            break;
        result = builder.openStream(mStream);
    }
    if(result != oboe::Result::OK)
        throw al::backend_exception{al::backend_error::DeviceError, "Failed to create stream: {}",
            oboe::convertToText(result)};
    mStream->setBufferSizeInFrames(std::min(gsl::narrow_cast<int32_t>(mDevice.mBufferSize),
        mStream->getBufferCapacityInFrames()));
    TRACE("Got stream with properties:\n{}", oboe::convertToText(mStream.get()));

    if(std::cmp_not_equal(mStream->getChannelCount(), mDevice.channelsFromFmt()))
    {
        if(mStream->getChannelCount() >= 2)
            mDevice.FmtChans = DevFmtChannels::Stereo;
        else if(mStream->getChannelCount() == 1)
            mDevice.FmtChans = DevFmtChannels::Mono;
        else
            throw al::backend_exception{al::backend_error::DeviceError,
                "Got unhandled channel count: {}", mStream->getChannelCount()};
    }
    setDefaultWFXChannelOrder();

    switch(mStream->getFormat())
    {
    case oboe::AudioFormat::I16:
        mDevice.FmtType = DevFmtType::Short;
        break;
    case oboe::AudioFormat::Float:
        mDevice.FmtType = DevFmtType::Float;
        break;
#if OBOE_VERSION_MAJOR > 1 || (OBOE_VERSION_MAJOR == 1 && OBOE_VERSION_MINOR >= 6)
    case oboe::AudioFormat::I32:
        mDevice.FmtType = DevFmtType::Int;
        break;
    case oboe::AudioFormat::I24:
#endif
#if OBOE_VERSION_MAJOR > 1 || (OBOE_VERSION_MAJOR == 1 && OBOE_VERSION_MINOR >= 8)
    case oboe::AudioFormat::IEC61937:
#endif
    case oboe::AudioFormat::Unspecified:
    case oboe::AudioFormat::Invalid:
        throw al::backend_exception{al::backend_error::DeviceError,
            "Got unhandled sample type: {}", oboe::convertToText(mStream->getFormat())};
    }
    mDevice.mSampleRate = gsl::narrow_cast<unsigned>(mStream->getSampleRate());

    /* Ensure the period size is no less than 10ms. It's possible for FramesPerCallback to be 0
     * indicating variable updates, but OpenAL should have a reasonable minimum update size set.
     * FramesPerBurst may not necessarily be correct, but hopefully it can act as a minimum
     * update size.
     */
    mDevice.mUpdateSize = std::max(mDevice.mSampleRate/100u,
        gsl::narrow_cast<unsigned>(mStream->getFramesPerBurst()));
    mDevice.mBufferSize = std::max(mDevice.mUpdateSize*2u,
        gsl::narrow_cast<unsigned>(mStream->getBufferSizeInFrames()));

    return true;
}

void OboePlayback::start()
{
    if(const auto result = mStream->start(); result != oboe::Result::OK)
        throw al::backend_exception{al::backend_error::DeviceError, "Failed to start stream: {}",
            oboe::convertToText(result)};
}

void OboePlayback::stop()
{
    if(const auto result = mStream->stop(); result != oboe::Result::OK)
        ERR("Failed to stop stream: {}", oboe::convertToText(result));
}


struct OboeCapture final : BackendBase, oboe::AudioStreamCallback {
    using BackendBase::BackendBase;
    ~OboeCapture() override;

    std::shared_ptr<oboe::AudioStream> mStream;

    RingBufferPtr<std::byte> mRing;

    auto onAudioReady(oboe::AudioStream *oboeStream, void *audioData, int32_t numFrames)
        -> oboe::DataCallbackResult override;

    void open(std::string_view name) override;
    void start() override;
    void stop() override;
    void captureSamples(std::span<std::byte> outbuffer) override;
    auto availableSamples() -> std::size_t override;
};

OboeCapture::~OboeCapture()
{
    if(mStream)
        mStream->close();
}


auto OboeCapture::onAudioReady(oboe::AudioStream*, void *const audioData, int32_t const numFrames)
    -> oboe::DataCallbackResult
{
    std::ignore = mRing->write(std::span{static_cast<const std::byte*>(audioData),
        gsl::narrow_cast<uint32_t>(numFrames)*mRing->getElemSize()});
    return oboe::DataCallbackResult::Continue;
}


void OboeCapture::open(std::string_view name)
{
    if(name.empty())
        name = GetDeviceName();
    else if(name != GetDeviceName())
        throw al::backend_exception{al::backend_error::NoDevice, "Device name \"{}\" not found",
            name};

    auto builder = oboe::AudioStreamBuilder{};
    builder.setDirection(oboe::Direction::Input)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::High)
        ->setChannelConversionAllowed(true)
        ->setFormatConversionAllowed(true)
        ->setSampleRate(gsl::narrow_cast<int32_t>(mDevice.mSampleRate))
        ->setCallback(this);
    /* Only use mono or stereo at user request. There's no telling what
     * other counts may be inferred as.
     */
    switch(mDevice.FmtChans)
    {
    case DevFmtChannels::Mono:
        builder.setChannelCount(oboe::ChannelCount::Mono);
        break;
    case DevFmtChannels::Stereo:
        builder.setChannelCount(oboe::ChannelCount::Stereo);
        break;
    case DevFmtChannels::Quad:
    case DevFmtChannels::X51:
    case DevFmtChannels::X61:
    case DevFmtChannels::X71:
    case DevFmtChannels::X714:
    case DevFmtChannels::X7144:
    case DevFmtChannels::X3D71:
    case DevFmtChannels::Ambi3D:
        throw al::backend_exception{al::backend_error::DeviceError, "{} capture not supported",
            DevFmtChannelsString(mDevice.FmtChans)};
    }

    /* FIXME: This really should support UByte, but Oboe doesn't. We'll need to
     * convert.
     */
    switch(mDevice.FmtType)
    {
    case DevFmtType::Short:
        builder.setFormat(oboe::AudioFormat::I16);
        break;
    case DevFmtType::Float:
        builder.setFormat(oboe::AudioFormat::Float);
        break;
    case DevFmtType::Int:
#if OBOE_VERSION_MAJOR > 1 || (OBOE_VERSION_MAJOR == 1 && OBOE_VERSION_MINOR >= 6)
        builder.setFormat(oboe::AudioFormat::I32);
        break;
#endif
    case DevFmtType::Byte:
    case DevFmtType::UByte:
    case DevFmtType::UShort:
    case DevFmtType::UInt:
        throw al::backend_exception{al::backend_error::DeviceError,
            "{} capture samples not supported", DevFmtTypeString(mDevice.FmtType)};
    }

    if(const auto result = builder.openStream(mStream); result != oboe::Result::OK)
        throw al::backend_exception{al::backend_error::DeviceError, "Failed to create stream: {}",
            oboe::convertToText(result)};

    TRACE("Got stream with properties:\n{}", oboe::convertToText(mStream.get()));

    /* Ensure a minimum ringbuffer size of 100ms. */
    mRing = RingBuffer<std::byte>::Create(
        std::max(mDevice.mBufferSize, mDevice.mSampleRate/10u),
        gsl::narrow_cast<unsigned>(mStream->getBytesPerFrame()), false);

    mDeviceName = name;
}

void OboeCapture::start()
{
    if(const auto result = mStream->start(); result != oboe::Result::OK)
        throw al::backend_exception{al::backend_error::DeviceError, "Failed to start stream: {}",
            oboe::convertToText(result)};
}

void OboeCapture::stop()
{
    if(const auto result = mStream->stop(); result != oboe::Result::OK)
        ERR("Failed to stop stream: {}", oboe::convertToText(result));
}

auto OboeCapture::availableSamples() -> std::size_t
{ return mRing->readSpace(); }

void OboeCapture::captureSamples(std::span<std::byte> const outbuffer)
{ std::ignore = mRing->read(outbuffer); }

} // namespace

auto OboeBackendFactory::init() -> bool { return true; }

auto OboeBackendFactory::querySupport(BackendType const type) -> bool
{ return type == BackendType::Playback || type == BackendType::Capture; }

auto OboeBackendFactory::queryEventSupport(alc::EventType const event, BackendType const type)
    -> alc::EventSupport
{ return BackendFactory::queryEventSupport(event, type); }

auto OboeBackendFactory::enumerate(BackendType const type) -> std::vector<std::string>
{
    switch(type)
    {
    case BackendType::Playback:
    case BackendType::Capture:
        return std::vector{std::string{GetDeviceName()}};
    }
    return {};
}

auto OboeBackendFactory::createBackend(DeviceBase &device, BackendType const type) -> BackendPtr
{
    if(type == BackendType::Playback)
        return BackendPtr{new OboePlayback{device}};
    if(type == BackendType::Capture)
        return BackendPtr{new OboeCapture{device}};
    return BackendPtr{};
}

auto OboeBackendFactory::getFactory() -> BackendFactory&
{
    static OboeBackendFactory factory{};
    return factory;
}
