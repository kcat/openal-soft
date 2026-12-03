module;

#include "core/storage_formats.hpp"

export module core.storage_formats;

export {
    using ::FmtType;
    using ::FmtChannels;

    using ::AmbiLayout;
    using ::AmbiScaling;

    using ::NameFromFormat;

    using ::BytesFromFmt;
    using ::ChannelsFromFmt;
    using ::FrameSizeFromFmt;
}
