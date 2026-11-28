module;

#include <cstddef>
#include <vector>

export module vector;

import almalloc;

export extern "C++" {
    namespace al {
        template<typename T, std::size_t alignment=alignof(T)>
        using vector = std::vector<T, al::allocator<T, alignment>>;
    } /* namespace al */
}
