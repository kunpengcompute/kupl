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

#include "sdma_module.h"
#include <unistd.h>
#include <fcntl.h>
#include <mutex>
#include "utils/debug/kupl_log.h"
#include "utils/sys/kupl_compiler.h"
#include "utils/sys/kupl_hardware.h"
#include "utils/config/kupl_config.h"
#include "executor/backend/kupl_executor_backend.h"

static kupl_dl_module_t *g_sdma_module = nullptr;

/* g_sdma_chns[] holds one unique handle per (device, shared channel) pair. */
static std::atomic<kupl_sdma_chn_h> g_sdma_chns[KUPL_SDMA_MAX_DEVICE_SIZE * KUPL_SDMA_SHARED_CHN_NUM];
static std::mutex g_sdma_chns_mutex;
static int g_sdma_fd[KUPL_SDMA_MAX_DEVICE_SIZE];
static std::atomic<int> g_sdma_chn_num[KUPL_SDMA_MAX_DEVICE_SIZE];
static uint32_t g_sdma_process_id[KUPL_SDMA_MAX_DEVICE_SIZE];
static int g_cores_per_sdma;
kupl_sdma_init_chn_func_t kupl_sdma_init_chn = nullptr;
kupl_sdma_get_process_id_func_t kupl_sdma_get_process_id = nullptr;
kupl_sdma_deinit_chn_func_t kupl_sdma_deinit_chn = nullptr;
kupl_sdma_icopy_data_func_t kupl_sdma_icopy_data = nullptr;
kupl_sdma_iwait_chn_func_t kupl_sdma_iwait_chn = nullptr;
kupl_sdma_iquery_chn_func_t kupl_sdma_iquery_chn = nullptr;
kupl_sdma_pin_umem_func_t kupl_sdma_pin_umem = nullptr;
kupl_sdma_unpin_umem_func_t kupl_sdma_unpin_umem = nullptr;

bool g_sdma_ready = false;

static bool kupl_sdma_func_init()
{
    if (kupl_unlikely(g_sdma_module != nullptr)) {
        return true;
    }
    const char *lib_sdma_path = KUPL_SDMA_LIB;
    if (access(lib_sdma_path, F_OK) == -1) {
        return false;
    }

    std::string sdma_func_name[KUPL_SDMA_FUNC_NUM] = {"sdma_init_chn",   "sdma_get_process_id", "sdma_deinit_chn",
                                                      "sdma_icopy_data", "sdma_iwait_chn",      "sdma_iquery_chn",
                                                      "sdma_pin_umem",   "sdma_unpin_umem"};

    kupl_dl_module_sym_t sdma_reg_ops[KUPL_SDMA_FUNC_NUM];
    for (int i = 0; i < KUPL_SDMA_FUNC_NUM; i++) {
        sdma_reg_ops[i].sym = nullptr;
        sdma_reg_ops[i].sym_name = sdma_func_name[i].c_str();
    }

    /* kupl_dl_open() resolves every symbol and fails as a whole when any of them is missing,
       so all the function pointers below are valid once it returns non-null. */
    g_sdma_module = kupl_dl_open(lib_sdma_path, sdma_reg_ops, KUPL_SDMA_FUNC_NUM);
    if (g_sdma_module == nullptr) {
        kupl_error("dlopen sdma failed");
        return false;
    }
    kupl_sdma_init_chn = (kupl_sdma_init_chn_func_t)sdma_reg_ops[0].sym;
    kupl_sdma_get_process_id = (kupl_sdma_get_process_id_func_t)sdma_reg_ops[1].sym;
    kupl_sdma_deinit_chn = (kupl_sdma_deinit_chn_func_t)sdma_reg_ops[2].sym;
    kupl_sdma_icopy_data = (kupl_sdma_icopy_data_func_t)sdma_reg_ops[3].sym;
    kupl_sdma_iwait_chn = (kupl_sdma_iwait_chn_func_t)sdma_reg_ops[4].sym;
    kupl_sdma_iquery_chn = (kupl_sdma_iquery_chn_func_t)sdma_reg_ops[5].sym;
    kupl_sdma_pin_umem = (kupl_sdma_pin_umem_func_t)sdma_reg_ops[6].sym;
    kupl_sdma_unpin_umem = (kupl_sdma_unpin_umem_func_t)sdma_reg_ops[7].sym;
    return true;
}

static void kupl_sdma_func_fini()
{
    if (kupl_likely(g_sdma_module != nullptr)) {
        kupl_dl_close(g_sdma_module);
        g_sdma_module = nullptr;
    }
    kupl_sdma_init_chn = nullptr;
    kupl_sdma_get_process_id = nullptr;
    kupl_sdma_deinit_chn = nullptr;
    kupl_sdma_icopy_data = nullptr;
    kupl_sdma_iwait_chn = nullptr;
    kupl_sdma_iquery_chn = nullptr;
    kupl_sdma_pin_umem = nullptr;
    kupl_sdma_unpin_umem = nullptr;
}

static kupl_sdma_chn_h kupl_sdma_chn_get_or_create(int fd_index, int shared_chn);
static void kupl_sdma_dev_fini();

static int kupl_sdma_dev_init()
{
    /* dev_fini() closes every slot with fd >= 0, so reset the table before the first failure. */
    for (int i = 0; i < KUPL_SDMA_MAX_DEVICE_SIZE; i++) {
        g_sdma_fd[i] = -1;
    }
    const kupl_host_info_t *info = kupl_get_host_info();
    int core_number = info->pu_cnt;
    int num_executors = info->avail_pu_cnt;
    g_cores_per_sdma = kupl_config_get_value(KUPL_CORES_PER_SDMA);
    if (core_number <= 0 || g_cores_per_sdma <= 0) {
        return kupl_log_error_return(WARN, "get incorrect core_number or cores_per_sdma value");
    }
    /* A failed affinity lookup would otherwise be used as an array index below. */
    int self = kupl_get_self_affinity();
    if (kupl_unlikely(self < 0 || self >= KUPL_SDMA_MAX_CHN_SIZE)) {
        return kupl_log_error_return(WARN, "invalid cpu affinity %d", self);
    }
    char sdma_dev[KUPL_SDMA_DEVICE_NAME_LENGTH];
    uint32_t process_id;
    int fd_index = self / g_cores_per_sdma % KUPL_SDMA_MAX_DEVICE_SIZE;
    for (int i = 0; i < KUPL_SDMA_MAX_DEVICE_SIZE; i++) {
        sprintf(sdma_dev, "/dev/sdma%d", i);
        g_sdma_fd[i] = open(sdma_dev, O_RDWR);
        if (g_sdma_fd[i] < 0) {
            kupl_warn("Failed to create src_sdma_fd");
            goto err;
        }
        int ret = kupl_sdma_get_process_id(g_sdma_fd[i], &process_id);
        if (ret != 0) {
            kupl_warn("get process_id failed");
            goto err;
        }
        g_sdma_process_id[i] = process_id;
        /* Start from the init thread's own core: with CPU binding the usable cores may not start at 0. */
        g_sdma_chn_num[i] = self;
    }
    /*
     * Reserve the channel each executor is expected to use, starting at this core's id so the reservation follows
     * the cores the executors are pinned to. Several executors share one channel, so the ids wrap around
     * KUPL_SDMA_SHARED_CHN_NUM and get_or_create() hands out the already created handle for a repeated id.
     */
    for (int i = 0; i < num_executors * KUPL_SDMA_RESERVED_CHN_SIZE; i++) {
        int shared_chn = (g_sdma_chn_num[fd_index] + i) % KUPL_SDMA_SHARED_CHN_NUM;
        if (kupl_unlikely(kupl_sdma_chn_get_or_create(fd_index, shared_chn) == nullptr)) {
            kupl_warn("creat sdma channl failed");
            goto err;
        }
    }
    return KUPL_OK;

err:
    kupl_sdma_dev_fini();
    return KUPL_ERROR;
}

static void kupl_sdma_dev_fini()
{
    /*
     * One handle per (device, shared channel) pair, published by dev_init() or lazily by get_core_chn() and
     * get_next_chn(). Clear every slot so a later re-init starts from an empty table.
     */
    for (int slot = 0; slot < KUPL_SDMA_MAX_DEVICE_SIZE * KUPL_SDMA_SHARED_CHN_NUM; slot++) {
        kupl_sdma_chn_h chn = g_sdma_chns[slot].exchange(nullptr, std::memory_order_acq_rel);
        if (chn != nullptr) {
            kupl_sdma_deinit_chn(chn);
        }
    }
    for (int i = 0; i < KUPL_SDMA_MAX_DEVICE_SIZE; i++) {
        if (g_sdma_fd[i] >= 0) {
            close(g_sdma_fd[i]);
            g_sdma_fd[i] = -1;
        }
    }
}

/*
 * The channel table is written from every executor thread (queue creation) and from user threads (memcpy), so a
 * slot must be created exactly once. kupl_sdma_init_chn() is a driver call whose thread safety we do not control,
 * so creation is serialized under a mutex; the fast path stays lock-free.
 */
static kupl_sdma_chn_h kupl_sdma_chn_get_or_create(int fd_index, int shared_chn)
{
    const int slot = fd_index * KUPL_SDMA_SHARED_CHN_NUM + shared_chn;
    kupl_sdma_chn_h chn = g_sdma_chns[slot].load(std::memory_order_acquire);
    if (kupl_likely(chn != nullptr)) {
        return chn;
    }
    std::lock_guard<std::mutex> lock(g_sdma_chns_mutex);
    chn = g_sdma_chns[slot].load(std::memory_order_relaxed);
    if (kupl_likely(chn != nullptr)) {
        return chn;
    }
    chn = kupl_sdma_init_chn(g_sdma_fd[fd_index], shared_chn);
    if (kupl_likely(chn != nullptr)) {
        g_sdma_chns[slot].store(chn, std::memory_order_release);
    }
    return chn;
}

int kupl_sdma_get_dev_fd(void)
{
    if (kupl_unlikely(!kupl_sdma_is_ready())) {
        return -1;
    }
    int core_id = kupl_get_self_affinity();
    if (kupl_unlikely(core_id < 0 || core_id >= KUPL_SDMA_MAX_CHN_SIZE)) {
        kupl_error("invalid cpu affinity %d", core_id);
        return -1;
    }
    return g_sdma_fd[core_id / g_cores_per_sdma % KUPL_SDMA_MAX_DEVICE_SIZE];
}

void *kupl_sdma_get_next_chn(void)
{
    if (kupl_unlikely(!kupl_sdma_is_ready())) {
        return nullptr;
    }
    int core_id = kupl_get_self_affinity();
    if (kupl_unlikely(core_id < 0 || core_id >= KUPL_SDMA_MAX_CHN_SIZE)) {
        kupl_error("invalid cpu affinity %d", core_id);
        return nullptr;
    }
    int fd_index = core_id / g_cores_per_sdma % KUPL_SDMA_MAX_DEVICE_SIZE;
    int id = g_sdma_chn_num[fd_index].fetch_add(1);
    if (kupl_unlikely(id < 0)) {
        kupl_error("create sdma channl failed");
        return nullptr;
    }
    int shared_chn = id % KUPL_SDMA_SHARED_CHN_NUM;
    kupl_sdma_chn_h chn = kupl_sdma_chn_get_or_create(fd_index, shared_chn);
    if (kupl_unlikely(chn == nullptr)) {
        kupl_error("create sdma channl failed");
    }
    return chn;
}

kupl_sdma_core_chn_t kupl_sdma_get_core_chn(void)
{
    kupl_sdma_core_chn_t core_chn = {nullptr, 0};
    /*
     * Probe readiness before asking for the affinity: sdma is disabled on most machines and the first
     * kupl_get_self_affinity() on a thread costs a pthread_getaffinity_np() syscall. A null channel is the
     * documented "sdma path unavailable" signal, so this early return needs no logging.
     */
    if (kupl_unlikely(!kupl_sdma_is_ready())) {
        return core_chn;
    }
    int core_id = kupl_get_self_affinity();
    if (kupl_unlikely(core_id < 0 || core_id >= KUPL_SDMA_MAX_CHN_SIZE)) {
        kupl_error("invalid cpu affinity %d", core_id);
        return core_chn;
    }
    int fd_index = core_id / g_cores_per_sdma % KUPL_SDMA_MAX_DEVICE_SIZE;
    int shared_chn = (core_id % g_cores_per_sdma) % KUPL_SDMA_SHARED_CHN_NUM;
    core_chn.chn = kupl_sdma_chn_get_or_create(fd_index, shared_chn);
    if (kupl_unlikely(core_chn.chn == nullptr)) {
        kupl_error("creat sdma channl failed");
        return core_chn;
    }
    core_chn.pid = g_sdma_process_id[fd_index];
    return core_chn;
}

int kupl_sdma_module_init()
{
    if (kupl_unlikely(g_sdma_ready)) {
        return KUPL_OK;
    }
    /* The switch is checked before the arch probe so the multi-thread memcpy fallback can be exercised on an sdma
       machine; the rest of the module already gates every path on kupl_sdma_is_ready(). */
    if (kupl_config_get_value(KUPL_ENABLE_SDMA) == 0) {
        kupl_info("sdma disabled by KUPL_ENABLE_SDMA=0");
        return KUPL_OK;
    }
    if (kupl_arch_detect() != KUPL_CPU_HISILICOM_920F) {
        return KUPL_OK;
    }
    if (!kupl_sdma_func_init()) {
        kupl_warn("sdma library not available, sdma features disabled");
        return KUPL_OK;
    }
    if (kupl_sdma_dev_init() != KUPL_OK) {
        kupl_sdma_func_fini();
        kupl_warn("sdma device init failed, sdma features disabled");
        return KUPL_OK;
    }
    g_sdma_ready = true;
    return KUPL_OK;
}

void kupl_sdma_module_fini()
{
    if (!g_sdma_ready) {
        return;
    }
    /* Invalidate first: init publishes the flag last, teardown must revoke it first. */
    g_sdma_ready = false;
    kupl_sdma_dev_fini();
    kupl_sdma_func_fini();
    return;
}