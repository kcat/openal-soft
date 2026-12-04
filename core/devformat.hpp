#ifndef CORE_DEVFORMAT_HPP
#define CORE_DEVFORMAT_HPP

#include <cstdint>
#include <string_view>


enum class Channel : std::uint8_t {
    FrontLeft = 0,
    FrontRight,
    FrontCenter,
    LFE,
    BackLeft,
    BackRight,
    BackCenter,
    SideLeft,
    SideRight,

    TopCenter,
    TopFrontLeft,
    TopFrontCenter,
    TopFrontRight,
    TopBackLeft,
    TopBackCenter,
    TopBackRight,

    BottomFrontLeft,
    BottomFrontRight,
    BottomBackLeft,
    BottomBackRight,

    Aux0,
    Aux1,
    Aux2,
    Aux3,
    Aux4,
    Aux5,
    Aux6,
    Aux7,
    Aux8,
    Aux9,
    Aux10,
    Aux11,
    Aux12,
    Aux13,
    Aux14,
    Aux15,

    Max = Aux15
};

/* Device formats */
enum DevFmtType : std::uint8_t {
    DevFmtByte,
    DevFmtUByte,
    DevFmtShort,
    DevFmtUShort,
    DevFmtInt,
    DevFmtUInt,
    DevFmtFloat,

    DevFmtTypeDefault = DevFmtFloat
};
enum DevFmtChannels : std::uint8_t {
    DevFmtMono,
    DevFmtStereo,
    DevFmtQuad,
    DevFmtX51,
    DevFmtX61,
    DevFmtX71,
    DevFmtX714,
    DevFmtX7144,
    DevFmtX3D71,
    DevFmtAmbi3D,

    DevFmtChannelsDefault = DevFmtStereo
};
inline constexpr auto MaxOutputChannels = 32u;


[[nodiscard]]
auto BytesFromDevFmt(DevFmtType type) noexcept -> unsigned;
[[nodiscard]]
auto ChannelsFromDevFmt(DevFmtChannels chans, unsigned ambiorder) noexcept -> unsigned;
[[nodiscard]] inline
auto FrameSizeFromDevFmt(DevFmtChannels const chans, DevFmtType const type,
    unsigned const ambiorder) noexcept -> unsigned
{ return ChannelsFromDevFmt(chans, ambiorder) * BytesFromDevFmt(type); }

[[nodiscard]]
auto DevFmtTypeString(DevFmtType type) noexcept -> std::string_view;
[[nodiscard]]
auto DevFmtChannelsString(DevFmtChannels chans) noexcept -> std::string_view;

enum class DevAmbiLayout : bool {
    FuMa,
    ACN,

    Default = ACN
};

enum class DevAmbiScaling : std::uint8_t {
    FuMa,
    SN3D,
    N3D,

    Default = SN3D
};


namespace detail {

template<DevFmtType Type> [[nodiscard]] consteval
auto detect_fmttype() noexcept
{
    if constexpr(Type == DevFmtByte) return std::int8_t{};
    else if constexpr(Type == DevFmtUByte) return std::uint8_t{};
    else if constexpr(Type == DevFmtShort) return std::int16_t{};
    else if constexpr(Type == DevFmtUShort) return std::uint16_t{};
    else if constexpr(Type == DevFmtInt) return std::int32_t{};
    else if constexpr(Type == DevFmtUInt) return std::uint32_t{};
    else if constexpr(Type == DevFmtFloat) return float{};
    else static_assert(Type == DevFmtFloat, "Unexpected DevFmtType");
}

}

/* DevFmtType trait, providing the sample type of a DevFmtType. */
template<DevFmtType T>
using DevFmtType_t = decltype(detail::detect_fmttype<T>());

#endif /* CORE_DEVFORMAT_HPP */
