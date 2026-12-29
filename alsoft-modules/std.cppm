module;

#if !HAVE_IMPORT_STD
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <compare>
#include <complex>
#include <concepts>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <fstream>
#include <functional>
#include <future>
#include <ios>
#include <iostream>
#include <istream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <numbers>
#include <optional>
#include <ostream>
#include <ranges>
#include <ratio>
#include <source_location>
#include <span>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <typeinfo>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#endif

export module common.std;

#if HAVE_IMPORT_STD
export import std;

#else

/* NOLINTBEGIN(bugprone-std-namespace-modification, cert-dcl58-cpp) */
export namespace std {

    /* algorithm */
    using std::all_of;
    using std::any_of;
    using std::none_of;;
    using std::for_each;
    using std::for_each_n;
    using std::count;
    using std::count_if;
    using std::mismatch;
    using std::find;
    using std::find_if;
    using std::find_if_not;
    using std::find_end;
    using std::find_first_of;
    using std::adjacent_find;
    using std::search;
    using std::search_n;
    using std::copy;
    using std::copy_if;
    using std::copy_n;
    using std::copy_backward;
    using std::move;
    using std::move_backward;
    using std::fill;
    using std::fill_n;
    using std::transform;
    using std::generate;
    using std::generate_n;
    using std::remove;
    using std::remove_if;
    using std::remove_copy;
    using std::remove_copy_if;
    using std::replace;
    using std::replace_if;
    using std::replace_copy;
    using std::replace_copy_if;
    using std::swap_ranges;
    using std::iter_swap;
    using std::reverse;
    using std::reverse_copy;
    using std::rotate;
    using std::rotate_copy;
    using std::shift_left;
    using std::shift_right;
    using std::shuffle;
    using std::sample;
    using std::unique;
    using std::unique_copy;

    using std::is_partitioned;
    using std::partition;
    using std::partition_copy;
    using std::stable_partition;
    using std::partition_point;
    using std::is_sorted;
    using std::is_sorted_until;
    using std::sort;
    using std::partial_sort;
    using std::partial_sort_copy;
    using std::stable_sort;
    using std::nth_element;

    using std::lower_bound;
    using std::upper_bound;
    using std::binary_search;
    using std::equal_range;
    using std::merge;
    using std::inplace_merge;
    using std::includes;
    using std::set_difference;
    using std::set_intersection;
    using std::set_symmetric_difference;
    using std::set_union;

    using std::is_heap;
    using std::is_heap_until;
    using std::make_heap;
    using std::push_heap;
    using std::pop_heap;
    using std::sort_heap;

    using std::max;
    using std::max_element;
    using std::min;
    using std::min_element;
    using std::minmax;
    using std::minmax_element;
    using std::clamp;
    using std::equal;
    using std::lexicographical_compare;
    using std::lexicographical_compare_three_way;

    using std::is_permutation;
    using std::next_permutation;
    using std::prev_permutation;

    namespace ranges {
        using std::ranges::all_of;
        using std::ranges::any_of;
        using std::ranges::none_of;
        using std::ranges::for_each;
        using std::ranges::for_each_n;
        using std::ranges::count;
        using std::ranges::count_if;
        using std::ranges::mismatch;
        using std::ranges::find;
        using std::ranges::find_if;
        using std::ranges::find_if_not;
        using std::ranges::find_end;
        using std::ranges::find_first_of;
        using std::ranges::adjacent_find;
        using std::ranges::search;
        using std::ranges::search_n;

        using std::ranges::copy;
        using std::ranges::copy_if;
        using std::ranges::copy_n;
        using std::ranges::copy_backward;
        using std::ranges::move;
        using std::ranges::move_backward;
        using std::ranges::fill;
        using std::ranges::fill_n;
        using std::ranges::transform;
        using std::ranges::generate;
        using std::ranges::generate_n;
        using std::ranges::remove;
        using std::ranges::remove_if;
        using std::ranges::remove_copy;
        using std::ranges::remove_copy_if;
        using std::ranges::replace;
        using std::ranges::replace_if;
        using std::ranges::replace_copy;
        using std::ranges::replace_copy_if;
        using std::ranges::swap_ranges;
        using std::ranges::reverse;
        using std::ranges::reverse_copy;
        using std::ranges::rotate;
        using std::ranges::rotate_copy;
        using std::ranges::shuffle;
        using std::ranges::sample;
        using std::ranges::unique;
        using std::ranges::unique_copy;

        using std::ranges::is_partitioned;
        using std::ranges::partition;
        using std::ranges::partition_copy;
        using std::ranges::stable_partition;
        using std::ranges::partition_point;
        using std::ranges::is_sorted;
        using std::ranges::is_sorted_until;
        using std::ranges::sort;
        using std::ranges::partial_sort;
        using std::ranges::partial_sort_copy;
        using std::ranges::stable_sort;
        using std::ranges::nth_element;

        using std::ranges::lower_bound;
        using std::ranges::upper_bound;
        using std::ranges::binary_search;
        using std::ranges::equal_range;
        using std::ranges::merge;
        using std::ranges::inplace_merge;
        using std::ranges::includes;
        using std::ranges::set_difference;
        using std::ranges::set_intersection;
        using std::ranges::set_symmetric_difference;
        using std::ranges::set_union;

        using std::ranges::is_heap;
        using std::ranges::is_heap_until;
        using std::ranges::make_heap;
        using std::ranges::push_heap;
        using std::ranges::pop_heap;
        using std::ranges::sort_heap;

        using std::ranges::max;
        using std::ranges::max_element;
        using std::ranges::min;
        using std::ranges::min_element;
        using std::ranges::minmax;
        using std::ranges::minmax_element;
        using std::ranges::clamp;
        using std::ranges::equal;
        using std::ranges::lexicographical_compare;

        using std::ranges::is_permutation;
        using std::ranges::next_permutation;
        using std::ranges::prev_permutation;
    }

    /* array */
    using std::array;
    using std::to_array;

    /* atomic */
    using std::atomic;
    using std::atomic_ref;
    using std::atomic_flag;
    using std::memory_order;
    using std::memory_order_relaxed;
    using std::memory_order_consume;
    using std::memory_order_acquire;
    using std::memory_order_release;
    using std::memory_order_acq_rel;
    using std::memory_order_seq_cst;
    using std::atomic_bool;
    using std::atomic_char;
    using std::atomic_schar;
    using std::atomic_uchar;
    using std::atomic_short;
    using std::atomic_ushort;
    using std::atomic_int;
    using std::atomic_uint;
    using std::atomic_long;
    using std::atomic_ulong;
    using std::atomic_llong;
    using std::atomic_ullong;
    using std::atomic_char8_t;
    using std::atomic_char16_t;
    using std::atomic_char32_t;
    using std::atomic_wchar_t;
    using std::atomic_int8_t;
    using std::atomic_uint8_t;
    using std::atomic_int16_t;
    using std::atomic_uint16_t;
    using std::atomic_int32_t;
    using std::atomic_uint32_t;
    using std::atomic_int64_t;
    using std::atomic_uint64_t;
    using std::atomic_int_least8_t;
    using std::atomic_uint_least8_t;
    using std::atomic_int_least16_t;
    using std::atomic_uint_least16_t;
    using std::atomic_int_least32_t;
    using std::atomic_uint_least32_t;
    using std::atomic_int_least64_t;
    using std::atomic_uint_least64_t;
    using std::atomic_int_fast8_t;
    using std::atomic_uint_fast8_t;
    using std::atomic_int_fast16_t;
    using std::atomic_uint_fast16_t;
    using std::atomic_int_fast32_t;
    using std::atomic_uint_fast32_t;
    using std::atomic_int_fast64_t;
    using std::atomic_uint_fast64_t;
    using std::atomic_intptr_t;
    using std::atomic_uintptr_t;
    using std::atomic_size_t;
    using std::atomic_ptrdiff_t;
    using std::atomic_intmax_t;
    using std::atomic_uintmax_t;
    using std::atomic_signed_lock_free;
    using std::atomic_unsigned_lock_free;
    using std::atomic_is_lock_free;
    using std::atomic_store;
    using std::atomic_store_explicit;
    using std::atomic_load;
    using std::atomic_load_explicit;
    using std::atomic_exchange;
    using std::atomic_exchange_explicit;
    using std::atomic_compare_exchange_weak;
    using std::atomic_compare_exchange_weak_explicit;
    using std::atomic_compare_exchange_strong;
    using std::atomic_compare_exchange_strong_explicit;
    using std::atomic_fetch_add;
    using std::atomic_fetch_add_explicit;
    using std::atomic_fetch_sub;
    using std::atomic_fetch_sub_explicit;
    using std::atomic_fetch_and;
    using std::atomic_fetch_and_explicit;
    using std::atomic_fetch_or;
    using std::atomic_fetch_or_explicit;
    using std::atomic_fetch_xor;
    using std::atomic_fetch_xor_explicit;
    using std::atomic_wait;
    using std::atomic_wait_explicit;
    using std::atomic_notify_one;
    using std::atomic_notify_all;
    using std::atomic_flag_test;
    using std::atomic_flag_test_explicit;
    using std::atomic_flag_test_and_set;
    using std::atomic_flag_test_and_set_explicit;
    using std::atomic_flag_clear;
    using std::atomic_flag_clear_explicit;
    using std::atomic_flag_wait;
    using std::atomic_flag_wait_explicit;
    using std::atomic_flag_notify_one;
    using std::atomic_flag_notify_all;
    using std::atomic_thread_fence;
    using std::atomic_signal_fence;

    /* bit */
    using std::endian;
    using std::bit_cast;
    using std::has_single_bit;
    using std::bit_ceil;
    using std::bit_floor;
    using std::bit_width;
    using std::rotl;
    using std::rotr;
    using std::countl_zero;
    using std::countl_one;
    using std::countr_zero;
    using std::countr_one;
    using std::popcount;

    /* bitset */
    using std::bitset;

    /* cctype */
    using std::isalnum;
    using std::isalpha;
    using std::islower;
    using std::isupper;
    using std::isdigit;
    using std::isxdigit;
    using std::iscntrl;
    using std::isgraph;
    using std::isspace;
    using std::isblank;
    using std::isprint;
    using std::ispunct;
    using std::tolower;
    using std::toupper;

    /* charconv */
    using std::chars_format;
    using std::from_chars_result;
    using std::to_chars_result;
    using std::from_chars;
    using std::to_chars;

    /* chrono */
    namespace chrono {
        using std::chrono::duration;
        using std::chrono::treat_as_floating_point;
        using std::chrono::duration_values;
        using std::chrono::nanoseconds;
        using std::chrono::microseconds;
        using std::chrono::milliseconds;
        using std::chrono::seconds;
        using std::chrono::minutes;
        using std::chrono::hours;
        using std::chrono::days;
        using std::chrono::weeks;
        using std::chrono::months;
        using std::chrono::years;
        using std::chrono::time_point;
#if !defined(_LIBCPP_VERSION) /* libc++ doesn't seem to have these (as of Clang 21). */
        using std::chrono::clock_time_conversion;
        using std::chrono::is_clock;
        using std::chrono::is_clock_v;
        using std::chrono::utc_clock;
        using std::chrono::tai_clock;
        using std::chrono::gps_clock;
        using std::chrono::tzdb;
        using std::chrono::tzdb_list;
        using std::chrono::time_zone;
        using std::chrono::sys_info;
        using std::chrono::local_info;
        using std::chrono::choose;
        using std::chrono::zoned_traits;
        using std::chrono::zoned_time;
        using std::chrono::time_zone_link;
        using std::chrono::nonexistent_local_time;
        using std::chrono::ambiguous_local_time;
        using std::chrono::leap_second;
        using std::chrono::leap_second_info;
        using std::chrono::from_stream;
        using std::chrono::clock_cast;
        using std::chrono::get_tzdb;
        using std::chrono::get_tzdb_list;
        using std::chrono::reload_tzdb;
        using std::chrono::remote_version;
        using std::chrono::locate_zone;
        using std::chrono::current_zone;
        using std::chrono::get_leap_second_info;
        using std::chrono::parse;
#endif
        using std::chrono::system_clock;
        using std::chrono::steady_clock;
        using std::chrono::high_resolution_clock;
        using std::chrono::file_clock;
        using std::chrono::local_t;
        using std::chrono::last_spec;
        using std::chrono::last;
        using std::chrono::day;
        using std::chrono::month;
        using std::chrono::year;
        using std::chrono::weekday;
        using std::chrono::weekday_indexed;
        using std::chrono::weekday_last;
        using std::chrono::month_day;
        using std::chrono::month_day_last;
        using std::chrono::month_weekday;
        using std::chrono::month_weekday_last;
        using std::chrono::year_month;
        using std::chrono::year_month_day;
        using std::chrono::year_month_day_last;
        using std::chrono::year_month_weekday;
        using std::chrono::year_month_weekday_last;
        using std::chrono::hh_mm_ss;

        using std::chrono::operator+;
        using std::chrono::operator-;
        using std::chrono::operator*;
        using std::chrono::operator/;
        using std::chrono::operator%;
        using std::chrono::operator==;
        using std::chrono::operator<;
        using std::chrono::operator<=;
        using std::chrono::operator>;
        using std::chrono::operator>=;
        using std::chrono::operator<=>;

        using std::chrono::duration_cast;
        using std::chrono::time_point_cast;
        using std::chrono::floor;
        using std::chrono::ceil;
        using std::chrono::round;
        using std::chrono::abs;

        using std::chrono::is_am;
        using std::chrono::is_pm;
        using std::chrono::make12;
        using std::chrono::make24;
    }
    inline namespace literals {
        inline namespace chrono_literals {
            using std::literals::chrono_literals::operator ""ns;
            using std::literals::chrono_literals::operator ""us;
            using std::literals::chrono_literals::operator ""ms;
            using std::literals::chrono_literals::operator ""s;
            using std::literals::chrono_literals::operator ""min;
            using std::literals::chrono_literals::operator ""h;
            using std::literals::chrono_literals::operator ""d;
            using std::literals::chrono_literals::operator ""y;
        }
    }

    /* cmath */
#define DECL_CMATH_OP(x) using x; using x##f; using x##l;
    using std::abs;
    DECL_CMATH_OP(std::fabs)
    DECL_CMATH_OP(std::fmod)
    DECL_CMATH_OP(std::remainder)
    DECL_CMATH_OP(std::remquo)
    DECL_CMATH_OP(std::fma)
    DECL_CMATH_OP(std::fmax)
    DECL_CMATH_OP(std::fmin)
    DECL_CMATH_OP(std::fdim)
    DECL_CMATH_OP(std::nan)
    using std::lerp;
    DECL_CMATH_OP(std::exp)
    DECL_CMATH_OP(std::exp2)
    DECL_CMATH_OP(std::expm1)
    DECL_CMATH_OP(std::log)
    DECL_CMATH_OP(std::log10)
    DECL_CMATH_OP(std::log2)
    DECL_CMATH_OP(std::log1p)
    DECL_CMATH_OP(std::pow)
    DECL_CMATH_OP(std::sqrt)
    DECL_CMATH_OP(std::cbrt)
    DECL_CMATH_OP(std::hypot)
    DECL_CMATH_OP(std::sin)
    DECL_CMATH_OP(std::cos)
    DECL_CMATH_OP(std::tan)
    DECL_CMATH_OP(std::asin)
    DECL_CMATH_OP(std::acos)
    DECL_CMATH_OP(std::atan)
    DECL_CMATH_OP(std::atan2)
    DECL_CMATH_OP(std::sinh)
    DECL_CMATH_OP(std::cosh)
    DECL_CMATH_OP(std::tanh)
    DECL_CMATH_OP(std::asinh)
    DECL_CMATH_OP(std::acosh)
    DECL_CMATH_OP(std::atanh)
    DECL_CMATH_OP(std::erf)
    DECL_CMATH_OP(std::erfc)
    DECL_CMATH_OP(std::tgamma)
    DECL_CMATH_OP(std::lgamma)
    DECL_CMATH_OP(std::ceil)
    DECL_CMATH_OP(std::floor)
    DECL_CMATH_OP(std::trunc)
    DECL_CMATH_OP(std::round)
    DECL_CMATH_OP(std::lround)
    DECL_CMATH_OP(std::llround)
    DECL_CMATH_OP(std::nearbyint)
    DECL_CMATH_OP(std::rint)
    DECL_CMATH_OP(std::lrint)
    DECL_CMATH_OP(std::llrint)
    DECL_CMATH_OP(std::frexp)
    DECL_CMATH_OP(std::ldexp)
    DECL_CMATH_OP(std::modf)
    DECL_CMATH_OP(std::scalbn)
    DECL_CMATH_OP(std::scalbln)
    DECL_CMATH_OP(std::ilogb)
    DECL_CMATH_OP(std::logb)
    DECL_CMATH_OP(std::nextafter)
    DECL_CMATH_OP(std::nexttoward)
    DECL_CMATH_OP(std::copysign)
#undef DECL_CMATH_OP
    using std::fpclassify;
    using std::isfinite;
    using std::isinf;
    using std::isnan;
    using std::isnormal;
    using std::signbit;
    using std::isgreater;
    using std::isgreaterequal;
    using std::isless;
    using std::islessequal;
    using std::islessgreater;
    using std::isunordered;

    /* compare */
    using std::three_way_comparable;
    using std::three_way_comparable_with;

    using std::partial_ordering;
    using std::weak_ordering;
    using std::strong_ordering;
    using std::common_comparison_category;
    using std::compare_three_way_result;
    using std::compare_three_way;
    using std::strong_order;
    using std::weak_order;
    using std::partial_order;
    using std::compare_strong_order_fallback;
    using std::compare_weak_order_fallback;
    using std::compare_partial_order_fallback;
    using std::is_eq;
    using std::is_neq;
    using std::is_lt;
    using std::is_lteq;
    using std::is_gt;
    using std::is_gteq;

    /* complex */
    using std::complex;
    using std::real;
    using std::imag;
    using std::arg;
    using std::norm;
    using std::conj;
    using std::proj;
    using std::polar;
    inline namespace literals {
        inline namespace complex_literals {
            using std::literals::complex_literals::operator ""if;
            using std::literals::complex_literals::operator ""i;
            using std::literals::complex_literals::operator ""il;
        }
    }

    /* concepts */
    using std::same_as;
    using std::derived_from;
    using std::convertible_to;
    using std::common_reference_with;
    using std::common_with;
    using std::integral;
    using std::signed_integral;
    using std::unsigned_integral;
    using std::floating_point;
    using std::assignable_from;
    using std::swappable;
    using std::swappable_with;
    using std::destructible;
    using std::constructible_from;
    using std::default_initializable;
    using std::move_constructible;
    using std::copy_constructible;
    using std::equality_comparable;
    using std::equality_comparable_with;
    using std::totally_ordered;
    using std::totally_ordered_with;
    using std::movable;
    using std::copyable;
    using std::semiregular;
    using std::regular;
    using std::invocable;
    using std::regular_invocable;
    using std::predicate;
    using std::relation;
    using std::equivalence_relation;
    using std::strict_weak_order;
    namespace ranges {
        using std::ranges::swap;
    }

    /* condition_variable */
    using std::condition_variable;
    using std::condition_variable_any;
    using std::cv_status;
    using std::notify_all_at_thread_exit;

    /* cstddef */
    using std::size_t;
    using std::ptrdiff_t;
    using std::nullptr_t;
    using std::max_align_t;
    using std::byte;
    using std::to_integer;

    /* cstdint */
    using std::int8_t;
    using std::int16_t;
    using std::int32_t;
    using std::int64_t;
    using std::int_fast8_t;
    using std::int_fast16_t;
    using std::int_fast32_t;
    using std::int_fast64_t;
    using std::int_least8_t;
    using std::int_least16_t;
    using std::int_least32_t;
    using std::int_least64_t;
    using std::intmax_t;
    using std::intptr_t;
    using std::uint8_t;
    using std::uint16_t;
    using std::uint32_t;
    using std::uint64_t;
    using std::uint_fast8_t;
    using std::uint_fast16_t;
    using std::uint_fast32_t;
    using std::uint_fast64_t;
    using std::uint_least8_t;
    using std::uint_least16_t;
    using std::uint_least32_t;
    using std::uint_least64_t;
    using std::uintmax_t;
    using std::uintptr_t;

    /* cstdlib */
    using std::div_t;
    using std::ldiv_t;
    using std::lldiv_t;
    /*using std::size_t;*/
    using std::abort;
    using std::exit;
    using std::_Exit; /* NOLINT(bugprone-reserved-identifier) */
    using std::atexit;
    using std::system;
    using std::getenv;
#if !defined(_WIN32)
    using std::quick_exit;
    using std::at_quick_exit;
    using std::aligned_alloc;
#endif
    using std::malloc;
    using std::calloc;
    using std::realloc;
    using std::free;
    using std::atof;
    using std::atoi;
    using std::atol;
    using std::atoll;
    using std::strtol;
    using std::strtoll;
    using std::strtoul;
    using std::strtoull;
    using std::strtof;
    using std::strtod;
    using std::strtold;
    using std::mblen;
    using std::mbtowc;
    using std::wctomb;
    using std::mbstowcs;
    using std::wcstombs;
    using std::rand;
    using std::srand;
    using std::qsort;
    using std::bsearch;
    /*using std::abs;*/
    using std::labs;
    using std::llabs;
    using std::div;
    using std::ldiv;
    using std::lldiv;

    /* cstring */
    using std::strcpy;
    using std::strncpy;
    using std::strcat;
    using std::strncat;
    using std::strxfrm;
    using std::strlen;
    using std::strcmp;
    using std::strncmp;
    using std::strcoll;
    using std::strchr;
    using std::strrchr;
    using std::strspn;
    using std::strcspn;
    using std::strpbrk;
    using std::strstr;
    using std::strtok;
    using std::memchr;
    using std::memcmp;
    using std::memset;
    using std::memcpy;
    using std::memmove;
    using std::strerror;

    /* deque */
    using std::deque;

    /* exception */
    using std::exception;
    using std::nested_exception;
    using std::bad_exception;
    using std::terminate_handler;
    using std::exception_ptr;
    using std::uncaught_exceptions;
    using std::make_exception_ptr;
    using std::current_exception;
    using std::rethrow_exception;
    using std::throw_with_nested;
    using std::rethrow_if_nested;
    using std::terminate;
    using std::get_terminate;
    using std::set_terminate;

    /* functional */
    using std::function;
    using std::mem_fn;
    using std::reference_wrapper;
    using std::unwrap_reference;
    using std::unwrap_ref_decay;
    using std::bad_function_call;
    using std::is_bind_expression;
    using std::is_placeholder;
    using std::plus;
    using std::minus;
    using std::multiplies;
    using std::divides;
    using std::modulus;
    using std::negate;
    using std::equal_to;
    using std::not_equal_to;
    using std::greater;
    using std::less;
    using std::greater_equal;
    using std::less_equal;
    namespace ranges {
        using std::ranges::equal_to;
        using std::ranges::not_equal_to;
        using std::ranges::greater;
        using std::ranges::less;
        using std::ranges::greater_equal;
        using std::ranges::less_equal;
    }
    using std::logical_and;
    using std::logical_or;
    using std::logical_not;
    using std::bit_and;
    using std::bit_or;
    using std::bit_xor;
    using std::bit_not;
    using std::not_fn;
    using std::identity;
    using std::default_searcher;
    using std::boyer_moore_searcher;
    using std::boyer_moore_horspool_searcher;
    using std::bind_front;
    using std::bind;
    using std::ref;
    using std::cref;
    using std::invoke;

    /* future */
    using std::promise;
    using std::packaged_task;
    using std::future;
    using std::shared_future;
    using std::launch;
    using std::future_status;
    using std::future_error;
    using std::future_errc;
    using std::uses_allocator;
    using std::async;
    using std::future_category;

    /* ios, iostream, etc... */
    using std::cerr;
    using std::cin;
    using std::clog;
    using std::cout;

    using std::hex;
    using std::dec;
    using std::oct;
    using std::fixed;
    using std::flush;
    using std::endl;

    using std::ios_base;
    using std::basic_ios;
    using std::basic_streambuf;
    using std::basic_ostream;
    using std::basic_istream;
    using std::basic_iostream;

    using std::basic_filebuf;
    using std::basic_ofstream;
    using std::basic_ifstream;
    using std::basic_fstream;

    using std::basic_stringbuf;
    using std::basic_ostringstream;
    using std::basic_istringstream;
    using std::basic_stringstream;

    using std::streamoff;
    using std::streamsize;
    using std::fpos;
    using std::streampos;

    using std::ios;
    using std::streambuf;
    using std::istream;
    using std::ostream;
    using std::iostream;

    using std::filebuf;
    using std::ofstream;
    using std::ifstream;
    using std::fstream;

    using std::stringbuf;
    using std::ostringstream;
    using std::istringstream;
    using std::stringstream;

    using std::io_errc;
    using std::iostream_category;

    /* iterator */
    using std::indirectly_readable;
    using std::indirectly_writable;
    using std::weakly_incrementable;
    using std::incrementable;
    using std::input_or_output_iterator;
    using std::sentinel_for;
    using std::sized_sentinel_for;
    using std::input_iterator;
    using std::output_iterator;
    using std::forward_iterator;
    using std::bidirectional_iterator;
    using std::random_access_iterator;
    using std::contiguous_iterator;
    using std::indirectly_unary_invocable;
    using std::indirectly_regular_unary_invocable;
    using std::indirect_unary_predicate;
    using std::indirect_binary_predicate;
    using std::indirect_equivalence_relation;
    using std::indirect_strict_weak_order;
    using std::indirectly_movable;
    using std::indirectly_movable_storable;
    using std::indirectly_copyable;
    using std::indirectly_copyable_storable;
    using std::indirectly_swappable;
    using std::indirectly_comparable;
    using std::permutable;
    using std::mergeable;
    using std::sortable;
    using std::indirect_result_t;
    using std::projected;
    using std::incrementable_traits;
    using std::indirectly_readable_traits;
    using std::iter_value_t;
    using std::iter_reference_t;
    using std::iter_difference_t;
    using std::iter_rvalue_reference_t;
    using std::iter_common_reference_t;
    using std::iterator_traits;
    using std::input_iterator_tag;
    using std::output_iterator_tag;
    using std::forward_iterator_tag;
    using std::bidirectional_iterator_tag;
    using std::random_access_iterator_tag;
    using std::contiguous_iterator_tag;
    using std::reverse_iterator;
    using std::move_iterator;
    using std::move_sentinel;
    using std::common_iterator;
    using std::default_sentinel_t;
    using std::counted_iterator;
    using std::unreachable_sentinel_t;
    using std::back_insert_iterator;
    using std::front_insert_iterator;
    using std::insert_iterator;
    using std::istream_iterator;
    using std::ostream_iterator;
    using std::istreambuf_iterator;
    using std::ostreambuf_iterator;
    using std::unreachable_sentinel;
    using std::default_sentinel;
    using std::make_reverse_iterator;
    using std::make_move_iterator;
    using std::front_inserter;
    using std::back_inserter;
    using std::inserter;
    using std::advance;
    using std::distance;
    using std::next;
    using std::prev;
    namespace ranges {
        /* HACK: Implementation details for various STLs, which use objects
         * with a function call operator in an inline namespace to avoid
         * collisions with friend functions of the same names.
         */
#if defined(__GLIBCXX__)
        inline namespace _Cpo {
            using _Cpo::iter_move;
            using _Cpo::iter_swap;
        }
#elif defined(_LIBCPP_VERSION)
        inline namespace __cpo {
            using __cpo::iter_move;
            using __cpo::iter_swap;
        }
#elif defined(_MSVC_STL_UPDATE)
        inline namespace _Cpos {
            using _Cpos::iter_move;
            using _Cpos::iter_swap;
        }
#else
        using std::ranges::iter_move;
        using std::ranges::iter_swap;
#endif
        using std::ranges::advance;
        using std::ranges::distance;
        using std::ranges::next;
        using std::ranges::prev;
    }

    /* limits */
    using std::numeric_limits;
    using std::float_round_style;
    using std::float_denorm_style;

    /* memory */
    using std::pointer_traits;
    using std::allocator;
    using std::allocator_traits;
    using std::uses_allocator;
    using std::unique_ptr;
    using std::shared_ptr;
    using std::weak_ptr;
    using std::owner_less;
    using std::enable_shared_from_this;
    using std::bad_weak_ptr;
    using std::default_delete;
    using std::allocator_arg;
    using std::allocator_arg_t;
    using std::uses_allocator_construction_args;
    using std::make_obj_using_allocator;
    using std::uninitialized_construct_using_allocator;
    using std::to_address;
    using std::addressof;
    using std::align;
    using std::assume_aligned;
    using std::uninitialized_copy;
    using std::uninitialized_copy_n;
    using std::uninitialized_fill;
    using std::uninitialized_fill_n;
    using std::uninitialized_move;
    using std::uninitialized_move_n;
    using std::uninitialized_default_construct;
    using std::uninitialized_default_construct_n;
    using std::uninitialized_value_construct;
    using std::uninitialized_value_construct_n;
    using std::construct_at;
    using std::destroy_at;
    using std::destroy;
    using std::destroy_n;
    namespace ranges {
        using std::ranges::uninitialized_copy;
        using std::ranges::uninitialized_copy_n;
        using std::ranges::uninitialized_fill;
        using std::ranges::uninitialized_fill_n;
        using std::ranges::uninitialized_move;
        using std::ranges::uninitialized_move_n;
        using std::ranges::uninitialized_default_construct;
        using std::ranges::uninitialized_default_construct_n;
        using std::ranges::uninitialized_value_construct;
        using std::ranges::uninitialized_value_construct_n;
        using std::ranges::construct_at;
        using std::ranges::destroy_at;
        using std::ranges::destroy;
        using std::ranges::destroy_n;
    }
    using std::make_unique;
    using std::make_unique_for_overwrite;
    using std::make_shared;
    using std::make_shared_for_overwrite;
    using std::allocate_shared;
    using std::allocate_shared_for_overwrite;
    using std::static_pointer_cast;
    using std::dynamic_pointer_cast;
    using std::const_pointer_cast;
    using std::reinterpret_pointer_cast;
    using std::get_deleter;

    /* mutex */
    using std::mutex;
    using std::timed_mutex;
    using std::recursive_mutex;
    using std::recursive_timed_mutex;
    using std::lock_guard;
    using std::unique_lock;
    using std::scoped_lock;
    using std::once_flag;
    using std::try_lock;
    using std::lock;
    using std::call_once;
    using std::defer_lock;
    using std::try_to_lock;
    using std::adopt_lock;
    using std::defer_lock_t;
    using std::try_to_lock_t;
    using std::adopt_lock_t;

    /* new */
    using std::bad_alloc;
    using std::bad_array_new_length;
    using std::align_val_t;
    using std::new_handler;
    using std::nothrow;
    using std::nothrow_t;
    using std::destroying_delete;
    using std::destroying_delete_t;
    using std::hardware_destructive_interference_size;
    using std::hardware_constructive_interference_size;
    using std::launder;

    /* numbers */
    namespace numbers {
        using std::numbers::e_v;
        using std::numbers::log2e_v;
        using std::numbers::log10e_v;
        using std::numbers::pi_v;
        using std::numbers::inv_pi_v;
        using std::numbers::inv_sqrtpi_v;
        using std::numbers::ln2_v;
        using std::numbers::ln10_v;
        using std::numbers::sqrt2_v;
        using std::numbers::sqrt3_v;
        using std::numbers::inv_sqrt3_v;
        using std::numbers::egamma_v;
        using std::numbers::phi_v;
        using std::numbers::e;
        using std::numbers::log2e;
        using std::numbers::log10e;
        using std::numbers::pi;
        using std::numbers::inv_pi;
        using std::numbers::inv_sqrtpi;
        using std::numbers::ln2;
        using std::numbers::ln10;
        using std::numbers::sqrt2;
        using std::numbers::sqrt3;
        using std::numbers::inv_sqrt3;
        using std::numbers::egamma;
        using std::numbers::phi;
    }

    /* optional */
    using std::optional;
    using std::bad_optional_access;
    using std::nullopt_t;
    using std::nullopt;
    using std::make_optional;

    /* ranges */
    namespace ranges {
        using std::ranges::range;
        using std::ranges::borrowed_range;
        using std::ranges::sized_range;
        using std::ranges::view;
        using std::ranges::input_range;
        using std::ranges::output_range;
        using std::ranges::forward_range;
        using std::ranges::bidirectional_range;
        using std::ranges::random_access_range;
        using std::ranges::contiguous_range;
        using std::ranges::common_range;
        using std::ranges::viewable_range;
        using std::ranges::iterator_t;
        using std::ranges::sentinel_t;
        using std::ranges::range_difference_t;
        using std::ranges::range_size_t;
        using std::ranges::range_value_t;
        using std::ranges::range_reference_t;
        using std::ranges::range_rvalue_reference_t;
        using std::ranges::range_common_reference_t;
        using std::ranges::view_interface;
        using std::ranges::subrange;
        using std::ranges::dangling;
        using std::ranges::borrowed_iterator_t;
        using std::ranges::borrowed_subrange_t;
        using std::ranges::empty_view;
        using std::ranges::single_view;
        using std::ranges::iota_view;
        using std::ranges::basic_istream_view;
        using std::ranges::istream_view;
        using std::ranges::wistream_view;
        using std::ranges::ref_view;
        using std::ranges::owning_view;
        using std::ranges::filter_view;
        using std::ranges::transform_view;
        using std::ranges::take_view;
        using std::ranges::take_while_view;
        using std::ranges::drop_view;
        using std::ranges::drop_while_view;
        using std::ranges::join_view;
        using std::ranges::lazy_split_view;
        using std::ranges::split_view;
        using std::views::counted;
        using std::ranges::common_view;
        using std::ranges::reverse_view;
        using std::ranges::elements_view;
        using std::ranges::keys_view;
        using std::ranges::values_view;
        using std::ranges::begin;
        using std::ranges::end;
        using std::ranges::cbegin;
        using std::ranges::cend;
        using std::ranges::rbegin;
        using std::ranges::rend;
        using std::ranges::crbegin;
        using std::ranges::crend;
        using std::ranges::size;
        using std::ranges::ssize;
        using std::ranges::empty;
        using std::ranges::data;
        using std::ranges::cdata;
        using std::ranges::subrange_kind;
        using std::ranges::get;
        namespace views {
            using std::ranges::views::empty;
            using std::ranges::views::single;
            using std::ranges::views::iota;
            using std::ranges::views::istream;
            using std::ranges::views::all_t;
            using std::ranges::views::all;
            using std::ranges::views::filter;
            using std::ranges::views::transform;
            using std::ranges::views::take;
            using std::ranges::views::take_while;
            using std::ranges::views::drop;
            using std::ranges::views::drop_while;
            using std::ranges::views::join;
            using std::ranges::views::lazy_split;
            using std::ranges::views::split;
            using std::ranges::views::counted;
            using std::ranges::views::common;
            using std::ranges::views::reverse;
            using std::ranges::views::elements;
            using std::ranges::views::keys;
            using std::ranges::views::values;
        }
#if defined(_LIBCPP_VERSION)
        /* Implementation detail for libc++, which uses this accessible
         * operator to handle piping adaptors.
         */
        using std::ranges::operator|;
#elif defined(_MSVC_STL_UPDATE)
        namespace _Pipe {
            using _Pipe::operator|;
        }
#endif
    }
    namespace views = std::ranges::views;
    using std::ranges::get;

    /* ratio */
    using std::ratio;
    using std::ratio_add;
    using std::ratio_subtract;
    using std::ratio_multiply;
    using std::ratio_divide;
    using std::ratio_equal;
    using std::ratio_not_equal;
    using std::ratio_less;
    using std::ratio_less_equal;
    using std::ratio_greater;
    using std::ratio_greater_equal;
    using std::atto;
    using std::femto;
    using std::pico;
    using std::nano;
    using std::micro;
    using std::milli;
    using std::centi;
    using std::deci;
    using std::deca;
    using std::hecto;
    using std::kilo;
    using std::mega;
    using std::giga;
    using std::tera;
    using std::peta;
    using std::exa;

    /* source_location */
    using std::source_location;

    /* span */
    using std::span;
    using std::dynamic_extent;
    using std::as_bytes;
    using std::as_writable_bytes;

    /* stdexcept */
    using std::logic_error;
    using std::invalid_argument;
    using std::domain_error;
    using std::length_error;
    using std::out_of_range;
    using std::runtime_error;
    using std::range_error;
    using std::overflow_error;
    using std::underflow_error;

    /* string */
    using std::char_traits;
    using std::basic_string;
    using std::string;
    using std::u8string;
    using std::u16string;
    using std::u32string;
    using std::wstring;
    using std::getline;
    using std::stoi;
    using std::stol;
    using std::stoll;
    using std::stoul;
    using std::stoull;
    using std::stof;
    using std::stod;
    using std::stold;
    using std::to_string;
    using std::to_wstring;
    inline namespace literals {
        inline namespace string_literals {
            using std::literals::string_literals::operator ""s;
        }
    }

    /* string_view */
    using std::basic_string_view;
    using std::string_view;
    using std::u8string_view;
    using std::u16string_view;
    using std::u32string_view;
    using std::wstring_view;
    inline namespace literals {
        inline namespace string_view_literals {
            using std::literals::string_view_literals::operator ""sv;
        }
    }

    /* system_error */
    using std::error_category;
    using std::error_condition;
    using std::errc;
    using std::error_code;
    using std::system_error;
    using std::is_error_code_enum;
    using std::is_error_condition_enum;
    using std::generic_category;
    using std::system_category;
    using std::make_error_code;
    using std::make_error_condition;

    /* thread */
    using std::thread;
    using std::jthread;

    namespace this_thread {
        using std::this_thread::yield;
        using std::this_thread::get_id;
        using std::this_thread::sleep_for;
        using std::this_thread::sleep_until;
    }

    /* tuple */
    using std::tuple;
    using std::tuple_size;
    using std::tuple_size_v;
    using std::tuple_element;
    using std::tuple_element_t;
    using std::uses_allocator;
    using std::ignore;
    using std::make_tuple;
    using std::tie;
    using std::forward_as_tuple;
    using std::tuple_cat;
    using std::apply;
    using std::make_from_tuple;

    /* typeinfo */
    using std::type_info;
    using std::bad_typeid;
    using std::bad_cast;

    /* type_traits */
    using std::integral_constant;
    using std::bool_constant;
    using std::is_void;
    using std::is_null_pointer;
    using std::is_integral;
    using std::is_floating_point;
    using std::is_array;
    using std::is_enum;
    using std::is_union;
    using std::is_class;
    using std::is_function;
    using std::is_pointer;
    using std::is_lvalue_reference;
    using std::is_rvalue_reference;
    using std::is_member_object_pointer;
    using std::is_member_function_pointer;
    using std::is_fundamental;
    using std::is_arithmetic;
    using std::is_scalar;
    using std::is_object;
    using std::is_compound;
    using std::is_reference;
    using std::is_member_pointer;
    using std::is_const;
    using std::is_volatile;
    using std::is_trivially_copyable;
    using std::is_standard_layout;
    using std::has_unique_object_representations;
    using std::is_empty;
    using std::is_polymorphic;
    using std::is_abstract;
    using std::is_final;
    using std::is_aggregate;
    using std::is_signed;
    using std::is_unsigned;
    using std::is_bounded_array;
    using std::is_unbounded_array;
    using std::is_constructible;
    using std::is_trivially_constructible;
    using std::is_nothrow_constructible;
    using std::is_default_constructible;
    using std::is_trivially_default_constructible;
    using std::is_nothrow_default_constructible;
    using std::is_copy_constructible;
    using std::is_trivially_copy_constructible;
    using std::is_nothrow_copy_constructible;
    using std::is_move_constructible;
    using std::is_trivially_move_constructible;
    using std::is_nothrow_move_constructible;
    using std::is_assignable;
    using std::is_trivially_assignable;
    using std::is_nothrow_assignable;
    using std::is_copy_assignable;
    using std::is_trivially_copy_assignable;
    using std::is_nothrow_copy_assignable;
    using std::is_move_assignable;
    using std::is_trivially_move_assignable;
    using std::is_nothrow_move_assignable;
    using std::is_destructible;
    using std::is_trivially_destructible;
    using std::is_nothrow_destructible;
    using std::has_virtual_destructor;
    using std::is_swappable_with;
    using std::is_swappable;
    using std::is_nothrow_swappable_with;
    using std::is_nothrow_swappable;
    using std::alignment_of;
    using std::rank;
    using std::extent;
    using std::is_same;
    using std::is_base_of;
    using std::is_convertible;
    using std::is_nothrow_convertible;
    using std::is_invocable;
    using std::is_invocable_r;
    using std::is_nothrow_invocable;
    using std::is_nothrow_invocable_r;
    using std::conjunction;
    using std::disjunction;
    using std::negation;
    using std::is_void_v;
    using std::is_null_pointer_v;
    using std::is_integral_v;
    using std::is_floating_point_v;
    using std::is_array_v;
    using std::is_enum_v;
    using std::is_union_v;
    using std::is_class_v;
    using std::is_function_v;
    using std::is_pointer_v;
    using std::is_lvalue_reference_v;
    using std::is_rvalue_reference_v;
    using std::is_member_object_pointer_v;
    using std::is_member_function_pointer_v;
    using std::is_fundamental_v;
    using std::is_arithmetic_v;
    using std::is_scalar_v;
    using std::is_object_v;
    using std::is_compound_v;
    using std::is_reference_v;
    using std::is_member_pointer_v;
    using std::is_const_v;
    using std::is_volatile_v;
    using std::is_trivially_copyable_v;
    using std::is_standard_layout_v;
    using std::has_unique_object_representations_v;
    using std::is_empty_v;
    using std::is_polymorphic_v;
    using std::is_abstract_v;
    using std::is_final_v;
    using std::is_aggregate_v;
    using std::is_signed_v;
    using std::is_unsigned_v;
    using std::is_bounded_array_v;
    using std::is_unbounded_array_v;
    using std::is_constructible_v;
    using std::is_trivially_constructible_v;
    using std::is_nothrow_constructible_v;
    using std::is_default_constructible_v;
    using std::is_trivially_default_constructible_v;
    using std::is_nothrow_default_constructible_v;
    using std::is_copy_constructible_v;
    using std::is_trivially_copy_constructible_v;
    using std::is_nothrow_copy_constructible_v;
    using std::is_move_constructible_v;
    using std::is_trivially_move_constructible_v;
    using std::is_nothrow_move_constructible_v;
    using std::is_assignable_v;
    using std::is_trivially_assignable_v;
    using std::is_nothrow_assignable_v;
    using std::is_copy_assignable_v;
    using std::is_trivially_copy_assignable_v;
    using std::is_nothrow_copy_assignable_v;
    using std::is_move_assignable_v;
    using std::is_trivially_move_assignable_v;
    using std::is_nothrow_move_assignable_v;
    using std::is_destructible_v;
    using std::is_trivially_destructible_v;
    using std::is_nothrow_destructible_v;
    using std::has_virtual_destructor_v;
    using std::is_swappable_with_v;
    using std::is_swappable_v;
    using std::is_nothrow_swappable_with_v;
    using std::is_nothrow_swappable_v;
    using std::alignment_of_v;
    using std::rank_v;
    using std::extent_v;
    using std::is_same_v;
    using std::is_base_of_v;
    using std::is_convertible_v;
    using std::is_nothrow_convertible_v;
    using std::is_invocable_v;
    using std::is_invocable_r_v;
    using std::is_nothrow_invocable_v;
    using std::is_nothrow_invocable_r_v;
    using std::conjunction_v;
    using std::disjunction_v;
    using std::negation_v;
    using std::remove_cv;
    using std::remove_const;
    using std::remove_volatile;
    using std::add_cv;
    using std::add_const;
    using std::add_volatile;
    using std::remove_reference;
    using std::add_lvalue_reference;
    using std::add_rvalue_reference;
    using std::remove_pointer;
    using std::add_pointer;
    using std::make_signed;
    using std::make_unsigned;
    using std::remove_extent;
    using std::remove_all_extents;
    using std::decay;
    using std::remove_cvref;
    using std::enable_if;
    using std::conditional;
    using std::common_type;
    using std::common_reference;
    using std::underlying_type;
    using std::invoke_result;
    using std::type_identity;
    using std::unwrap_reference;
    using std::unwrap_ref_decay;
    using std::remove_cv_t;
    using std::remove_const_t;
    using std::remove_volatile_t;
    using std::add_cv_t;
    using std::add_const_t;
    using std::add_volatile_t;
    using std::remove_reference_t;
    using std::add_lvalue_reference_t;
    using std::add_rvalue_reference_t;
    using std::remove_pointer_t;
    using std::add_pointer_t;
    using std::make_signed_t;
    using std::make_unsigned_t;
    using std::remove_extent_t;
    using std::remove_all_extents_t;
    using std::decay_t;
    using std::remove_cvref_t;
    using std::enable_if_t;
    using std::conditional_t;
    using std::common_type_t;
    using std::common_reference_t;
    using std::underlying_type_t;
    using std::invoke_result_t;
    using std::type_identity_t;
    using std::unwrap_reference_t;
    using std::unwrap_ref_decay_t;
    using std::basic_common_reference;
    using std::void_t;
    using std::is_constant_evaluated;
#if defined(__cpp_lib_is_layout_compatible) && __cpp_lib_is_layout_compatible >= 201907L
    using std::is_layout_compatible;
    using std::is_layout_compatible_v;
#endif
#if defined(__cpp_lib_is_pointer_interconvertible) && __cpp_lib_is_pointer_interconvertible >= 201907L
    using std::is_pointer_interconvertible_base_of;
    using std::is_pointer_interconvertible_base_of_v;
    using std::is_pointer_interconvertible_with_class;
#endif
#if !defined(_LIBCPP_VERSION)
    using std::is_corresponding_member;
#endif

    /* unordered_map */
    using std::unordered_map;
    using std::unordered_multimap;

    /* unordered_set */
    using std::unordered_set;
    using std::unordered_multiset;

    /* utility */
    using std::cmp_equal;
    using std::cmp_not_equal;
    using std::cmp_greater;
    using std::cmp_less;
    using std::cmp_greater_equal;
    using std::cmp_less_equal;
    using std::forward;
    using std::exchange;
    using std::move;
    using std::move_if_noexcept;
    using std::as_const;
    using std::declval;
    using std::in_range;
    using std::make_pair;
    using std::pair;
    using std::tuple;
    using std::tuple_size;
    using std::tuple_element;
    using std::tuple_size;
    using std::tuple_element;
    using std::integer_sequence;
    using std::index_sequence;
    using std::make_integer_sequence;
    using std::make_index_sequence;
    using std::index_sequence_for;
    using std::ignore;
    using std::piecewise_construct;
    using std::piecewise_construct_t;
    using std::in_place;
    using std::in_place_type;
    using std::in_place_index;
    using std::in_place_t;
    using std::in_place_type_t;
    using std::in_place_index_t;

    /* variant */
    using std::variant;
    using std::monostate;
    using std::bad_variant_access;
    using std::variant_size;
    using std::variant_size_v;
    using std::variant_alternative;
    using std::variant_alternative_t;
    using std::variant_npos;
    using std::visit;
    using std::holds_alternative;
    using std::get_if;

    /* vector */
    using std::vector;

    /* General purpose and specialized methods and types. */
    using std::begin;
    using std::cbegin;
    using std::end;
    using std::cend;
    using std::rbegin;
    using std::crbegin;
    using std::rend;
    using std::crend;
    using std::size;
    using std::ssize;
    using std::empty;
    using std::data;

    using std::erase;
    using std::erase_if;
    using std::get;
    using std::hash;
    using std::common_type;
    using std::common_type_t;
    using std::formatter;
    using std::swap;

    using std::operator+;
    using std::operator-;
    using std::operator*;
    using std::operator/;
    using std::operator&;
    using std::operator|;
    using std::operator^;
    using std::operator>>;
    using std::operator<<;
    using std::operator==;
    using std::operator!=;
    using std::operator<;
    using std::operator<=;
    using std::operator>;
    using std::operator>=;
    using std::operator<=>;

}
/* NOLINTEND(bugprone-std-namespace-modification, cert-dcl58-cpp) */

export {
    /* new */
    using ::operator new;
    using ::operator new[];
    using ::operator delete;
    using ::operator delete[];

#if defined(_MSVC_STL_UPDATE)
    using ::operator|;
    using ::operator^;
    using ::operator&;
    using ::operator~;
    using ::operator|=;
    using ::operator^=;
    using ::operator&=;
#endif
}
#endif
