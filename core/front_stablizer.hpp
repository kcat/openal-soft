#ifndef CORE_FRONT_STABLIZER_HPP
#define CORE_FRONT_STABLIZER_HPP

#include <array>
#include <cstddef>
#include <memory>

#include "core/bufferline.h"
#include "core/filters/splitter.hpp"
#include "flexarray.hpp"


class FrontStablizer {
    explicit FrontStablizer(std::size_t const numchans) : ChannelFilters{numchans} { }

public:
    alignas(16) std::array<float, BufferLineSize> MidDirect{};
    alignas(16) std::array<float, BufferLineSize> Side{};
    alignas(16) std::array<float, BufferLineSize> Temp{};

    BandSplitter MidFilter;
    alignas(16) FloatBufferLine MidLF{};
    alignas(16) FloatBufferLine MidHF{};

    al::FlexArray<BandSplitter, 16> ChannelFilters;

    static auto Create(std::size_t const numchans) -> std::unique_ptr<FrontStablizer>
    { return std::unique_ptr<FrontStablizer>{new(FamCount{numchans}) FrontStablizer{numchans}}; }

    DEF_FAM_NEWDEL(FrontStablizer, ChannelFilters)
};

#endif /* CORE_FRONT_STABLIZER_HPP */
