module;

#include "alc/version_strings.hpp"

export module alc.version_strings;

export {
    using ::GetLibraryVersionString;
    using ::GetBuildVersionString;
    using ::GetBuildCommitHashString;
    using ::GetBuildBranchString;
}
