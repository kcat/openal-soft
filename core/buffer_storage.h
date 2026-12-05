#ifndef CORE_BUFFER_STORAGE_H
#define CORE_BUFFER_STORAGE_H

#include <cstdint>
#include <span>
#include <variant>

#include "core/fmt_traits.hpp"
#include "core/storage_formats.hpp"
#include "opthelper_macros.hpp"


[[nodiscard]] constexpr auto IsBFormat(FmtChannels const chans) noexcept -> bool
{ return chans == FmtChannels::BFormat2D || chans == FmtChannels::BFormat3D; }

/* Super Stereo is considered part of the UHJ family here, since it goes
 * through similar processing as UHJ, both result in a B-Format signal, and
 * needs the same consideration as BHJ (three channel result with only two
 * channel input).
 */
[[nodiscard]] constexpr auto IsUHJ(FmtChannels const chans) noexcept -> bool
{
    return chans == FmtChannels::UHJ2 || chans == FmtChannels::UHJ3 || chans == FmtChannels::UHJ4
        || chans == FmtChannels::SuperStereo;
}

/** Ambisonic formats are either B-Format or UHJ formats. */
[[nodiscard]] constexpr auto IsAmbisonic(FmtChannels const chans) noexcept -> bool
{ return IsBFormat(chans) || IsUHJ(chans); }

[[nodiscard]] constexpr auto Is2DAmbisonic(FmtChannels const chans) noexcept -> bool
{
    return chans == FmtChannels::BFormat2D || chans == FmtChannels::UHJ2
        || chans == FmtChannels::UHJ3 || chans == FmtChannels::SuperStereo;
}


using CallbackType = auto(*)(void*, void*, int) noexcept NONBLOCKING -> int;

using SampleVariant = std::variant<std::span<std::uint8_t>,
    std::span<std::int16_t>,
    std::span<std::int32_t>,
    std::span<float>,
    std::span<double>,
    std::span<MulawSample>,
    std::span<AlawSample>,
    std::span<IMA4Data>,
    std::span<MSADPCMData>>;

struct BufferStorage {
    CallbackType mCallback{nullptr};
    void *mUserData{nullptr};

    SampleVariant mData;

    unsigned mSampleRate{0u};
    FmtChannels mChannels{FmtChannels::Mono};
    FmtType mType{FmtType::Short};
    unsigned mSampleLen{0u};
    unsigned mBlockAlign{0u};

    AmbiLayout mAmbiLayout{AmbiLayout::FuMa};
    AmbiScaling mAmbiScaling{AmbiScaling::FuMa};
    unsigned mAmbiOrder{0u};

    [[nodiscard]] auto bytesFromFmt() const noexcept -> unsigned { return BytesFromFmt(mType); }
    [[nodiscard]] auto channelsFromFmt() const noexcept -> unsigned
    { return ChannelsFromFmt(mChannels, mAmbiOrder); }
    [[nodiscard]] auto frameSizeFromFmt() const noexcept -> unsigned
    { return channelsFromFmt() * bytesFromFmt(); }

    [[nodiscard]] auto blockSizeFromFmt() const noexcept -> unsigned
    {
        if(mType == FmtType::IMA4) return ((mBlockAlign-1)/2 + 4) * channelsFromFmt();
        if(mType == FmtType::MSADPCM) return ((mBlockAlign-2)/2 + 7) * channelsFromFmt();
        return frameSizeFromFmt();
    }

    [[nodiscard]] auto isBFormat() const noexcept -> bool { return IsBFormat(mChannels); }
};

#endif /* CORE_BUFFER_STORAGE_H */
