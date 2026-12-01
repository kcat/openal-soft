module;

#include "al/eax/alapi.hpp"

export module eax.alapi;

export {
    using ::AL_EAX_RAM_SIZE;
    using ::AL_EAX_RAM_FREE;
    using ::AL_STORAGE_AUTOMATIC;
    using ::AL_STORAGE_HARDWARE;
    using ::AL_STORAGE_ACCESSIBLE;

    using ::EAXSetBufferMode;
    using ::EAXGetBufferMode;

    using ::EAXSet;
    using ::EAXGet;
}
