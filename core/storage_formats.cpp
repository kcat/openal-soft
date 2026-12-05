
#include "config.h"

#if HAVE_CXXMODULES
import common.std;

import core.storage_formats;

#else

#include <cstdint>
#include <string_view>

#include "core/storage_formats.hpp"
#endif

auto NameFromFormat(FmtType const type) noexcept -> std::string_view
{
    using namespace std::string_view_literals;
    switch(type)
    {
    case FmtType::UByte: return "UInt8"sv;
    case FmtType::Short: return "Int16"sv;
    case FmtType::Int: return "Int32"sv;
    case FmtType::Float: return "Float"sv;
    case FmtType::Double: return "Double"sv;
    case FmtType::Mulaw: return "muLaw"sv;
    case FmtType::Alaw: return "aLaw"sv;
    case FmtType::IMA4: return "IMA4 ADPCM"sv;
    case FmtType::MSADPCM: return "MS ADPCM"sv;
    }
    return "<internal error>"sv;
}

auto NameFromFormat(FmtChannels const channels) noexcept -> std::string_view
{
    using namespace std::string_view_literals;
    switch(channels)
    {
    case FmtChannels::Mono: return "Mono"sv;
    case FmtChannels::Stereo: return "Stereo"sv;
    case FmtChannels::Rear: return "Rear"sv;
    case FmtChannels::Quad: return "Quadraphonic"sv;
    case FmtChannels::X51: return "Surround 5.1"sv;
    case FmtChannels::X61: return "Surround 6.1"sv;
    case FmtChannels::X71: return "Surround 7.1"sv;
    case FmtChannels::BFormat2D: return "B-Format 2D"sv;
    case FmtChannels::BFormat3D: return "B-Format 3D"sv;
    case FmtChannels::UHJ2: return "UHJ2"sv;
    case FmtChannels::UHJ3: return "UHJ3"sv;
    case FmtChannels::UHJ4: return "UHJ4"sv;
    case FmtChannels::SuperStereo: return "Super Stereo"sv;
    }
    return "<internal error>"sv;
}

auto BytesFromFmt(FmtType const type) noexcept -> unsigned
{
    switch(type)
    {
    case FmtType::UByte: return sizeof(std::uint8_t);
    case FmtType::Short: return sizeof(std::int16_t);
    case FmtType::Int: return sizeof(std::int32_t);
    case FmtType::Float: return sizeof(float);
    case FmtType::Double: return sizeof(double);
    case FmtType::Mulaw: return sizeof(std::uint8_t);
    case FmtType::Alaw: return sizeof(std::uint8_t);
    case FmtType::IMA4: break;
    case FmtType::MSADPCM: break;
    }
    return 0;
}

auto ChannelsFromFmt(FmtChannels const chans, unsigned const ambiorder) noexcept -> unsigned
{
    switch(chans)
    {
    case FmtChannels::Mono: return 1;
    case FmtChannels::Stereo: return 2;
    case FmtChannels::Rear: return 2;
    case FmtChannels::Quad: return 4;
    case FmtChannels::X51: return 6;
    case FmtChannels::X61: return 7;
    case FmtChannels::X71: return 8;
    case FmtChannels::BFormat2D: return (ambiorder*2) + 1;
    case FmtChannels::BFormat3D: return (ambiorder+1) * (ambiorder+1);
    case FmtChannels::UHJ2: return 2;
    case FmtChannels::UHJ3: return 3;
    case FmtChannels::UHJ4: return 4;
    case FmtChannels::SuperStereo: return 2;
    }
    return 0;
}
