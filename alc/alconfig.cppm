module;

#include "alc/alconfig.hpp"

export module alc.alconfig;

export {
    using ::ReadALConfig;

    using ::GetConfigValueBool;

    using ::ConfigValueStr;
    using ::ConfigValueI32;
    using ::ConfigValueU32;
    using ::ConfigValueF32;
    using ::ConfigValueBool;
}
