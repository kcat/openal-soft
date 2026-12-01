
#include "verstr.h"

#include "version.h"

auto GetVersionString() -> char const*
{
    return ALSOFT_VERSION "-" ALSOFT_GIT_COMMIT_HASH " (" ALSOFT_GIT_BRANCH " branch).";
}
