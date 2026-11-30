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
#ifndef KUPL_SDMA_H
#define KUPL_SDMA_H
#include <string>
#include <sched.h>
#include "utils/arch/kupl_atomic.h"
#include "utils/sys/kupl_compiler.h"
#include "utils/sys/kupl_dl_module.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KUPL_SDMA_FUNC_NUM 8
#define KUPL_SDMA_LIB "/usr/lib64/libsdma_dk.so"
#define KUPL_SDMA_START 1
#define KUPL_SDMA_FINISHED 0
#define KUPL_SDMA_UNFINISHED (-8)

#define KUPL_SDMA_RESERVED_CHN_SIZE 2
#define KUPL_SDMA_MAX_CHN_SIZE CPU_SETSIZE
#define KUPL_SDMA_MAX_DEVICE_SIZE 4
#define KUPL_SDMA_SHARED_CHN_NUM 16
#define KUPL_SDMA_DEVICE_NAME_LENGTH 20

typedef void (*sdma_task_callback)(int task_status, void *task_data);

typedef struct sdma_sqe_task {
    uint64_t src_addr;
    uint64_t dst_addr;
    uint32_t src_process_id;
    uint32_t dst_process_id;
    uint32_t src_stride_len;
    uint32_t dst_stride_len;
    uint32_t stride_num;
    uint32_t length;
    uint8_t opcode;
    uint8_t mpam_partid;
    uint8_t pmg : 2;
    uint8_t resvd1 : 6;
    uint8_t qos : 4;
    uint8_t resvd2 : 4;
    sdma_task_callback task_cb;
    void *task_data;
    struct sdma_sqe_task *next_sqe;
} sdma_sqe_task_t;

typedef struct sdma_request {
    uint16_t req_id;
    uint32_t req_cnt;
    uint32_t round_cnt;
} sdma_request_t;

typedef void *(*kupl_sdma_init_chn_func_t)(int, int);

typedef int (*kupl_sdma_get_process_id_func_t)(int, uint32_t *);

typedef int (*kupl_sdma_deinit_chn_func_t)(void *);

typedef int (*kupl_sdma_icopy_data_func_t)(void *, sdma_sqe_task_t *, uint32_t, sdma_request_t *);

typedef int (*kupl_sdma_iwait_chn_func_t)(void *, sdma_request_t *);

typedef int (*kupl_sdma_iquery_chn_func_t)(void *, sdma_request_t *);

typedef int (*kupl_sdma_pin_umem_func_t)(int, void *, uint32_t, uint64_t *);

typedef int (*kupl_sdma_unpin_umem_func_t)(int, uint64_t);

typedef void *kupl_sdma_chn_h;
typedef struct kupl_sdma_core_chn {
    kupl_sdma_chn_h chn; /* nullptr when sdma is not ready or the channel can not be created */
    uint32_t pid;        /* process id of the device that owns the channel; only valid when chn is not nullptr */
} kupl_sdma_core_chn_t;

/*
 * sdma 函数指针：加载成功后直接指向 dlopen 得到的实现，未加载或已卸载时为 nullptr。
 * 调用方必须先用 kupl_sdma_is_ready() 判断，本组指针内部不做任何状态检查。
 */
extern kupl_sdma_init_chn_func_t kupl_sdma_init_chn;
extern kupl_sdma_get_process_id_func_t kupl_sdma_get_process_id;
extern kupl_sdma_deinit_chn_func_t kupl_sdma_deinit_chn;
extern kupl_sdma_icopy_data_func_t kupl_sdma_icopy_data;
extern kupl_sdma_iwait_chn_func_t kupl_sdma_iwait_chn;
extern kupl_sdma_iquery_chn_func_t kupl_sdma_iquery_chn;
extern kupl_sdma_pin_umem_func_t kupl_sdma_pin_umem;
extern kupl_sdma_unpin_umem_func_t kupl_sdma_unpin_umem;

/* whether the sdma funcs are loaded and the sdma devices are initialized, read it through kupl_sdma_is_ready() */
extern bool g_sdma_ready;

/**
 * @brief whether the sdma funcs are loaded and the sdma devices are initialized
 */
static kupl_always_inline bool kupl_sdma_is_ready(void)
{
    return g_sdma_ready;
}

/**
 * @brief file descriptor of the sdma device that serves the current core
 *
 * @return -1 when sdma is not ready
 */
int kupl_sdma_get_dev_fd(void);

/**
 * @brief acquire the next sdma channel inside the channel window of the device the current core belongs to
 *
 * @return channel handle, nullptr if sdma is not ready or a channel can not be created
 */
void *kupl_sdma_get_next_chn(void);

/**
 * @brief get the sdma channel bound to the calling core, together with the process id needed to use it
 *
 * Returns {nullptr, 0} without touching the driver or reading the cpu affinity when sdma is not ready, so a null
 * channel is the single "sdma path unavailable" signal. pid is only valid when chn is not nullptr.
 *
 * @return chn is nullptr when sdma is not ready or a channel can not be created
 */
kupl_sdma_core_chn_t kupl_sdma_get_core_chn(void);

int kupl_sdma_module_init(void);

void kupl_sdma_module_fini(void);

#ifdef __cplusplus
}
#endif

#endif