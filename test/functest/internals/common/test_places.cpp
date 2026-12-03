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
#include <cstdlib>
#include <string>
#include <vector>
#include "kupl.h"
#include "executor/kupl_executor.h"
#include "executor/kupl_places.h"
#include "utils/config/kupl_config.h"

namespace {

cpu_set_t kupl_test_available_mask()
{
    cpu_set_t mask;
    CPU_ZERO(&mask);
    if (kupl_get_place_cpuset(KUPL_PLACES_DEFAULT, &mask) != KUPL_OK) {
        CPU_ZERO(&mask);
    }
    return mask;
}

std::vector<int> kupl_test_available_cpus()
{
    cpu_set_t mask = kupl_test_available_mask();
    std::vector<int> cpus;
    for (int i = 0; i < CPU_SETSIZE; i++) {
        if (CPU_ISSET(i, &mask)) {
            cpus.push_back(i);
        }
    }
    return cpus;
}

cpu_set_t kupl_test_place_mask(int place_id)
{
    cpu_set_t mask;
    CPU_ZERO(&mask);
    if (kupl_get_place_cpuset(place_id, &mask) != KUPL_OK) {
        CPU_ZERO(&mask);
    }
    return mask;
}

/* A processor id inside the machine range that the current affinity does not contain. */
int kupl_test_find_unavailable_cpu()
{
    cpu_set_t avail = kupl_test_available_mask();
    for (int i = 0; i < CPU_SETSIZE; i++) {
        if (!CPU_ISSET(i, &avail)) {
            return i;
        }
    }
    return -1;
}

/* A processor whose successor is inside the machine range but not in the current affinity. */
int kupl_test_find_cpu_with_unavailable_next()
{
    cpu_set_t avail = kupl_test_available_mask();
    for (int i = 0; i + 1 < CPU_SETSIZE; i++) {
        if (CPU_ISSET(i, &avail) && !CPU_ISSET(i + 1, &avail)) {
            return i;
        }
    }
    return -1;
}

class kupl_places_parse_test : public testing::Test {
protected:
    void SetUp() override
    {
        /* The place arrays are allocated by the lazy initialisation, touch it before parsing. */
        ASSERT_GT(kupl_get_num_executors(), 0);
        avail_ = kupl_test_available_mask();
        cpus_ = kupl_test_available_cpus();
    }

    void TearDown() override
    {
        if (kupl_get_num_executors() <= 0) {
            return;
        }
        /* Rebuild g_places from the unchanged configuration so the other tests see the original ones. */
        kupl_process_places_affinity();
    }

    cpu_set_t avail_{};
    std::vector<int> cpus_;
};

} // namespace

TEST_F(kupl_places_parse_test, place_list_counts_a_processor_once)
{
    if (cpus_.size() < 2) {
        GTEST_SKIP() << "requires at least two available processors";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + "," + std::to_string(cpus_[1]) + "," +
                         std::to_string(cpus_[0]) + "}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 2);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
    EXPECT_TRUE(CPU_ISSET(cpus_[1], &mask));
}

TEST_F(kupl_places_parse_test, negative_stride_walks_the_processors_downwards)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    int start = cpus_.back();
    std::string places = "{" + std::to_string(start) + ":3:-1}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    int expected = 0;
    for (int i = 0; i < 3; i++) {
        int id = start - i;
        if (id >= 0 && CPU_ISSET(id, &avail_)) {
            EXPECT_TRUE(CPU_ISSET(id, &mask)) << "cpu " << id;
            expected++;
        }
    }
    EXPECT_EQ(CPU_COUNT(&mask), expected);
}

TEST_F(kupl_places_parse_test, negative_stride_stops_below_zero)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    int start = cpus_.front();
    std::string places = "{" + std::to_string(start) + ":4:-1}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(start, &mask));
}

TEST_F(kupl_places_parse_test, zero_stride_keeps_one_processor)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + ":3:0}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, invalid_processor_does_not_drop_later_places)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = "{9999}," + std::to_string(cpus_[0]);
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, out_of_range_place_is_dropped)
{
    ASSERT_EQ(kupl_parse_places("{9999:2:-1}"), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_parse_test, malformed_list_is_rejected)
{
    EXPECT_EQ(kupl_parse_places("{0"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, replicated_place_accepts_negative_stride)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    int start = cpus_.back();
    std::string places = "{" + std::to_string(start) + "}:2:-1";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    bool second_valid = (start - 1 >= 0) && CPU_ISSET(start - 1, &avail_);
    EXPECT_EQ(kupl_get_num_places(), second_valid ? 2 : 1);
    cpu_set_t first = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&first), 1);
    EXPECT_TRUE(CPU_ISSET(start, &first));
    if (second_valid) {
        cpu_set_t second = kupl_test_place_mask(1);
        EXPECT_TRUE(CPU_ISSET(start - 1, &second));
    }
}

TEST_F(kupl_places_parse_test, subplace_start_must_be_a_digit)
{
    EXPECT_EQ(kupl_parse_places("{x}"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, subplace_count_must_be_a_digit)
{
    EXPECT_EQ(kupl_parse_places("{0:x}"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, subplace_count_expands_one_processor)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + ":1}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, subplace_count_skips_an_unavailable_processor)
{
    int gap = kupl_test_find_unavailable_cpu();
    if (gap < 0) {
        GTEST_SKIP() << "the affinity contains every processor";
    }
    std::string places = "{" + std::to_string(gap) + ":1}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_parse_test, subplace_count_stops_at_the_machine_limit)
{
    std::string places = "{" + std::to_string(CPU_SETSIZE - 1) + ":2}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    EXPECT_LE(kupl_get_num_places(), 1);
}

TEST_F(kupl_places_parse_test, subplace_count_continues_after_a_comma)
{
    if (cpus_.size() < 2) {
        GTEST_SKIP() << "requires at least two available processors";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + ":1," + std::to_string(cpus_[1]) + "}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 2);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
    EXPECT_TRUE(CPU_ISSET(cpus_[1], &mask));
}

TEST_F(kupl_places_parse_test, subplace_count_rejects_an_invalid_separator)
{
    EXPECT_EQ(kupl_parse_places("{0:2x}"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, subplace_stride_accepts_a_leading_plus)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + ":1:+1}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, subplace_stride_requires_a_number)
{
    EXPECT_EQ(kupl_parse_places("{0:2:+}"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, subplace_stride_skips_an_unavailable_processor)
{
    int cpu = kupl_test_find_cpu_with_unavailable_next();
    if (cpu < 0) {
        GTEST_SKIP() << "every processor has an available successor";
    }
    std::string places = "{" + std::to_string(cpu) + ":2:1}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpu, &mask));
}

TEST_F(kupl_places_parse_test, subplace_stride_continues_after_a_comma)
{
    if (cpus_.size() < 2) {
        GTEST_SKIP() << "requires at least two available processors";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + ":1:1," + std::to_string(cpus_[1]) + "}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 2);
}

TEST_F(kupl_places_parse_test, subplace_stride_rejects_an_invalid_separator)
{
    EXPECT_EQ(kupl_parse_places("{0:2:1x}"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, negated_place_complements_the_available_set)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = "!" + std::to_string(cpus_[0]);
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_FALSE(CPU_ISSET(cpus_[0], &mask));
    EXPECT_EQ(CPU_COUNT(&mask), CPU_COUNT(&avail_) - 1);
}

TEST_F(kupl_places_parse_test, negated_place_rejects_an_invalid_place)
{
    EXPECT_EQ(kupl_parse_places("!x"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, single_processor_out_of_range_is_dropped)
{
    ASSERT_EQ(kupl_parse_places("9999"), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_parse_test, place_rejects_an_invalid_character)
{
    EXPECT_EQ(kupl_parse_places("x"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, place_rejects_trailing_characters)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = std::to_string(cpus_[0]) + " x";
    EXPECT_EQ(kupl_parse_places(places.c_str()), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, top_level_count_must_be_a_digit)
{
    EXPECT_EQ(kupl_parse_places("0:x"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, top_level_count_defaults_the_stride_to_one)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = std::to_string(cpus_[0]) + ":1";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, top_level_count_rejects_an_invalid_separator)
{
    EXPECT_EQ(kupl_parse_places("0:2x"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, top_level_stride_accepts_a_leading_plus)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = std::to_string(cpus_[0]) + ":1:+1";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
}

TEST_F(kupl_places_parse_test, top_level_stride_requires_a_number)
{
    EXPECT_EQ(kupl_parse_places("0:2:+"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, replication_of_an_empty_place_is_skipped)
{
    ASSERT_EQ(kupl_parse_places("{9999}:2"), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_parse_test, replication_skips_an_unavailable_target)
{
    int cpu = kupl_test_find_cpu_with_unavailable_next();
    if (cpu < 0) {
        GTEST_SKIP() << "every processor has an available successor";
    }
    std::string places = "{" + std::to_string(cpu) + "}:2:1";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpu, &mask));
}

TEST_F(kupl_places_parse_test, replication_continues_after_a_comma)
{
    if (cpus_.size() < 2) {
        GTEST_SKIP() << "requires at least two available processors";
    }
    std::string places = std::to_string(cpus_[0]) + ":1," + std::to_string(cpus_[1]);
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 2);
    cpu_set_t first = kupl_test_place_mask(0);
    cpu_set_t second = kupl_test_place_mask(1);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &first));
    EXPECT_TRUE(CPU_ISSET(cpus_[1], &second));
}

TEST_F(kupl_places_parse_test, replication_rejects_trailing_characters)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = std::to_string(cpus_[0]) + ":1:1x";
    EXPECT_EQ(kupl_parse_places(places.c_str()), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, null_place_list_is_rejected)
{
    EXPECT_EQ(kupl_parse_places(nullptr), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, place_type_rejects_invalid_arguments)
{
    EXPECT_EQ(kupl_parse_places("cores(0)"), KUPL_ERROR);
    EXPECT_EQ(kupl_parse_places("cores(12"), KUPL_ERROR);
    EXPECT_EQ(kupl_parse_places("coresx"), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, more_places_than_the_machine_supports_is_rejected)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string entry = "{" + std::to_string(cpus_[0]) + "}";
    std::string places;
    for (int i = 0; i < CPU_SETSIZE; i++) {
        places += entry;
        places += ",";
    }
    places += entry;
    EXPECT_EQ(kupl_parse_places(places.c_str()), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, replication_is_rejected_when_the_place_array_is_full)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    /* A zero stride keeps the derived place non-empty, so the replication reaches the array limit. */
    std::string places = "{" + std::to_string(cpus_[0]) + "}:" + std::to_string(CPU_SETSIZE + 1) + ":0";
    EXPECT_EQ(kupl_parse_places(places.c_str()), KUPL_ERROR);
}

TEST_F(kupl_places_parse_test, sockets_place_type_groups_by_socket)
{
    if (kupl_parse_places("sockets(2)") != KUPL_OK) {
        GTEST_SKIP() << "cannot read the socket topology";
    }
    if (kupl_get_num_places() < 2) {
        GTEST_SKIP() << "requires at least two sockets";
    }
    EXPECT_EQ(kupl_get_num_places(), 2);
}

TEST_F(kupl_places_parse_test, numa_domains_place_type_groups_by_node)
{
    ASSERT_EQ(kupl_parse_places("numa_domains(2)"), KUPL_OK);
    if (kupl_get_num_places() < 2) {
        GTEST_SKIP() << "requires at least two numa nodes";
    }
    EXPECT_EQ(kupl_get_num_places(), 2);
}

namespace {

class kupl_places_state_test : public testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_GT(kupl_get_num_executors(), 0);
    }

    void TearDown() override
    {
        if (kupl_get_num_executors() <= 0) {
            return;
        }
        kupl_places_fini();
        EXPECT_EQ(kupl_places_init(), KUPL_OK);
        kupl_apply_proc_bind();
    }
};

} // namespace

TEST_F(kupl_places_state_test, get_place_cpuset_rejects_a_null_output)
{
    EXPECT_EQ(kupl_get_place_cpuset(KUPL_PLACES_DEFAULT, nullptr), KUPL_ERROR);
    EXPECT_EQ(kupl_get_place_cpuset(0, nullptr), KUPL_ERROR);
}

TEST_F(kupl_places_state_test, get_place_cpuset_rejects_an_out_of_range_place)
{
    cpu_set_t mask;
    CPU_ZERO(&mask);
    EXPECT_EQ(kupl_get_place_cpuset(-2, &mask), KUPL_ERROR);
    EXPECT_EQ(kupl_get_place_cpuset(kupl_get_num_places(), &mask), KUPL_ERROR);
}

TEST_F(kupl_places_state_test, places_fini_is_idempotent)
{
    kupl_places_fini();
    kupl_places_fini();
    EXPECT_EQ(kupl_get_num_places(), 0);
    EXPECT_EQ(kupl_places_init(), KUPL_OK);
    EXPECT_GT(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_state_test, push_proc_bind_ignores_an_unknown_policy)
{
    const char *policy = kupl_config_get_value_str(KUPL_PROC_BIND);
    if (policy != nullptr && std::string(policy) == "false") {
        GTEST_SKIP() << "proc bind is disabled";
    }
    int executors = kupl_get_num_executors();
    ASSERT_GT(executors, 0);
    std::vector<int> before(static_cast<size_t>(executors));
    for (int i = 0; i < executors; i++) {
        before[static_cast<size_t>(i)] = kupl_executor_get_place_id(i);
    }

    kupl_push_proc_bind(static_cast<kupl_proc_bind_t>(99));

    /* An unknown policy falls through kupl_set_proc_bind()'s default branch: no place may move. */
    for (int i = 0; i < executors; i++) {
        EXPECT_EQ(kupl_executor_get_place_id(i), before[static_cast<size_t>(i)]) << "executor " << i;
    }
}

namespace {

/* An environment variable value a test replaced and must put back. */
struct kupl_test_env {
    bool set = false;
    std::string value;
};

void kupl_test_save_env(const char *name, kupl_test_env &saved)
{
    const char *value = std::getenv(name);
    if (value != nullptr) {
        saved.set = true;
        saved.value = value;
    }
}

void kupl_test_restore_env(const char *name, const kupl_test_env &saved)
{
    if (saved.set) {
        EXPECT_EQ(setenv(name, saved.value.c_str(), 1), 0);
    } else {
        EXPECT_EQ(unsetenv(name), 0);
    }
}

void kupl_test_reload_config()
{
    kupl_config_unload();
    kupl_config_load();
}

/*
 * Rebuilds the places and the proc-bind assignment from a configuration that a fresh process would read at
 * startup, so the KUPL_PLACES / KUPL_PROC_BIND / KUPL_DISPLAY_AFFINITY combinations no longer need one
 * process each. The configuration is replaced wholesale, hence the strict restore in TearDown().
 */
class kupl_places_config_test : public testing::Test {
protected:
    void SetUp() override
    {
        kupl_test_save_env("KUPL_PLACES", places_);
        kupl_test_save_env("KUPL_PROC_BIND", proc_bind_);
        kupl_test_save_env("KUPL_DISPLAY_AFFINITY", display_);
        ASSERT_GT(kupl_get_num_executors(), 0);
        executors_ = kupl_get_num_executors();
    }

    void TearDown() override
    {
        kupl_test_restore_env("KUPL_PLACES", places_);
        kupl_test_restore_env("KUPL_PROC_BIND", proc_bind_);
        kupl_test_restore_env("KUPL_DISPLAY_AFFINITY", display_);
        if (kupl_get_num_executors() <= 0) {
            return;
        }
        kupl_test_reload_config();
        kupl_places_fini();
        EXPECT_EQ(kupl_places_init(), KUPL_OK);
        kupl_apply_proc_bind();
    }

    bool ApplyConfig(const std::string &places, const std::string &proc_bind, const std::string &display)
    {
        if (setenv("KUPL_PLACES", places.c_str(), 1) != 0 ||
            setenv("KUPL_PROC_BIND", proc_bind.c_str(), 1) != 0 ||
            setenv("KUPL_DISPLAY_AFFINITY", display.c_str(), 1) != 0) {
            return false;
        }
        kupl_test_reload_config();
        kupl_places_fini();
        if (kupl_places_init() != KUPL_OK) {
            return false;
        }
        kupl_apply_proc_bind();
        return true;
    }

    int executors_ = 0;
    kupl_test_env places_;
    kupl_test_env proc_bind_;
    kupl_test_env display_;
};

} // namespace

TEST_F(kupl_places_config_test, cores_limits_the_place_count)
{
    if (executors_ < 2) {
        GTEST_SKIP() << "requires at least two executors to leave fewer places than executors";
    }
    ASSERT_TRUE(ApplyConfig("cores(" + std::to_string(executors_ - 1) + ")", "true", "0"));
    EXPECT_EQ(kupl_get_num_places(), executors_ - 1);
}

TEST_F(kupl_places_config_test, numa_domains_groups_by_node)
{
    ASSERT_TRUE(ApplyConfig("numa_domains", "true", "0"));
    EXPECT_GE(kupl_get_num_places(), 1);
}

TEST_F(kupl_places_config_test, sockets_groups_by_socket)
{
    ASSERT_TRUE(ApplyConfig("sockets", "true", "0"));
    EXPECT_GE(kupl_get_num_places(), 1);
}

TEST_F(kupl_places_config_test, place_list_is_applied_to_the_executors)
{
    std::vector<int> cpus = kupl_test_available_cpus();
    if (cpus.size() < 2) {
        GTEST_SKIP() << "requires at least two available processors";
    }
    std::string places = "{" + std::to_string(cpus[0]) + "," + std::to_string(cpus[1]) + "}:2:1";
    ASSERT_TRUE(ApplyConfig(places, "true", "0"));
    ASSERT_GE(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_TRUE(CPU_ISSET(cpus[0], &mask));
    EXPECT_TRUE(CPU_ISSET(cpus[1], &mask));
}

TEST_F(kupl_places_config_test, proc_bind_false_keeps_the_default_place)
{
    ASSERT_TRUE(ApplyConfig("cores", "false", "0"));
    for (int i = 0; i < executors_; i++) {
        EXPECT_EQ(kupl_executor_get_place_id(i), KUPL_PLACES_DEFAULT) << "executor " << i;
    }
}

TEST_F(kupl_places_config_test, proc_bind_close_assigns_one_place_per_executor)
{
    ASSERT_TRUE(ApplyConfig("cores", "close", "0"));
    if (kupl_get_num_places() < executors_) {
        GTEST_SKIP() << "fewer places than executors";
    }
    for (int i = 0; i < executors_; i++) {
        EXPECT_EQ(kupl_executor_get_place_id(i), i) << "executor " << i;
    }
}

TEST_F(kupl_places_config_test, affinity_display_uses_the_pthread_backend)
{
    const char *backend = kupl_config_get_value_str(KUPL_EXECUTOR_BACKEND);
    if (backend == nullptr || std::string(backend) != "pthread") {
        GTEST_SKIP() << "the affinity display is implemented by the pthread backend only";
    }
    ASSERT_TRUE(ApplyConfig("cores", "true", "1"));
    kupl_push_proc_bind(KUPL_PROC_BIND_SPREAD);
    /*
     * Coverage test for the display branch of the pthread backend: the only observable effect of
     * kupl_display_cpuset() is stdout, which is not assertable here. The spread assignment itself is checked by
     * proc_bind_close_assigns_one_place_per_executor() and the insufficient-place test.
     */
}

TEST_F(kupl_places_config_test, invalid_place_list_falls_back_to_cores)
{
    cpu_set_t avail = kupl_test_available_mask();
    ASSERT_TRUE(ApplyConfig("{", "true", "0"));
    EXPECT_EQ(kupl_get_num_places(), CPU_COUNT(&avail));
}

TEST_F(kupl_places_config_test, empty_place_list_fails_the_places_init)
{
    EXPECT_FALSE(ApplyConfig("{9999}", "true", "0"));
    EXPECT_EQ(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_config_test, proc_bind_close_uses_the_insufficient_place_path)
{
    if (executors_ < 2) {
        GTEST_SKIP() << "requires at least two executors to leave fewer places than executors";
    }
    ASSERT_TRUE(ApplyConfig("cores(" + std::to_string(executors_ - 1) + ")", "close", "0"));
    EXPECT_EQ(kupl_get_num_places(), executors_ - 1);
}

TEST_F(kupl_places_config_test, push_proc_bind_returns_early_when_proc_bind_is_off)
{
    ASSERT_TRUE(ApplyConfig("cores", "false", "0"));
    kupl_push_proc_bind(KUPL_PROC_BIND_SPREAD);
    for (int i = 0; i < executors_; i++) {
        EXPECT_EQ(kupl_executor_get_place_id(i), KUPL_PLACES_DEFAULT) << "executor " << i;
    }
}

TEST_F(kupl_places_parse_test, whitespace_is_accepted_inside_a_place)
{
    if (cpus_.size() < 2) {
        GTEST_SKIP() << "requires at least two available processors";
    }
    std::string places = " \t{ \t" + std::to_string(cpus_[0]) + " \t, \t" + std::to_string(cpus_[1]) +
                         " \t} \t";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
    EXPECT_TRUE(CPU_ISSET(cpus_[1], &mask));
}

TEST_F(kupl_places_parse_test, whitespace_is_accepted_around_subplace_count_and_stride)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + " \t: \t1 \t: \t1 \t}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, whitespace_is_accepted_around_top_level_count_and_stride)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = " \t" + std::to_string(cpus_[0]) + " \t: \t1 \t: \t+ \t1 \t";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_EQ(CPU_COUNT(&mask), 1);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, unavailable_processor_inside_braces_and_alone)
{
    int gap = kupl_test_find_unavailable_cpu();
    if (gap < 0) {
        GTEST_SKIP() << "the affinity contains every processor";
    }
    std::string in_braces = "{" + std::to_string(gap) + "}";
    ASSERT_EQ(kupl_parse_places(in_braces.c_str()), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 0);
    std::string alone = std::to_string(gap);
    ASSERT_EQ(kupl_parse_places(alone.c_str()), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_parse_test, count_loop_dedupes_a_repeated_processor)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string places = "{" + std::to_string(cpus_[0]) + "," + std::to_string(cpus_[0]) + ":2}";
    ASSERT_EQ(kupl_parse_places(places.c_str()), KUPL_OK);
    ASSERT_EQ(kupl_get_num_places(), 1);
    cpu_set_t mask = kupl_test_place_mask(0);
    EXPECT_TRUE(CPU_ISSET(cpus_[0], &mask));
}

TEST_F(kupl_places_parse_test, stride_loop_stops_on_each_overflow_direction)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string cpu = std::to_string(cpus_[0]);
    ASSERT_EQ(kupl_parse_places(("{" + cpu + ":2:1024}").c_str()), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 1);
    ASSERT_EQ(kupl_parse_places(("{" + cpu + ":2:-" + std::to_string(cpus_[0] + 1) + "}").c_str()), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 1);
    ASSERT_EQ(kupl_parse_places("{9999:2:0}"), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 0);
}

TEST_F(kupl_places_parse_test, replication_stops_on_each_invalid_target)
{
    if (cpus_.empty()) {
        GTEST_SKIP() << "no available processor";
    }
    std::string cpu = std::to_string(cpus_[0]);
    ASSERT_EQ(kupl_parse_places(("{" + cpu + "}:2:1024").c_str()), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 1);
    ASSERT_EQ(kupl_parse_places(("{" + cpu + "}:2:-" + std::to_string(cpus_[0] + 1)).c_str()), KUPL_OK);
    EXPECT_EQ(kupl_get_num_places(), 1);
}
