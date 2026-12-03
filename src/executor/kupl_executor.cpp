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
#include "kupl_executor.h"
#include <unistd.h>
#include <mutex>
#include <condition_variable>
#include <pthread.h>
#include "kupl.h"
#include "core/kupl_core.h"
#include "utils/debug/kupl_assert.h"
#include "backend/kupl_executor_backend.h"
#include "tools/profile/kupl_profile.h"
#include "executor/kupl_places.h"

static kupl_executor_t *g_executors = nullptr;
/* Frozen by kupl_executor_config_init() in the configuration phase. */
int g_planned_executor_count = 0;
/* Slots actually created, grown by kupl_executor_expand(). */
static int g_live_executor_count = 0;
static bool g_executor_need_wait = true;
static cpu_set_t g_executor_set;
static cpu_set_t g_executor_set_expand;
kupl_lock_t *g_executor_lock = nullptr;
static int g_kernel_concurrency = -1;
static thread_local int g_kernel_concurrency_local = -1;

typedef struct kupl_cv_mutex {
    kupl_cv_mutex() : m_mutex(), m_cv() {}
    void wakeup()
    {
        if (!g_executor_need_wait) {
            return;
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_finished = true;
        }
        m_cv.notify_one();
    }
    void wait()
    {
        if (!g_executor_need_wait) {
            return;
        }

        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [this] { return this->m_finished; });
        m_finished = false;
    }

    bool m_finished = false;
    std::mutex m_mutex;
    std::condition_variable m_cv;
} kupl_cv_mutex_t;

static kupl_cv_mutex_t *g_executor_cv = nullptr;

kupl_executor_t *kupl_executor_get_current_executor()
{
    int eid = kupl_get_global_executor_id();
    if (kupl_unlikely(eid == KUPL_EXECUTOR_DEFAULT || eid >= g_live_executor_count)) {
        return nullptr;
    }
    return &g_executors[eid];
}

void kupl_executor_set_current_tb(kupl_taskbase_t *tb)
{
    int eid = kupl_get_global_executor_id();
    if (kupl_unlikely(eid == KUPL_EXECUTOR_DEFAULT || eid >= g_live_executor_count)) {
        return;
    }
    g_executors[eid].exe.current_tb = tb;
}

kupl_taskbase_t *kupl_executor_get_current_tb()
{
    int eid = kupl_get_global_executor_id();
    if (kupl_unlikely(eid == KUPL_EXECUTOR_DEFAULT || eid >= g_live_executor_count)) {
        return nullptr;
    }
    return g_executors[eid].exe.current_tb;
}

void kupl_executor_set_pf_ult(kupl_ult_h ult, int geid)
{
    if (kupl_unlikely(geid == KUPL_EXECUTOR_DEFAULT || geid >= g_live_executor_count)) {
        return;
    }
    g_executors[geid].exe.ult = ult;
}

kupl_ult_h kupl_executor_get_pf_ult()
{
    int eid = kupl_get_global_executor_id();
    if (kupl_unlikely(eid == KUPL_EXECUTOR_DEFAULT || eid >= g_live_executor_count)) {
        return nullptr;
    }
    return g_executors[eid].exe.ult;
}

void kupl_executor_set_place_id(int place_id, int geid)
{
    if (kupl_unlikely(geid == KUPL_EXECUTOR_DEFAULT || geid >= g_live_executor_count)) {
        return;
    }
    if (kupl_unlikely(place_id >= kupl_get_num_places())) {
        g_executors[geid].exe.place_id = KUPL_PLACES_DEFAULT;
        return;
    }
    g_executors[geid].exe.place_id = place_id;
}

int kupl_executor_get_place_id(int geid)
{
    if (kupl_unlikely(geid == KUPL_EXECUTOR_DEFAULT || geid >= g_live_executor_count)) {
        return KUPL_PLACES_DEFAULT;
    }
    return g_executors[geid].exe.place_id;
}

int kupl_get_num_executors()
{
    KUPL_ENSURE_INITED(KUPL_ERROR);
    return kupl_get_num_executors_inner();
}

int kupl_executor_expand()
{
    if (kupl_unlikely(g_live_executor_count >= CPU_SETSIZE)) {
        return KUPL_ERROR;
    }
    kupl_executor_base_t *executor = nullptr;
    executor = &g_executors[g_live_executor_count].exe;
    executor->lock = kupl_lock_create(TICKET_ARRAY_LOCK);
    if (executor->lock == nullptr) {
        return KUPL_ERROR;
    }
    executor->executor_id = g_live_executor_count;
    executor->place_id = KUPL_PLACES_DEFAULT;
    executor->stop = true;
    executor->current_tb = nullptr;
    executor->is_master_executor = true;
    executor->sched = kupl_get_global_sched_expand();
    CPU_SET(executor->executor_id, &g_executor_set_expand);
    g_live_executor_count++;
    kupl_executor_enable(executor->executor_id);
    kupl_set_global_executor_id(executor->executor_id);
    return KUPL_OK;
}

int kupl_get_executor_num()
{
    /* Threads which are already bound to an executor can answer without touching the initialization state. */
    int eid = kupl_get_global_executor_id();
    if (kupl_likely(eid != KUPL_EXECUTOR_DEFAULT)) {
        if (kupl_unlikely(eid >= g_live_executor_count)) {
            return KUPL_EXECUTOR_DEFAULT;
        }
        return eid;
    }

    KUPL_ENSURE_INITED(KUPL_ERROR);
    g_executor_lock->lock(g_executor_lock);
    int ret = kupl_sched_expand();
    if (ret == KUPL_ERROR) {
        goto out;
    }
    ret = kupl_memory_expand();
    if (ret == KUPL_ERROR) {
        goto mem_err;
    }
    ret = kupl_executor_expand();
    if (ret == KUPL_ERROR) {
        goto exec_err;
    }
    goto out;
exec_err:
    kupl_memory_expand_fini();
mem_err:
    kupl_sched_expand_fini();
out:
    g_executor_lock->unlock(g_executor_lock);
    eid = kupl_get_global_executor_id();
    if (kupl_unlikely(eid == KUPL_EXECUTOR_DEFAULT || eid >= g_live_executor_count)) {
        return KUPL_EXECUTOR_DEFAULT;
    }
    return eid;
}

cpu_set_t *kupl_get_global_executor_set()
{
    if (kupl_is_expand_executor()) {
        return &g_executor_set_expand;
    } else {
        return &g_executor_set;
    }
}

bool kupl_is_expand_executor()
{
    int eid = kupl_get_executor_num();
    /* Before the configuration phase planned is 0; guard explicitly instead of relying on a negative eid. */
    if (g_planned_executor_count > 0 && eid >= g_planned_executor_count) {
        return true;
    } else {
        return false;
    }
}

int kupl_get_local_executor_num(int eid)
{
    if (eid >= g_planned_executor_count) {
        return eid - g_planned_executor_count;
    }
    return eid;
}

int kupl_executor_config_init()
{
    int count = kupl_config_get_value(KUPL_EXECUTOR_COUNT);
    g_planned_executor_count = (count == 0) ? kupl_get_num_places() : count;
    /* The planned count sizes g_executors[] and the executor cpu_set_t, both bounded by CPU_SETSIZE. */
    if (kupl_unlikely(g_planned_executor_count <= 0 || g_planned_executor_count > CPU_SETSIZE)) {
        return kupl_log_error_return(ERROR, "invalid executor count %d", g_planned_executor_count);
    }
    return KUPL_OK;
}

int kupl_executor_init()
{
    /* The count is resolved by kupl_executor_config_init() right after places init. */
    kupl_assertv(g_planned_executor_count > 0, "executor config phase was skipped");
    kupl_backend_type_select();
    int kernel_concurreny = kupl_config_get_value(KUPL_KERNEL_CONCURRENCY);
    if (kernel_concurreny != 0) {
        g_kernel_concurrency = kernel_concurreny;
    }

    g_live_executor_count = g_planned_executor_count;

    g_executors = (kupl_executor_t *)kupl_calloc(static_cast<size_t>(CPU_SETSIZE), sizeof(kupl_executor_t));
    if (kupl_unlikely(g_executors == nullptr)) {
        return KUPL_ERROR;
    }
    kupl_executor_base_t *executor = nullptr;

    /* get executor wait policy */
    std::string wait_policy = kupl_config_get_value_str(KUPL_EXECUTOR_WAIT_POLICY);
    g_executor_need_wait = (wait_policy == "passive");
    g_executor_cv = new (std::nothrow) kupl_cv_mutex[static_cast<size_t>(CPU_SETSIZE)];
    if (kupl_unlikely(g_executor_cv == nullptr)) {
        goto err;
    }

    /* initialize the planned executors */
    for (int i = 0; i < g_planned_executor_count; ++i) {
        executor = &g_executors[i].exe;
        executor->lock = kupl_lock_create(TICKET_ARRAY_LOCK);
        if (executor->lock == nullptr) {
            goto err;
        }
        executor->executor_id = i;
        executor->place_id = KUPL_EXECUTOR_DEFAULT;
        executor->stop = true;
        executor->current_tb = nullptr;
        executor->is_master_executor = false;
        executor->sched = kupl_get_global_sched();
    }
    g_executor_lock = kupl_lock_create(PTHREAD_SPINLOCK);
    if (g_executor_lock == nullptr) {
        goto err;
    }

    kupl_apply_proc_bind();

    return KUPL_OK;

err:
    kupl_executor_fini();
    return kupl_log_error_return(ERROR, "kupl executor init failed");
}

void kupl_executor_fini()
{
    if (g_executors == nullptr) {
        return;
    }
    kupl_lock_cleanup(g_executor_lock);

    /* finalize the executors */
    for (int i = 0; i < g_live_executor_count; ++i) {
        kupl_executor_base_t *executor = &g_executors[i].exe;
        kupl_lock_cleanup(executor->lock);
        executor->stop = true;
    }

    if (g_executor_cv != nullptr) {
        delete[] g_executor_cv;
        g_executor_cv = nullptr;
    }

    kupl_safe_free(g_executors);
    g_live_executor_count = 0;
}

int kupl_executor_start()
{
    kupl_assertv(g_live_executor_count == g_planned_executor_count,
                 "executor_start must run before any executor expand");
    int ret = kupl_set_executor_core_mapping();
    if (kupl_unlikely(ret != KUPL_OK)) {
        return kupl_log_error_return(ERROR, "failed to start executor: kupl_set_executor_core_mapping failed");
    }

    for (int i = 0; i < g_planned_executor_count; ++i) {
        kupl_executor_base_t *executor = &g_executors[i].exe;
        executor->executor_id = i;
        kupl_executor_enable(executor->executor_id);
        if (i == 0) {
            executor->is_master_executor = true;
            kupl_set_global_executor_id(executor->executor_id);
            kupl_set_affinity(executor->place_id);
        } else {
            if (kupl_unlikely(kupl_backend_init(executor) != 0)) {
                kupl_executor_stop();
                return KUPL_ERROR;
            }
        }
    }

    CPU_ZERO(&g_executor_set);
    for (int j = 0; j < g_planned_executor_count; ++j) {
        CPU_SET(j, &g_executor_set);
    }
    CPU_ZERO(&g_executor_set_expand);

    return KUPL_OK;
}

void kupl_executor_stop()
{
    /*
     * When the initialization is failing, the executor threads may be blocked in kupl::Init::Ensure() waiting for
     * the initializing thread. Release them before joining, otherwise kupl_executor_stop() deadlocks.
     */
    if (!kupl::Init::IsReady()) {
        kupl::Init::Cancel();
    }

    for (int i = 0; i < g_live_executor_count; ++i) {
        kupl_executor_base_t *executor = &g_executors[i].exe;
        if (executor->thread_id != 0) {
            kupl_executor_disable(i);
            g_executor_cv[i].wakeup();
            kupl_backend_fini(executor);
            executor->thread_id = 0;
        }
    }
}

void kupl_executor_enable(int executor_id)
{
    if (executor_id < 0 || executor_id >= g_live_executor_count) {
        return;
    }

    g_executors[executor_id].exe.stop = false;
}

void kupl_executor_disable(int executor_id)
{
    if (executor_id < 0 || executor_id >= g_live_executor_count) {
        return;
    }

    g_executors[executor_id].exe.stop = true;
}

void kupl_set_kernel_concurrency(int num)
{
    KUPL_ENSURE_INITED_VOID();
    if (num < 1 || num > kupl_get_num_executors()) {
        kupl_warn("number of threads out of the 1..kupl_get_num_executors() range,"
                  " so set the number to kupl_get_num_executors().");
        g_kernel_concurrency = kupl_get_num_executors();
        return;
    }
    g_kernel_concurrency = num;
}

int kupl_get_kernel_concurrency_inner(void)
{
    KUPL_ENSURE_INITED(KUPL_ERROR);
    if (g_kernel_concurrency_local != -1) {
        return g_kernel_concurrency_local;
    }
    if (g_kernel_concurrency != -1) {
        return g_kernel_concurrency;
    }
    return kupl_get_num_executors();
}

int kupl_get_max_concurrency(void)
{
    if (!kupl::Init::IsReady()) {
        kupl_config_load();
        int config_count = kupl_config_get_value(KUPL_EXECUTOR_COUNT);
        int pu_conf = static_cast<int>(sysconf(_SC_NPROCESSORS_CONF));
        cpu_set_t set;
        CPU_ZERO(&set);
        pthread_getaffinity_np(pthread_self(), sizeof(set), &set);
        int affinity = 0;
        for (int i = 0; i < pu_conf; ++i) {
            if (CPU_ISSET(i, &set)) {
                affinity++;
            }
        }
        int count = config_count == 0 ? pu_conf : config_count;
        if (pu_conf < count) {
            count = pu_conf;
        }
        if (affinity < count) {
            count = affinity;
        }
        return count > 0 ? count : 1;
    }
    if (kupl_in_parallel()) {
        return 1;
    }
    return kupl_get_kernel_concurrency_inner();
}

void kupl_set_kernel_concurrency_local(int num)
{
    KUPL_ENSURE_INITED_VOID();
    if (num < 1 || num > kupl_get_num_executors()) {
        kupl_warn("number of threads out of the 1..kupl_get_num_executors() range,"
                  " so set the number to kupl_get_num_executors().");
        g_kernel_concurrency_local = kupl_get_num_executors();
        return;
    }
    g_kernel_concurrency_local = num;
}

int kupl_get_kernel_concurrency_local(void)
{
    KUPL_ENSURE_INITED(KUPL_ERROR);
    if (g_kernel_concurrency_local != -1) {
        return g_kernel_concurrency_local;
    }
    return kupl_get_num_executors();
}
