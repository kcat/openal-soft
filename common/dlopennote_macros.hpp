/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

#ifndef OAL_dynapi_dlopennote_macros_hpp
#define OAL_dynapi_dlopennote_macros_hpp

#include "config.h"

#define OAL_ELF_NOTE_DLOPEN_PRIORITY_REQUIRED    "required"
#define OAL_ELF_NOTE_DLOPEN_PRIORITY_RECOMMENDED "recommended"
#define OAL_ELF_NOTE_DLOPEN_PRIORITY_SUGGESTED   "suggested"

#if defined(__ELF__) && defined(HAVE_DLOPEN_NOTES)

/* Create "unique" variable name using __LINE__,
 * so creating elf notes on the same line is not supported
 * C++26 would allow using _ as an anonymous variable without needing to
 * generate a unique name, since it's not accessed after being defined.
 */
#define OAL_ELF_NOTE_JOIN2(A,B) A##B
#define OAL_ELF_NOTE_JOIN(A,B) OAL_ELF_NOTE_JOIN2(A,B)
#define OAL_ELF_NOTE_UNIQUE_NAME OAL_ELF_NOTE_JOIN(s_dlopen_note_, __LINE__)

#define OAL_ELF_NOTE_DLOPEN(...)                                              \
[[gnu::used, gnu::section(".note.dlopen")]] constexpr                         \
auto OAL_ELF_NOTE_UNIQUE_NAME = NoteDlOpen::MakeNote(__VA_ARGS__)

#else

#define OAL_ELF_NOTE_DLOPEN(...)

#endif

#endif
