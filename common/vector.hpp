#ifndef AL_VECTOR_HPP
#define AL_VECTOR_HPP

#include <cstddef>
#include <vector>

#include "almalloc.hpp"

namespace al {

template<typename T, std::size_t alignment=alignof(T)>
using vector = std::vector<T, al::allocator<T, alignment>>;

} /* namespace al */

#endif /* AL_VECTOR_HPP */
