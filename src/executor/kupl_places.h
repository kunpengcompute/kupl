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
#ifndef KUPL_PLACES_H
#define KUPL_PLACES_H

#include <climits>
#include <sched.h>
#include "kupl.h"
#include "utils/sys/kupl_compiler.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KUPL_PLACES_DEFAULT (-1)
#define KUPL_PROC_BIND_POLICY_NUM 5

#define KUPL_SKIP_WS(_x)                      \
    {                                         \
        while (*(_x) == ' ' || *(_x) == '\t') \
            (_x)++;                           \
    }

#define KUPL_SKIP_DIGITS(_x)                 \
    {                                        \
        while (*(_x) >= '0' && *(_x) <= '9') \
            (_x)++;                          \
    }

typedef enum kupl_places_proc_bind {
    KUPL_PLACES_PROC_BIND_MASTER,
    KUPL_PLACES_PROC_BIND_CLOSE,
    KUPL_PLACES_PROC_BIND_SPREAD,
    KUPL_PLACES_PROC_BIND_FALSE,
    KUPL_PLACES_PROC_BIND_TRUE
} kupl_places_proc_bind_t;

/**
 * @brief Number of places computed by kupl_places_init(); 0 before init or after fini.
 */
int kupl_get_num_places(void);

/**
 * @brief Copy the CPU set of one place into @p cpuset.
 *
 * @param [in] place_id  place index, or KUPL_PLACES_DEFAULT for the full available CPU mask
 * @param [out] cpuset   receives the CPU set of the place
 * @return KUPL_OK, or KUPL_ERROR when cpuset is null or place_id is out of range
 */
int kupl_get_place_cpuset(int place_id, cpu_set_t *cpuset);

/**
 * @brief Apply the proc-bind policy parsed during places init.
 */
void kupl_apply_proc_bind(void);

static kupl_always_inline int kupl_str_to_int(char const *str)
{
    int result;
    char const *t;
    result = 0;
    for (t = str; *t != '\0'; ++t) {
        if (*t < '0' || *t > '9') {
            break;
        }
        if (result >= (INT_MAX - (*t - '0')) / 10) {
            result = INT_MAX;
            break;
        }
        result = (result * 10) + (*t - '0');
    }

    return result;
}

static kupl_always_inline int kupl_match_string(const char *token, const char *buf, const char **end)
{
    while (*token && *buf) {
        char ct = *token, cb = *buf;
        if (ct >= 'a' && ct <= 'z') {
            ct -= 'a' - 'A';
        }
        if (cb >= 'a' && cb <= 'z') {
            cb -= 'a' - 'A';
        }
        if (ct != cb) {
            return 0;
        }
        ++token;
        ++buf;
    }
    if (*token) {
        return 0;
    }
    *end = buf;
    return 1;
}

/**
 * @brief Parse a place list into the global places array.
 *
 * The syntax is the OpenMP place list grammar: {proc-list}, num, place:count and place:count:stride.
 * A negative stride walks the processor numbers downwards. A place is a set, so a processor that is
 * listed twice is counted once; processors outside the machine or outside the current affinity are
 * skipped with a warning, and a place left without any processor is dropped.
 *
 * @param [in] placelist  NUL terminated place list
 * @return KUPL_OK, or KUPL_ERROR when placelist is null or the syntax is invalid
 */
int kupl_parse_places(const char *placelist);

void kupl_process_places_affinity();

int kupl_places_init();

void kupl_places_fini();

#ifdef __cplusplus
}
#endif

#endif
