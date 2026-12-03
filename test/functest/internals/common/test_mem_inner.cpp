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
#include "gtest/gtest.h"
#include "kupl.h"
#include "memory/mem/kupl_mem.h"

namespace {
int g_mem_task_runs = 0;

void mem_counting_task(void *)
{
    g_mem_task_runs++;
}
} // namespace

/*
 * kupl_queue_submit() cannot be made to fail on purpose from a test, so the fallback is covered through its
 * parameter: a rejected submit must run the task here, an accepted one must leave it to the queue.
 */
TEST(test_mem_inner, rejected_submit_runs_task_inline)
{
    auto queue = kupl_queue_create();
    ASSERT_NE(queue, nullptr);

    g_mem_task_runs = 0;
    kupl_mem_run_if_not_enqueued(queue, nullptr, mem_counting_task, KUPL_ERROR);
    EXPECT_EQ(g_mem_task_runs, 1);

    kupl_mem_run_if_not_enqueued(queue, nullptr, mem_counting_task, KUPL_OK);
    EXPECT_EQ(g_mem_task_runs, 1);

    kupl_queue_destroy(queue);
}
