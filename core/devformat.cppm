module;

#include "core/devformat.hpp"

export module core.devformat;

export {
    using ::ChannelLabel;
    using ::DevFmtType;
    using ::DevFmtChannels;
    using ::MaxOutputChannels;

    using ::BytesFromDevFmt;
    using ::ChannelsFromDevFmt;
    using ::FrameSizeFromDevFmt;

    using ::DevFmtTypeString;
    using ::DevFmtChannelsString;

    using ::DevAmbiLayout;
    using ::DevAmbiScaling;

    using ::DevFmtType_t;
}
