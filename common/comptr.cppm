module;

#include "comptr.hpp"

export module comptr;

#ifdef _WIN32
export {
    using ::ComWrapper;
    using ::ComPtr;
}
#endif
