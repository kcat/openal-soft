
#include "config.h"

#if HAVE_CXXMODULES
import common.std;

import core.devformat;

#else

#include <string_view>

#include "core/devformat.hpp"
#endif

namespace {
using namespace std::string_view_literals;
} // namespace

auto BytesFromDevFmt(DevFmtType const type) noexcept -> unsigned
{
    switch(type)
    {
    case DevFmtType::Byte: return sizeof(std::int8_t);
    case DevFmtType::UByte: return sizeof(std::uint8_t);
    case DevFmtType::Short: return sizeof(std::int16_t);
    case DevFmtType::UShort: return sizeof(std::uint16_t);
    case DevFmtType::Int: return sizeof(std::int32_t);
    case DevFmtType::UInt: return sizeof(std::uint32_t);
    case DevFmtType::Float: return sizeof(float);
    }
    return 0;
}
auto ChannelsFromDevFmt(DevFmtChannels const chans, unsigned const ambiorder) noexcept -> unsigned
{
    switch(chans)
    {
    case DevFmtChannels::Mono: return 1;
    case DevFmtChannels::Stereo: return 2;
    case DevFmtChannels::Quad: return 4;
    case DevFmtChannels::X51: return 6;
    case DevFmtChannels::X61: return 7;
    case DevFmtChannels::X71: return 8;
    case DevFmtChannels::X714: return 12;
    case DevFmtChannels::X7144: return 16;
    case DevFmtChannels::X3D71: return 8;
    case DevFmtChannels::Ambi3D: return (ambiorder+1) * (ambiorder+1);
    }
    return 0;
}

auto DevFmtTypeString(DevFmtType const type) noexcept -> std::string_view
{
    switch(type)
    {
    case DevFmtType::Byte: return "Int8"sv;
    case DevFmtType::UByte: return "UInt8"sv;
    case DevFmtType::Short: return "Int16"sv;
    case DevFmtType::UShort: return "UInt16"sv;
    case DevFmtType::Int: return "Int32"sv;
    case DevFmtType::UInt: return "UInt32"sv;
    case DevFmtType::Float: return "Float32"sv;
    }
    return "(unknown type)"sv;
}
auto DevFmtChannelsString(DevFmtChannels const chans) noexcept -> std::string_view
{
    switch(chans)
    {
    case DevFmtChannels::Mono: return "Mono"sv;
    case DevFmtChannels::Stereo: return "Stereo"sv;
    case DevFmtChannels::Quad: return "Quadraphonic"sv;
    case DevFmtChannels::X51: return "5.1 Surround"sv;
    case DevFmtChannels::X61: return "6.1 Surround"sv;
    case DevFmtChannels::X71: return "7.1 Surround"sv;
    case DevFmtChannels::X714: return "7.1.4 Surround"sv;
    case DevFmtChannels::X7144: return "7.1.4.4 Surround"sv;
    case DevFmtChannels::X3D71: return "3D7.1 Surround"sv;
    case DevFmtChannels::Ambi3D: return "Ambisonic 3D"sv;
    }
    return "(unknown channels)"sv;
}
