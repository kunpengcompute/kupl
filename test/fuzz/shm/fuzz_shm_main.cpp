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
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "mpi.h"
#include "common/fuzz_common.h"

FUZZ_PROGRESS_DEFINE_STATE();

static fuzz_cmd_t g_cmdtable[] = {
    {"win_alloc", win_alloc_example},
    {"win_query", win_query_example},
    {"win_barrier", win_barrier_example},
    {"allreduce", allreduce_example},
    {"alltoall", alltoall_example},
    {"bcast", bcast_example},
};

static void run_cmd_table(size_t cmd_count, const char *case_name, int test_count)
{
    if (strcmp(case_name, "all") == 0) {
        for (size_t i = 0; i < cmd_count; i++) {
            fuzz_progress_case_begin(g_cmdtable[i].cmd, i + 1, cmd_count, test_count);
            g_cmdtable[i].func(test_count);
            fuzz_progress_case_end();
        }
        return;
    }
    for (size_t i = 0; i < cmd_count; i++) {
        if (strcmp(case_name, g_cmdtable[i].cmd) == 0) {
            fuzz_progress_case_begin(g_cmdtable[i].cmd, 1, 1, test_count);
            g_cmdtable[i].func(test_count);
            fuzz_progress_case_end();
            return;
        }
    }
}

int main(int argc, char *argv[])
{
    /* Fuzz input is invalid by design: silence the library logs unless the user overrides the level. */
    setenv("KUPL_LOG_LEVEL", "4", 0);

    MPI_Init(&argc, &argv);
    int rank = 0;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    /* Every rank runs the same fuzz loop, print the progress of rank 0 only. */
    fuzz_progress_init(rank == 0);

    if (argc < MIN_ARGUMENT_NUM) {
        printf("argc num error!\n");
        return 1;
    }

    int test_count = atoi(argv[COUNT_INDEX]);
    printf("case = %s, count = %s\n", argv[CASE_INDEX], argv[COUNT_INDEX]);

    run_cmd_table(sizeof(g_cmdtable) / sizeof(g_cmdtable[0]), argv[CASE_INDEX], test_count);

    MPI_Finalize();
    return 0;
}
