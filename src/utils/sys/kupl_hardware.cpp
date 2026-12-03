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
#include "kupl_hardware.h"
#include <pthread.h>
#include <unistd.h>
#include <string>
#include <omp.h>
#include <dlfcn.h>
#include <numa.h>
#include "utils/config/kupl_config.h"
#include "utils/sys/kupl_glibc_version.h"
#include "utils/sys/kupl_compiler.h"

static kupl_host_info_t g_host_info = {
    .init = false,
    .socket_cnt = 0,
    .numa_cnt = 0,
    .core_cnt = 0,
    .pu_cnt = 0,
    .pu_conf = 0,
    .avail_pu_cnt = 0,
};

static kupl_compute_place_t g_cp = {
    .cpu_id = 0,
    .numa_id = 0,
};

int kupl_host_info_init()
{
    if (g_host_info.init) {
        return KUPL_OK;
    }
    /* pu_cnt gets the number of all ONLINE cpus in the system,
       pu_conf gets the number of all ONLINE+OFFLINE cpus in the system. */
    g_host_info.pu_cnt = static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN));
    if ((g_host_info.pu_cnt <= 0) || (g_host_info.pu_cnt > CPU_SETSIZE)) {
        return KUPL_ERROR;
    }
    g_host_info.pu_conf = static_cast<int>(sysconf(_SC_NPROCESSORS_CONF));
    if ((g_host_info.pu_conf <= 0) || (g_host_info.pu_conf > CPU_SETSIZE)) {
        return KUPL_ERROR;
    }

    CPU_ZERO(&g_host_info.avail_set);
    std::string backend_type = kupl_config_get_value_str(KUPL_EXECUTOR_BACKEND);
    if (backend_type == std::string("pthread")) {
        pthread_getaffinity_np(pthread_self(), sizeof(g_host_info.avail_set), &g_host_info.avail_set);
    } else {
        int max_threads = omp_get_max_threads();
        for (int i = 0; (i < max_threads) && i < CPU_SETSIZE; i++) {
            CPU_SET(i, &g_host_info.avail_set);
        }
    }

    g_host_info.avail_pu_cnt = 0;
    for (int i = 0; i < g_host_info.pu_conf; i++) {
        if (CPU_ISSET(i, &g_host_info.avail_set)) {
            g_host_info.avail_pu_cnt++;
        }
    }

    g_host_info.numa_cnt = numa_max_node() + 1;
    if ((g_host_info.numa_cnt <= 0) || (g_host_info.numa_cnt > KUPL_NUMA_MAX)) {
        return KUPL_ERROR;
    }

    g_host_info.init = true;
    return KUPL_OK;
}

void kupl_host_info_fini()
{
    return;
}

const kupl_host_info_t *kupl_get_host_info()
{
    return &g_host_info;
}

kupl_compute_place_t kupl_get_compute_place(int gcid)
{
    (void)gcid;
    return g_cp;
}

void kupl_host_info_print()
{
    return;
}

kupl_arch_type_t kupl_arch_detect()
{
    kupl_arch_type_t arch_type;
    unsigned long long cpu_id;
    __asm__ volatile("mrs %0, MIDR_EL1" : "=r"(cpu_id));

    unsigned long long vendor = (cpu_id >> 0x18) & 0xFF;
    unsigned long long part_id = (cpu_id >> 0x4) & 0xFFF;
    if ((vendor == 0x48) && (part_id == 0xD01)) {
        arch_type = KUPL_CPU_HISILICOM_TSV110;
    } else if ((vendor == 0x48) && (part_id == 0xD02)) {
        arch_type = KUPL_CPU_HISILICOM_920B;
    } else if ((vendor == 0x48) && (part_id == 0xD03)) {
        arch_type = KUPL_CPU_HISILICOM_920C;
    } else if (part_id == 0xD22) {
        arch_type = KUPL_CPU_HISILICOM_920F;
    } else {
        arch_type = KUPL_CPU_UNKNOW;
    }
    return arch_type;
}