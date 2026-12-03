/*
 * Copyright (c) 2026 Huawei Technologies Co., Ltd. All Rights Reserved.
 *
 * KUPL is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *        http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
 * INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 */
#ifndef KUPL_UDATA_H
#define KUPL_UDATA_H

#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

#include "utils/debug/kupl_assert.h"

/*
 * udata (user data) is the raw block that follows an owner object (a task, an event payload, ...): it is
 * allocated and released together with the owner, so the owner never destroys it on its own.
 *
 * A type with a non-trivial destructor (std::function, std::string, ...) may only live there when its
 * destructor is registered at allocation time, otherwise the resources it owns are never released. A type
 * with a trivial destructor needs no hook and is declared with udata_raw() instead.
 *
 * kupl_udata_spec_t carries both facts - how many bytes and how to destroy them - so a block can not be
 * created with a size but without deciding about destruction.
 */
typedef struct kupl_udata_spec {
    size_t size;
    /* nullptr when the block holds plain bytes. The destructor must not throw: it runs on the release path. */
    void (*destroy)(void *udata) noexcept;
} kupl_udata_spec_t;

/* The memory pool guarantees this alignment (the lower bound of KUPL_MPOOL_ALIGN_SIZE), so a type stored in
 * udata must not require more. */
#define KUPL_UDATA_ALIGN alignof(uint64_t)

namespace kupl {

template <typename T>
struct udata_traits {
    static constexpr size_t size = sizeof(T);
    static constexpr size_t align = alignof(T);

    static void destroy(void *udata) noexcept
    {
        static_cast<T *>(udata)->~T();
    }
};

/**
 * @brief Specification for a block that holds a T initialised in place by udata_init<T>().
 *
 * T must have a non-trivial destructor: a trivially destructible type needs no destructor hook and belongs
 * in udata_raw() instead.
 */
template <typename T>
constexpr kupl_udata_spec_t udata_spec() noexcept
{
    static_assert(udata_traits<T>::align <= KUPL_UDATA_ALIGN,
                  "udata type requires more alignment than the owner guarantees");
    static_assert(!std::is_trivially_destructible<T>::value,
                  "a trivially destructible type needs no destructor hook: use udata_raw() instead");
    return kupl_udata_spec_t{udata_traits<T>::size, &udata_traits<T>::destroy};
}

/**
 * @brief Specification for a block that holds plain bytes, for example the arguments copied by memcpy().
 */
constexpr kupl_udata_spec_t udata_raw(size_t size) noexcept
{
    return kupl_udata_spec_t{size, nullptr};
}

/**
 * @brief Specification for an owner that carries no udata payload at all.
 */
constexpr kupl_udata_spec_t udata_none() noexcept
{
    return kupl_udata_spec_t{0, nullptr};
}

/**
 * @brief Start the lifetime of a T at the beginning of @p udata and return it.
 *
 * Use it instead of memset() followed by field assignment so that the object lifetime really starts and the
 * destructor registered through udata_spec<T>() is well defined. The function only constructs: releasing the T
 * is the job of spec.destroy when the owner is freed.
 */
template <typename T, typename... Args>
T *udata_init(void *udata, const kupl_udata_spec_t &spec, Args &&...args)
{
    static_assert(udata_traits<T>::align <= KUPL_UDATA_ALIGN,
                  "udata type requires more alignment than the owner guarantees");
    /* Pairing check: the block must have been declared for exactly this T, otherwise the write below overflows. */
    kupl_assert(sizeof(T) == spec.size);
    /* A type that needs a destructor must not sit in a plain-bytes block, or its resources leak. */
    kupl_assert(std::is_trivially_destructible<T>::value || spec.destroy != nullptr);
    (void)spec; /* the checks above vanish in release builds */
    return new (udata) T{std::forward<Args>(args)...};
}

} // namespace kupl

#endif // KUPL_UDATA_H
