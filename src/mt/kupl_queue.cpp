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

#include "kupl_queue.h"
#include <exception>
#include <map>
#include <vector>
#include "core/kupl_core.h"
#include "memory/mpool/kupl_mpool.h"
#include "dm/memcpy/kupl_memcpy.h"
#include "executor/kupl_executor_group.h"
#include "mt/kupl_event.h"
#include "mt/kupl_graph.h"
#include "mt/kupl_check.h"
#include "executor/kupl_executor_group.h"
#include "utils/sys/kupl_compiler.h"
#include "utils/debug/kupl_log.h"
#include "utils/thirdpart/sdma/sdma_module.h"

static std::map<int, kupl_queue_h> *g_queue_table = nullptr;
static std::mutex *g_queue_table_mutex = nullptr;
static std::unordered_map<uint64_t, kupl_egroup_h> *g_egroup_table = nullptr;
static std::mutex *g_egroup_table_mutex = nullptr;
constexpr auto BITS_IN_UINT32 = sizeof(uint32_t) * CHAR_BIT;

/**
 * @brief Map a logical queue index to the actual queue index with the current concurrency.
 *
 * The queues acquired by index keep their own index, the work submitted on them belongs to the actual queue, so
 * that the queues which share the same executor group are serialized by the last_event of one actual queue instead
 * of running concurrently.
 *
 * @param [in] logical_index    the index of the acquired queue
 * @return the actual queue index, KUPL_ASYNC_SYNC is returned as is
 */
static int kupl_queue_map_index(int logical_index)
{
    if (logical_index == KUPL_ASYNC_SYNC) {
        return KUPL_ASYNC_SYNC;
    }
    if (logical_index <= 0) {
        logical_index = 1;
    }
    int num_executors = kupl_get_num_executors_inner();
    int concurrency = kupl_get_kernel_concurrency_inner();
    if (concurrency <= 0) {
        concurrency = num_executors;
    }
    if (kupl_unlikely(num_executors <= 0 || concurrency <= 0)) {
        return 1;
    }
    int groups = num_executors / concurrency;
    if (groups <= 0) {
        groups = 1;
    }
    return ((logical_index - 1) % groups) + 1;
}

/**
 * @brief Get the actual queue of the given index.
 *
 * The actual queues are kept in the same table as the acquired queues, so an acquired queue with the same index is
 * reused and the lifecycle of all the queues stays in one place.
 *
 * @param [in] actual_index     the actual queue index
 * @param [in] create           create the actual queue when it does not exist yet
 * @return the actual queue, nullptr when it is missing and create is false, or on failure
 */
static kupl_queue_h kupl_queue_get_actual(int actual_index, bool create)
{
    if (kupl_unlikely(g_queue_table == nullptr || g_queue_table_mutex == nullptr)) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(*g_queue_table_mutex);
    auto it = g_queue_table->find(actual_index);
    if (it != g_queue_table->end()) {
        return it->second;
    }
    if (!create) {
        return nullptr;
    }

    kupl_queue_h queue = kupl_queue_create();
    if (kupl_unlikely(queue == nullptr)) {
        return nullptr;
    }
    queue->index = actual_index;
    queue->acquire = true;
    queue->sync = (actual_index == KUPL_ASYNC_SYNC);
    (*g_queue_table)[actual_index] = queue;
    return queue;
}

/**
 * @brief Map a queue acquired by index to the actual queue, only for the queues with queue->acquire.
 *
 * The callers check queue->acquire before the call to keep the non-acquire path free of it. The check here is the
 * fallback for a queue created by kupl_queue_create(): such a queue is not mapped, it is returned as is.
 *
 * @param [in] queue            the queue handle given by the caller
 * @return the actual queue, the queue itself when it is not acquired by index, nullptr on failure
 */
kupl_queue_t *kupl_queue_resolve(kupl_queue_t *queue)
{
    if (queue == nullptr || !queue->acquire) {
        return queue;
    }
    return kupl_queue_get_actual(kupl_queue_map_index(queue->index), true);
}

int kupl_get_queue_priority_range(int *least_priority, int *greatest_priority)
{
    KUPL_ENSURE_INITED(KUPL_ERROR);
    if (kupl_unlikely(least_priority == nullptr || greatest_priority == nullptr)) {
        return KUPL_ERROR;
    }
    *least_priority = KUPL_LEAST_PRIORITY;
    *greatest_priority = KUPL_GREATEST_PRIORITY;
    return KUPL_OK;
}

kupl_queue_t *kupl_queue_create_with_priority(int priority)
{
    KUPL_ENSURE_INITED(nullptr);
    if (kupl_unlikely(priority < KUPL_LEAST_PRIORITY || priority > KUPL_GREATEST_PRIORITY)) {
        kupl_warn("priority out of range");
        return nullptr;
    }
    kupl_queue_t *queue = kupl_queue_create();
    if (kupl_unlikely(queue == nullptr)) {
        kupl_warn("kupl out of memory");
        return nullptr;
    }

    queue->priority = priority;
    return queue;
}

kupl_queue_t *kupl_queue_create(void)
{
    KUPL_ENSURE_INITED(nullptr);
    kupl_queue_t *queue = (kupl_queue_t *)kupl_calloc(1, sizeof(kupl_queue_t));
    if (kupl_unlikely(queue == nullptr)) {
        kupl_warn("kupl out of memory");
        return nullptr;
    }
    queue->last_event = nullptr;
    queue->lock = kupl_lock_create(PTHREAD_SPINLOCK);
    if (kupl_unlikely(queue->lock == nullptr)) {
        goto err_queue;
    }
    queue->sdma_chn = kupl_sdma_get_next_chn();
    if (kupl_sdma_is_ready() && queue->sdma_chn == nullptr) {
        goto err_lock;
    }
    queue->req_set = new (std::nothrow) std::vector<kupl_sdma_request_h>();
    if (kupl_unlikely(queue->req_set == nullptr)) {
        goto err_lock;
    }
    /*
     * reserve() is the only operation of this function that can throw (std::bad_alloc), see
     * kupl_event_create_with_udata(). Convert it into the usual nullptr return through the ladder below.
     */
    try {
        (queue->req_set)->reserve(KUPL_RESERVE_SIZE);
    } catch (const std::exception &e) {
        kupl_error("queue req_set reserve failed: %s", e.what());
        goto err_req_set;
    } catch (...) {
        kupl_error("queue req_set reserve failed: unknown exception");
        goto err_req_set;
    }
    queue->priority = -1;
    queue->acquire = false;
    queue->sync = false;
    return queue;

err_req_set:
    delete queue->req_set;
    queue->req_set = nullptr;
err_lock:
    kupl_lock_cleanup(queue->lock);
err_queue:
    kupl_free_inner(queue);
    return nullptr;
}

/* Drain the events of the given queue object, the caller passes the queue which really holds them. */
static int kupl_queue_wait_inner(kupl_queue_t *queue);

/**
 * @brief Free the queue object, the pending events must be drained by the caller.
 */
static void kupl_queue_release(kupl_queue_t *queue)
{
    kupl_lock_cleanup(queue->lock);
    delete queue->req_set;
    kupl_free_inner(queue);
}

void kupl_queue_destroy(kupl_queue_t *queue)
{
    if (kupl_unlikely(queue == nullptr)) {
        return;
    }
    // Drain the work this handle represents before dropping it. The actual queue is only looked up here, destroying a
    // handle which has never been submitted must not create a queue. The wait must stay before the erase: for the
    // queue which is the actual queue itself, the lookup after the erase would skip the wait and free a queue which
    // still has pending events.
    kupl_queue_t *actual = queue;
    if (queue->acquire) {
        actual = kupl_queue_get_actual(kupl_queue_map_index(queue->index), false);
    }
    if (actual != nullptr && kupl_queue_wait_inner(actual) != KUPL_OK) {
        kupl_warn("queue destroy wait failed, index=%d", queue->index);
    }
    // kupl_queue_wait_event() and kupl_event_record() enqueue on the handle they are given, so an acquire handle may
    // still own events of its own even though the submitted work lives on the actual queue
    if (actual != queue && kupl_queue_wait_inner(queue) != KUPL_OK) {
        kupl_warn("queue destroy wait failed, index=%d", queue->index);
    }
    // remove only this handle from the table, the actual queues used by other handles are left to kupl_queue_fini()
    if (queue->acquire && g_queue_table != nullptr && g_queue_table_mutex != nullptr) {
        std::lock_guard<std::mutex> lock(*g_queue_table_mutex);
        auto it = g_queue_table->find(queue->index);
        if (it != g_queue_table->end() && it->second == queue) {
            g_queue_table->erase(it);
        }
    }
    kupl_queue_release(queue);
}

void kupl_wait_sdma_request_in_queue(void *args)
{
    kupl_queue_h queue = (kupl_queue_h)args;
    for (auto it = (*(queue->req_set)).begin(); it != (*(queue->req_set)).end();) {
        kupl_sdma_request_h req = *it;
        req->event->lock->lock(req->event->lock);
        if (req->flag) {
            req->flag = false;
            sdma_request_t *request = &req->request;
            kupl_sdma_wait_req(queue, request);
            kupl_event_set_status(req->event, KUPL_EVENT_STATUS_COMPLETE);
        }
        req->event->q_set->erase(remove(req->event->q_set->begin(), req->event->q_set->end(), queue),
                                 req->event->q_set->end());

        req->event->lock->unlock(req->event->lock);
        it = (*(queue->req_set)).erase(it);
    }
}

static int kupl_queue_wait_inner(kupl_queue_t *queue)
{
    int ret = KUPL_ERROR;
    kupl_task_h wait_task = nullptr;

    queue->lock->lock(queue->lock);
    if (queue->event_count != 0) {
        if (queue->last_event != nullptr) {
            wait_task = queue->last_event->task;
            kupl_task_ref(&wait_task->tb);
        }
    } else {
        kupl_wait_sdma_request_in_queue(queue);
    }
    queue->lock->unlock(queue->lock);

    if (wait_task != nullptr) {
        ret = kupl_task_wait(wait_task);
        kupl_task_cleanup(wait_task);
        return ret;
    }
    ret = KUPL_OK;
    return ret;
}

int kupl_queue_wait(kupl_queue_t *queue)
{
    if (kupl_unlikely(queue == nullptr)) {
        return KUPL_ERROR;
    }
    if (queue->acquire) {
        queue = kupl_queue_resolve(queue);
        if (kupl_unlikely(queue == nullptr)) {
            return KUPL_ERROR;
        }
    }
    return kupl_queue_wait_inner(queue);
}

void kupl_enqueue_event(kupl_queue_t *queue, kupl_event_t *event)
{
    if (kupl_unlikely(queue == nullptr)) {
        return;
    }
    queue->lock->lock(queue->lock);
    queue->event_count++;
    if (event->type != KUPL_EVENT_TYPE_KERNEL) {
        kupl_event_ref(event);
    }
    kupl_event_submit(event, queue->last_event);
    queue->last_event = event;
    queue->lock->unlock(queue->lock);
}

void kupl_dequeue_event(kupl_queue_t *queue, kupl_event_t *event)
{
    if (kupl_unlikely(queue == nullptr)) {
        return;
    }
    queue->lock->lock(queue->lock);
    queue->event_count--;
    kupl_event_set_status(event, KUPL_EVENT_STATUS_COMPLETE);
    kupl_event_deref(event);
    if (queue->last_event == event) {
        queue->last_event = nullptr;
    }
    queue->lock->unlock(queue->lock);
}

int kupl_queue_wait_event(kupl_queue_h queue, kupl_event_h wait_event)
{
    if (kupl_unlikely(queue == nullptr || wait_event == nullptr ||
                      kupl_event_query(wait_event) == KUPL_EVENT_STATUS_CREATED)) {
        return kupl_log_error_return(WARN, "queue_wait_event invalid params");
    }
    // The event is enqueued on the given queue and ordered after the work submitted on it. Only for a queue created
    // by kupl_queue_create(): the work submitted on a queue acquired by index lives on its actual queue, so an event
    // enqueued here is not ordered after it.
    kupl_event_t *event = kupl_event_create();
    if (event == nullptr) {
        return kupl_log_error_return(WARN, "queue_wait_event event create failed");
    }
    int ret = kupl_event_init_wait(event, queue, wait_event);
    if (kupl_unlikely(ret != KUPL_OK)) {
        kupl_error("queue_wait_event event init wait failed");
        goto out;
    }

    kupl_enqueue_event(queue, event);
    ret = kupl_task_wait(event->task);
    if (kupl_unlikely(ret != KUPL_OK)) {
        kupl_error("queue_wait_event task wait failed");
    }
out:
    kupl_event_destroy(event);
    return ret;
}

int kupl_queue_submit_request(kupl_queue_t *queue)
{
    if ((*(queue->req_set)).empty()) {
        return KUPL_OK;
    }
    kupl_event_t *event = kupl_event_create();
    if (kupl_unlikely(event == nullptr)) {
        return KUPL_ERROR;
    }
    uint64_t field_mask = queue->priority < 0 ? KUPL_TB_DESC_FIELD_NAME : KUPL_TB_DESC_FIELD_PRIORITY;
    int priority = queue->priority < 0 ? 0 : queue->priority;
    kupl_tb_desc_t tb_desc = {
        .field_mask = field_mask,
        .func = kupl_wait_sdma_request_in_queue,
        .args = queue,
        .name = "queue_request_wait",
        .priority = priority,
    };

    int ret = kupl_event_init(event, queue, &tb_desc, KUPL_EVENT_TYPE_KERNEL);
    if (kupl_likely(ret == KUPL_OK)) {
        queue->event_count++;
        kupl_event_ref(event);
        kupl_event_submit(event, queue->last_event); // event will destroy itself
        queue->last_event = event;
    } else {
        kupl_event_destroy(event);
    }
    return ret;
}

int kupl_queue_submit(kupl_queue_t *queue, kupl_queue_item_desc_t *desc)
{
    if (kupl_unlikely(queue == nullptr || desc == nullptr || desc->func == nullptr)) {
        return kupl_log_error_return(WARN, "queue submit with invalid params");
    }
    if ((desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_NAME) && desc->name == nullptr) {
        return kupl_log_error_return(WARN, "queue submit with invalid name");
    }
    // the acquired queue is a logical handle, the work is enqueued on the actual queue mapped with the concurrency
    kupl_queue_t *actual = queue;
    if (queue->acquire) {
        actual = kupl_queue_resolve(queue);
        if (kupl_unlikely(actual == nullptr)) {
            return kupl_log_error_return(ERROR, "queue submit actual queue is null");
        }
    }
    if (actual->sync) {
        desc->func(desc->args);
        return KUPL_OK;
    }

    actual->lock->lock(actual->lock);
    if (actual->event_count == 0) {
        if (kupl_unlikely(KUPL_OK != kupl_queue_submit_request(actual))) {
            actual->lock->unlock(actual->lock);
            return KUPL_ERROR;
        }
    }
    actual->lock->unlock(actual->lock);

    // event no need to destroy
    size_t udata_size = desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_ARGS_SIZE ? desc->args_size : 0;
    kupl_event_t *event = kupl_event_create_with_udata(kupl::udata_raw(udata_size));
    if (kupl_unlikely(event == nullptr)) {
        return KUPL_ERROR;
    }
    const char *name = desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_NAME ? desc->name : "auto";
    uint64_t field_mask = actual->priority < 0 ? KUPL_TB_DESC_FIELD_NAME :
                                                 KUPL_TB_DESC_FIELD_NAME | KUPL_TB_DESC_FIELD_PRIORITY;
    void *tb_args;
    if (desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_ARGS_SIZE) {
        memcpy(event->task->udata, desc->args, desc->args_size);
        tb_args = event->task->udata;
    } else {
        tb_args = desc->args;
    }

    kupl_tb_desc_t tb_desc = {
        .field_mask = field_mask,
        .func = desc->func,
        .args = tb_args,
        .name = name,
        .priority = actual->priority,
    };
    if ((desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_EGROUP) && (desc->egroup != nullptr)) {
        tb_desc.egroup = desc->egroup;
        tb_desc.executor_id = (int)kupl_egroup_master_eid(desc->egroup);
        tb_desc.field_mask |= KUPL_TB_DESC_FIELD_EGROUP;
        tb_desc.field_mask |= KUPL_TB_DESC_FIELD_EXECUTOR_ID;
    }

    if (queue->acquire) {
        tb_desc.egroup = kupl_queue_acquire_egroup(actual);
        if (kupl_unlikely(tb_desc.egroup == nullptr)) {
            kupl_event_destroy(event);
            kupl_error("kupl_queue_submit egroup set fail");
            return KUPL_ERROR;
        }
        tb_desc.executor_id = (int)kupl_egroup_master_eid(tb_desc.egroup);
        tb_desc.field_mask |= KUPL_TB_DESC_FIELD_EGROUP;
        tb_desc.field_mask |= KUPL_TB_DESC_FIELD_EXECUTOR_ID;
    }

    int ret = kupl_event_init(event, actual, &tb_desc, KUPL_EVENT_TYPE_KERNEL);
    if (kupl_likely(ret == KUPL_OK)) {
        kupl_enqueue_event(actual, event);
    } else {
        kupl_event_destroy(event);
    }
    return ret;
}

namespace kupl {
using kernel_type = std::function<void(const kupl_nd_range_t *)>;
struct kernel_data {
    kupl_nd_range_t range;
    kupl_egroup_h egroup;
    uint64_t field_mask;
    kernel_type func;
};

static void lambda_kernel(kupl_nd_range_t *nd_range, void *args, int tid, int tnum)
{
    (void)tid;
    (void)tnum;
    auto data = (kernel_data *)args;
    data->func(nd_range);
}

static void lambda_kernel_wrapper(void *args)
{
    auto data = (kernel_data *)args;
    kupl_parallel_for_desc_t desc;
    desc.field_mask = KUPL_PARALLEL_FOR_DESC_FIELD_DEFAULT;
    desc.range = &data->range;
    desc.egroup = data->egroup;
    desc.concurrency = KUPL_CONCURRENCY_DEFAULT;
    desc.policy = KUPL_LOOP_POLICY_TASK;
    kupl_parallel_for(&desc, lambda_kernel, data);
}

static int queue_submit_check(kupl_queue_kernel_desc_t *desc)
{
    // range
    auto range = desc->range;
    if (range == nullptr) {
        return KUPL_ERROR;
    }
    if (range->dim != 1) {
        return KUPL_ERROR;
    }
    if (kupl_check_range(range, KUPL_LOOP_POLICY_TASK) != KUPL_OK) {
        return KUPL_ERROR;
    }
    // egroup
    if (desc->egroup == nullptr) {
        return KUPL_ERROR;
    }
    if (kupl_egroup_get_cur_size(desc->egroup) <= 0) {
        return KUPL_ERROR;
    }
    // name
    if (desc->field_mask & KUPL_QUEUE_KERNEL_DESC_FIELD_NAME) {
        if (desc->name == nullptr) {
            return KUPL_ERROR;
        }
    }
    return KUPL_OK;
}

int queue_submit(kupl_queue_h queue, kupl_queue_kernel_desc_t *desc,
                 const std::function<void(const kupl_nd_range_t *)> &kernel)
{
    if (kupl_unlikely(queue == nullptr || desc == nullptr || kernel == nullptr)) {
        return kupl_log_error_return(WARN, "queue submit lambda with invalid params");
    }
    if (queue_submit_check(desc) != KUPL_OK) {
        return kupl_log_error_return(WARN, "queue submit lambda with invalid desc");
    }

    /* Copy the callable before the event is acquired: the copy may throw, the move below cannot. */
    kernel_type staged;
    try {
        staged = kernel;
    } catch (const std::exception &e) {
        kupl_error("queue submit kernel copy failed: %s", e.what());
        return KUPL_ERROR;
    } catch (...) {
        kupl_error("queue submit kernel copy failed: unknown exception");
        return KUPL_ERROR;
    }

    // event no need to destroy
    kupl_udata_spec_t spec = kupl::udata_spec<kernel_data>();
    kupl_event_t *event = kupl_event_create_with_udata(spec);
    if (kupl_unlikely(event == nullptr)) {
        return KUPL_ERROR;
    }

    /*
     * Aggregate initialization initializes every member at once: no implicit default constructor is required
     * (-Weffc++ rejects it) and no post-construction assignment is needed.
     */
    kernel_data *data = kupl::udata_init<kernel_data>(event->task->udata, spec, *desc->range, desc->egroup,
                                                      desc->field_mask, std::move(staged));

    const char *kernel_name = desc->field_mask & KUPL_QUEUE_KERNEL_DESC_FIELD_NAME ? desc->name : "auto";

    kupl_tb_desc_t tb_desc = {
        .field_mask = KUPL_TB_DESC_FIELD_NAME,
        .func = lambda_kernel_wrapper,
        .args = data,
        .name = kernel_name,
    };

    int ret = kupl_event_init(event, queue, &tb_desc, KUPL_EVENT_TYPE_KERNEL);
    if (kupl_unlikely(ret != KUPL_OK)) {
        kupl_event_destroy(event);
        return ret;
    }
    kupl_enqueue_event(queue, event);
    return KUPL_OK;
}

int queue_submit(kupl_queue_h queue, kupl_queue_item_desc_t *desc, const std::function<void(void)> &func)
{
    if (kupl_unlikely(queue == nullptr || desc == nullptr || func == nullptr)) {
        return kupl_log_error_return(WARN, "queue submit with invalid params");
    }
    if ((desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_NAME) && desc->name == nullptr) {
        return kupl_log_error_return(WARN, "queue submit with invalid name");
    }
    /* Copy the callable before the event is acquired: the copy may throw, the move below cannot. */
    lambda_func_type staged;
    try {
        staged = func;
    } catch (const std::exception &e) {
        kupl_error("queue submit item lambda copy failed: %s", e.what());
        return KUPL_ERROR;
    } catch (...) {
        kupl_error("queue submit item lambda copy failed: unknown exception");
        return KUPL_ERROR;
    }
    queue->lock->lock(queue->lock);
    if (queue->event_count == 0) {
        if (kupl_unlikely(KUPL_OK != kupl_queue_submit_request(queue))) {
            queue->lock->unlock(queue->lock);
            return KUPL_ERROR;
        }
    }
    queue->lock->unlock(queue->lock);

    // event no need to destroy
    kupl_udata_spec_t spec = kupl::udata_spec<lambda_func_data>();
    kupl_event_t *event = kupl_event_create_with_udata(spec);
    if (kupl_unlikely(event == nullptr)) {
        return KUPL_ERROR;
    }
    lambda_func_data *data = kupl::udata_init<lambda_func_data>(event->task->udata, spec, std::move(staged));
    const char *name = desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_NAME ? desc->name : "auto";
    uint64_t field_mask = queue->priority < 0 ? KUPL_TB_DESC_FIELD_NAME :
                                                KUPL_TB_DESC_FIELD_NAME | KUPL_TB_DESC_FIELD_PRIORITY;
    kupl_tb_desc_t tb_desc = {
        .field_mask = field_mask,
        .func = lambda_func,
        .args = data,
        .name = name,
        .priority = queue->priority,
    };

    if ((desc->field_mask & KUPL_QUEUE_ITEM_DESC_FIELD_EGROUP) && (desc->egroup != nullptr)) {
        tb_desc.egroup = desc->egroup;
        tb_desc.executor_id = (int)kupl_egroup_master_eid(desc->egroup);
        tb_desc.field_mask |= KUPL_TB_DESC_FIELD_EGROUP;
        tb_desc.field_mask |= KUPL_TB_DESC_FIELD_EXECUTOR_ID;
    }

    int ret = kupl_event_init(event, queue, &tb_desc, KUPL_EVENT_TYPE_KERNEL);
    if (kupl_likely(ret == KUPL_OK)) {
        kupl_enqueue_event(queue, event);
    } else {
        kupl_event_destroy(event);
    }
    return ret;
}

} // namespace kupl

kupl_queue_h kupl_queue_acquire(int index)
{
    KUPL_ENSURE_INITED(nullptr);
    std::lock_guard<std::mutex> lock(*g_queue_table_mutex);
    if (g_queue_table->find(index) != g_queue_table->end()) {
        return (*g_queue_table)[index];
    }

    kupl_queue_h queue = kupl_queue_create();
    if (kupl_likely(queue != nullptr)) {
        queue->index = index;
        queue->acquire = true;
        if (index == KUPL_ASYNC_SYNC) {
            queue->sync = true;
        }
        (*g_queue_table)[index] = queue;
    }
    return queue;
}

static uint64_t encode_egroup_key(int eid, int nth)
{
    return (static_cast<uint64_t>(static_cast<uint32_t>(eid)) << BITS_IN_UINT32) |
           static_cast<uint64_t>(static_cast<uint32_t>(nth));
}

kupl_egroup_h kupl_queue_acquire_egroup(kupl_queue_h queue)
{
    int nth = kupl_get_kernel_concurrency_inner();
    if (kupl_unlikely(nth <= 0)) {
        kupl_error("nth <= 0");
        return nullptr;
    }
    int groups = kupl_get_num_executors() / nth;
    if (kupl_unlikely(groups <= 0)) {
        kupl_error("groups <= 0");
        return nullptr;
    }
    // the queue is the actual queue of the caller, its index is in 1..groups
    int eid = (queue->index - 1) % groups * nth;
    std::lock_guard<std::mutex> lock(*g_egroup_table_mutex);
    uint64_t key = encode_egroup_key(eid, nth);
    if (g_egroup_table->find(key) != g_egroup_table->end()) {
        return (*g_egroup_table)[key];
    }
    static int exec[KUPL_EXECUTOR_ID_MAX];
    for (int i = 0; i < nth; i++) {
        exec[i] = i + eid;
    }
    auto egroup = kupl_egroup_create(exec, nth);
    if (kupl_likely(egroup != nullptr)) {
        (*g_egroup_table)[key] = egroup;
    }
    return egroup;
}

int kupl_queue_wait_all()
{
    // Same lazy initialization rule as the other public queue APIs: a program which never touched kupl gets a no-op
    // wait. A failed or already finished runtime has no queue to wait either, so KUPL_OK is returned in that case.
    KUPL_ENSURE_INITED(KUPL_OK);
    // The table is traversed in place (wait_all is not called concurrently with the other queue interfaces), so
    // kupl_queue_wait() may only insert into it here: erasing an entry would invalidate the iterator. The actual queue
    // created by kupl_queue_wait() is empty at that point, so waiting on it once more is harmless.
    int status = KUPL_OK;
    for (auto it = g_queue_table->begin(); it != g_queue_table->end(); ++it) {
        const auto &index = it->first;
        if (kupl_queue_wait(it->second) != KUPL_OK) {
            status = KUPL_ERROR;
            kupl_error("kupl_queue_wait failed, index=%d", index);
        }
    }
    return status;
}

int kupl_queue_init()
{
    g_queue_table = new (std::nothrow) std::map<int, kupl_queue_h>();
    g_queue_table_mutex = new (std::nothrow) std::mutex();
    g_egroup_table = new (std::nothrow) std::unordered_map<uint64_t, kupl_egroup_h>();
    g_egroup_table_mutex = new (std::nothrow) std::mutex();
    if (kupl_unlikely((g_queue_table == nullptr) || (g_queue_table_mutex == nullptr) || (g_egroup_table == nullptr) ||
                      (g_egroup_table_mutex == nullptr))) {
        goto error;
    }
    return KUPL_OK;
error:
    kupl_queue_fini();
    return KUPL_ERROR;
}

void kupl_queue_fini()
{
    if (g_egroup_table_mutex != nullptr) {
        delete g_egroup_table_mutex;
        g_egroup_table_mutex = nullptr;
    }
    if (g_egroup_table != nullptr) {
        for (auto &it : *g_egroup_table) {
            kupl_egroup_destroy(it.second);
        }
        delete g_egroup_table;
        g_egroup_table = nullptr;
    }
    if (g_queue_table != nullptr) {
        // drain the events of each queue object directly, kupl_queue_wait() would map the logical queue to an actual
        // queue and create it again while the runtime is being torn down
        for (auto &kv : *g_queue_table) {
            if (kv.second == nullptr) {
                continue;
            }
            (void)kupl_queue_wait_inner(kv.second);
            kupl_queue_release(kv.second);
        }
        delete g_queue_table;
        g_queue_table = nullptr;
    }
    if (g_queue_table_mutex != nullptr) {
        delete g_queue_table_mutex;
        g_queue_table_mutex = nullptr;
    }
}