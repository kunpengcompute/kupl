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
#ifndef KUPL_MEM_H
#define KUPL_MEM_H

#include "kupl.h"

#ifdef __cplusplus
extern "C" {
#endif

int kupl_mem_init();

void kupl_mem_fini();

/*
 * Complete a queued mem operation.
 *
 * kupl_queue_submit() fails only before enqueueing the item, so a non-KUPL_OK submit_ret means the task
 * would never run and the operation would stay half done. The task is then executed here, after draining
 * the queue to keep it ordered after the work already queued on it.
 *
 * @param [in] queue        the queue the item was submitted to
 * @param [in] args         the task arguments, passed through to task as is
 * @param [in] task         the task that completes the operation
 * @param [in] submit_ret   the result of kupl_queue_submit()
 */
void kupl_mem_run_if_not_enqueued(kupl_queue_h queue, void *args, void (*task)(void *), int submit_ret);

#ifdef __cplusplus
}
#endif

#endif
