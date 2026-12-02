module;

#include "dlopennote.hpp"

export module dlopennote;

#if defined(__ELF__) && defined(HAVE_DLOPEN_NOTES)
export namespace NoteDlOpen {
    using NoteDlOpen::MakeNote;
}
#endif
