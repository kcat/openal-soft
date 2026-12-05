#ifndef CORE_STORAGE_FORMATS_HPP
#define CORE_STORAGE_FORMATS_HPP

#include <cstdint>
#include <string_view>

/* Storable formats */
enum class FmtType : std::uint8_t {
    UByte,
    Short,
    Int,
    Float,
    Double,
    Mulaw,
    Alaw,
    IMA4,
    MSADPCM,
};
enum class FmtChannels : std::uint8_t {
    Mono,
    Stereo,
    Rear,
    Quad,
    X51, /* (WFX order) */
    X61, /* (WFX order) */
    X71, /* (WFX order) */
    BFormat2D,
    BFormat3D,
    UHJ2, /* 2-channel UHJ, aka "BHJ", stereo-compatible */
    UHJ3, /* 3-channel UHJ, aka "THJ" */
    UHJ4, /* 4-channel UHJ, aka "PHJ" */
    SuperStereo, /* Stereo processed with Super Stereo. */
};

enum class AmbiLayout : std::uint8_t {
    FuMa,
    ACN,
};
enum class AmbiScaling : std::uint8_t {
    FuMa,
    SN3D,
    N3D,
};

auto NameFromFormat(FmtType type) noexcept -> std::string_view;
auto NameFromFormat(FmtChannels channels) noexcept -> std::string_view;

[[nodiscard]]
auto BytesFromFmt(FmtType type) noexcept -> unsigned;
[[nodiscard]]
auto ChannelsFromFmt(FmtChannels chans, unsigned ambiorder) noexcept -> unsigned;
[[nodiscard]] inline
auto FrameSizeFromFmt(FmtChannels const chans, FmtType const type, unsigned const ambiorder)
    noexcept -> unsigned
{ return ChannelsFromFmt(chans, ambiorder) * BytesFromFmt(type); }

#endif /* CORE_STORAGE_FORMATS_HPP */
