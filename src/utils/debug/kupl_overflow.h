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
#ifndef KUPL_OVERFLOW_H
#define KUPL_OVERFLOW_H

#include "utils/sys/kupl_compiler.h"
#include "utils/debug/kupl_log.h"

/* warn on overflow, then return _ret (KUPL_ERROR, nullptr, ...) from the caller */
#define kupl_add_overflow_or_return(_a, _b, _res, _ret)             \
    do {                                                            \
        if (kupl_unlikely(kupl_add_overflow((_a), (_b), (_res)))) { \
            kupl_warn("kupl add overflow: %s + %s", #_a, #_b);      \
            return (_ret);                                          \
        }                                                           \
    } while (0)

#define kupl_mul_overflow_or_return(_a, _b, _res, _ret)             \
    do {                                                            \
        if (kupl_unlikely(kupl_mul_overflow((_a), (_b), (_res)))) { \
            kupl_warn("kupl mul overflow: %s * %s", #_a, #_b);      \
            return (_ret);                                          \
        }                                                           \
    } while (0)

#endif
