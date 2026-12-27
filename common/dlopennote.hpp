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

#ifndef OAL_dynapi_dlopennote_hpp
#define OAL_dynapi_dlopennote_hpp

#include "config.h"

#if defined(__ELF__) && defined(HAVE_DLOPEN_NOTES)

/* Modified here to avoid unsafe C arrays and use proper C++ types. */
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <ranges>
#include <string_view>
#include <utility>

#include "opthelpers.hpp"

namespace NoteDlOpen {

inline constexpr auto Vendor = std::to_array("FDO");
inline constexpr auto Type = 0x407C0C0Au;

template<std::size_t json_len>
struct GNU_ALIGNED(4) Structure {
    std::uint32_t n_namesz{sizeof(name)};
    std::uint32_t n_descsz{sizeof(dlopen_json)};
    std::uint32_t n_type{Type};
    std::array<char, 4> name{Vendor};
    std::array<char, json_len> dlopen_json;

    explicit constexpr
    Structure(std::array<char, json_len> const &json) : dlopen_json{json} { }
};

template<std::size_t N>
Structure(std::array<char, N> const&) -> Structure<N>;

namespace detail {

    template<std::size_t N>
    struct fixed_string {
        std::array<char, N+1> data{};

        constexpr explicit /* NOLINTNEXTLINE(*-avoid-c-arrays) */
        fixed_string(char const (&data_)[N+1]) : data{std::to_array(data_)}
        { assert_check(data.back() == 0); }
        constexpr explicit
        fixed_string(std::array<char, N+1> const& data_) : data{data_}
        { assert_check(data.back() == 0); }

        [[nodiscard]] constexpr
        auto strview() const -> std::string_view { return {data.begin(), N}; }
    };

    template<std::size_t N> requires(N > 0)
    fixed_string(char const(&)[N]) -> fixed_string<N-1>; /* NOLINT(*-avoid-c-arrays) */
    template<std::size_t N> requires(N > 0)
    fixed_string(std::array<char, N> const&) -> fixed_string<N-1>;

} // namespace detail_

/* Concatenates a set of char arrays (excluding their final nul chars) into a
 * single nul-terminated char array.
 */
template<std::size_t ...Ns> [[nodiscard]] consteval
auto Concat(detail::fixed_string<Ns> const& ...args) noexcept
{
    constexpr auto tmplen = (1 + ... + Ns);
    auto arr = std::array<char, tmplen>{};
    auto oiter = arr.begin();
    auto do_concat = [&oiter](std::string_view const str)
    { oiter = std::ranges::copy(str, oiter).out; };
    (..., do_concat(args.strview()));
    return arr;
}

/* Combines a set of char arrays (excluding their final nul chars) into a
 * single nul-terminated char array, with each element quoted and separated by
 * commas. e.g. calling QuotedList("foo", "bar") will return an array
 * containing the string "[\"foo\",\"bar\"]".
 */
template<std::size_t N1, std::size_t ...Ns> [[nodiscard]] consteval
auto QuotedList(detail::fixed_string<N1> const& s1, detail::fixed_string<Ns> const& ...more)
    noexcept
{
    using namespace std::string_view_literals;
    constexpr auto tmplen = (N1 + ... + Ns) + 3*sizeof...(Ns) + 5;
    auto arr = std::array<char, tmplen>{};
    auto oiter = std::ranges::copy("[\""sv, arr.begin()).out;

    oiter = std::ranges::copy(s1.strview(), oiter).out;
    auto do_concat [[maybe_unused]] = [sep=R"(",")"sv, &oiter](std::string_view const str)
    { oiter = std::ranges::copy(std::array{sep, str} | std::views::join, oiter).out; };
    (..., do_concat(more.strview()));

    std::ranges::copy("\"]"sv, oiter);
    return detail::fixed_string{std::as_const(arr)};
}


template<typename FT, typename DT, typename PT, typename ...Args> [[nodiscard]] consteval
auto MakeNote(FT&& feature, DT&& description, PT&& priority, Args&& ...sonames) noexcept
{
    using detail::fixed_string;

    auto const json = Concat(
        fixed_string{R"([{"feature":")"}, fixed_string{std::forward<FT>(feature)},
        fixed_string{R"(","description":")"}, fixed_string{std::forward<DT>(description)},
        fixed_string{R"(","priority":")"}, fixed_string{std::forward<PT>(priority)},
        fixed_string{R"(","soname":)"}, QuotedList(fixed_string{std::forward<Args>(sonames)...}),
        fixed_string{"}]"});
    return Structure{json};
}

}

#endif

#include "dlopennote_macros.hpp"

#endif
