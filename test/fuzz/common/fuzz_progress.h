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
#ifndef KUPL_FUZZ_PROGRESS_H
#define KUPL_FUZZ_PROGRESS_H

#include <stddef.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include "secodeFuzz.h"

/*
 * Progress reporting for the fuzz targets.
 *
 * The iteration counter `fuzzi` is owned by Secodefuzz and is read on the thread which runs the fuzz loop, so
 * fuzz_progress_tick() has no data race and no helper thread is needed.
 *
 * On a terminal the progress is rewritten in place with '\r'; when stderr is a pipe or a file (CI logs) the
 * same line is printed at a coarser step so the log stays readable. The in-place line is erased when the case
 * finishes, so a completed case leaves only its done line behind.
 *
 * The state lives in the fuzz main: every binary calls FUZZ_PROGRESS_DEFINE_STATE() exactly once.
 */
extern int g_fuzz_progress_enabled;
extern int g_fuzz_progress_tty;
extern const char *g_fuzz_case_name;
extern size_t g_fuzz_case_index;
extern size_t g_fuzz_case_total;
extern long g_fuzz_iter_total;
extern long g_fuzz_progress_step;
extern long g_fuzz_last_iter;
extern long g_fuzz_last_ms;
extern int g_fuzz_progress_started;
extern struct timespec g_fuzz_progress_start;
extern struct timespec g_fuzz_progress_all_start;

#define FUZZ_PROGRESS_DEFINE_STATE()                    \
    int g_fuzz_progress_enabled = 0;                    \
    int g_fuzz_progress_tty = 0;                        \
    const char *g_fuzz_case_name = "";                  \
    size_t g_fuzz_case_index = 0;                       \
    size_t g_fuzz_case_total = 0;                       \
    long g_fuzz_iter_total = 0;                         \
    long g_fuzz_progress_step = 1;                      \
    long g_fuzz_last_iter = 0;                          \
    long g_fuzz_last_ms = 0;                            \
    int g_fuzz_progress_started = 0;                    \
    struct timespec g_fuzz_progress_start = {0, 0};     \
    struct timespec g_fuzz_progress_all_start = {0, 0}

/* Width of the in-place line: the padding overwrites what the previous shorter line left behind. */
#define FUZZ_PROGRESS_LINE_LEN 96

static inline long fuzz_progress_elapsed_ms(const struct timespec *start)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long)(now.tv_sec - start->tv_sec) * 1000L + (long)(now.tv_nsec - start->tv_nsec) / 1000000L;
}

static inline void fuzz_progress_init(int enabled)
{
    g_fuzz_progress_enabled = enabled;
    g_fuzz_progress_tty = enabled != 0 && isatty(fileno(stderr)) != 0;
    clock_gettime(CLOCK_MONOTONIC, &g_fuzz_progress_all_start);
}

static inline void fuzz_progress_case_begin(const char *name, size_t index, size_t total, long iter_total)
{
    if (g_fuzz_progress_enabled == 0) {
        return;
    }
    g_fuzz_case_name = name;
    g_fuzz_case_index = index;
    g_fuzz_case_total = total;
    g_fuzz_iter_total = iter_total;
    g_fuzz_last_iter = 0;
    g_fuzz_last_ms = 0;
    g_fuzz_progress_started = 0;
    /* 1% on a terminal, 5% when the line has to be a full log line */
    long pct_step = g_fuzz_progress_tty != 0 ? 100 : 20;
    g_fuzz_progress_step = iter_total > 0 ? iter_total / pct_step : 1;
    if (g_fuzz_progress_step < 1) {
        g_fuzz_progress_step = 1;
    }
    clock_gettime(CLOCK_MONOTONIC, &g_fuzz_progress_start);
}

static inline void fuzz_progress_tick(void)
{
    if (g_fuzz_progress_enabled == 0 || g_fuzz_iter_total <= 0) {
        return;
    }
    long cur = (long)fuzzi;
    long advance = cur - g_fuzz_last_iter;
    if (advance <= 0) {
        return;
    }
    /* Cheap gate first: a non-tty run only reads the clock when a line is about to be printed. */
    if (g_fuzz_progress_tty == 0 && advance < g_fuzz_progress_step) {
        return;
    }
    long elapsed = fuzz_progress_elapsed_ms(&g_fuzz_progress_start);
    if (g_fuzz_progress_tty != 0 && advance < g_fuzz_progress_step && elapsed - g_fuzz_last_ms < 200) {
        /* refresh at least every 1% or every 200ms, whichever comes first */
        return;
    }
    g_fuzz_last_iter = cur;
    g_fuzz_last_ms = elapsed;

    long pct = cur * 100 / g_fuzz_iter_total;
    if (pct > 100) {
        pct = 100;
    } else if (pct < 0) {
        pct = 0;
    }
    char line[FUZZ_PROGRESS_LINE_LEN];
    int n = snprintf(line, sizeof(line), "[fuzz] %zu/%zu %s iter=%ld/%ld (%ld%%) elapsed=%lds",
                     g_fuzz_case_index, g_fuzz_case_total, g_fuzz_case_name, cur, g_fuzz_iter_total, pct,
                     elapsed / 1000);
    if (n < 0) {
        return;
    }
    if (g_fuzz_progress_tty != 0) {
        fprintf(stderr, "\r%-*s", FUZZ_PROGRESS_LINE_LEN - 1, line);
        g_fuzz_progress_started = 1;
    } else {
        fprintf(stderr, "%s\n", line);
    }
    fflush(stderr);
}

static inline void fuzz_progress_case_end(void)
{
    if (g_fuzz_progress_enabled == 0) {
        return;
    }
    if (g_fuzz_progress_tty != 0 && g_fuzz_progress_started != 0) {
        /* erase the in-place line: a finished case leaves only the done line behind */
        fprintf(stderr, "\r%-*s\r", FUZZ_PROGRESS_LINE_LEN - 1, "");
    }
    long case_s = fuzz_progress_elapsed_ms(&g_fuzz_progress_start) / 1000;
    long all_s = fuzz_progress_elapsed_ms(&g_fuzz_progress_all_start) / 1000;
    fprintf(stderr, "[fuzz] done  %zu/%zu case=%s in %lds (total %lds)\n", g_fuzz_case_index, g_fuzz_case_total,
            g_fuzz_case_name, case_s, all_s);
    fflush(stderr);
    g_fuzz_progress_started = 0;
}

#endif
