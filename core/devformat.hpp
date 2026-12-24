#ifndef CORE_DEVFORMAT_HPP
#define CORE_DEVFORMAT_HPP

#include <cstdint>
#include <stdexcept>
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
[[nodiscard]] consteval
auto ChannelLabelCount() -> std::uint8_t
{ return std::uint8_t{static_cast<std::uint8_t>(Channel::Aux15) + 1}; }

[[nodiscard]] constexpr
auto ChannelAuxIndex(unsigned const idx) -> Channel
{
    auto constexpr maxaux = unsigned{static_cast<std::uint8_t>(Channel::Aux15)
        - static_cast<std::uint8_t>(Channel::Aux0)};
    if(idx > maxaux)
        throw std::out_of_range{"Aux channel index out of range"};
    return static_cast<Channel>(static_cast<std::uint8_t>(Channel::Aux0) + idx);
}


/* Device formats */
enum class DevFmtType : std::uint8_t {
    Byte,
    UByte,
    Short,
    UShort,
    Int,
    UInt,
    Float,

    Default = Float
};
enum class DevFmtChannels : std::uint8_t {
    Mono,
    Stereo,
    Quad,
    X51,
    X61,
    X71,
    X714,
    X7144,
    X3D71,
    Ambi3D,

    Default = Stereo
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
    if constexpr(Type == DevFmtType::Byte) return std::int8_t{};
    else if constexpr(Type == DevFmtType::UByte) return std::uint8_t{};
    else if constexpr(Type == DevFmtType::Short) return std::int16_t{};
    else if constexpr(Type == DevFmtType::UShort) return std::uint16_t{};
    else if constexpr(Type == DevFmtType::Int) return std::int32_t{};
    else if constexpr(Type == DevFmtType::UInt) return std::uint32_t{};
    else if constexpr(Type == DevFmtType::Float) return float{};
    else static_assert(Type == DevFmtType::Float, "Unexpected DevFmtType");
}

}

/* DevFmtType trait, providing the sample type of a DevFmtType. */
template<DevFmtType T>
using DevFmtType_t = decltype(detail::detect_fmttype<T>());

#endif /* CORE_DEVFORMAT_HPP */
