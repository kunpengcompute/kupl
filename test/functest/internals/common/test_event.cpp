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
#include "mt/kupl_event.h"
#include "utils/lock/kupl_lock.h"

/*
 * The error path of kupl_event_create_with_udata() releases the acquired resources in reverse order, so a
 * partially initialized event never reaches kupl_event_deref(). These cases pin down the other half of the
 * contract: every cleanup helper must accept any initialization prefix without dereferencing a null member.
 */

/* The event itself was allocated, everything else failed. */
TEST(test_event_inner, remove_event_in_queue_uninitialized)
{
    kupl_event_t event{};
    kupl_remove_event_in_queue(&event);
    EXPECT_EQ(event.q_set, nullptr);
}

/* The lock was created, a later allocation failed: the queue set is still null. */
TEST(test_event_inner, remove_event_in_queue_without_q_set)
{
    kupl_event_t event{};
    event.lock = kupl_lock_create(PTHREAD_SPINLOCK);
    ASSERT_TRUE(event.lock != nullptr);

    kupl_remove_event_in_queue(&event);

    kupl_lock_cleanup(event.lock);
    event.lock = nullptr;
}

/* A null handle is rejected before touching any member. */
TEST(test_event_inner, remove_event_in_queue_null)
{
    kupl_remove_event_in_queue(nullptr);
}
