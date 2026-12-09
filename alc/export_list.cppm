module;

#include "alc/export_list.hpp"

export module alc.export_list;

export {
    using ::FuncExport;
    using ::EnumExport;

    using ::alcFunctions;
    using ::alcEnumerations;
#if ALSOFT_EAX
    using ::eaxFunctions;
    using ::eaxEnumerations;
#endif
}
