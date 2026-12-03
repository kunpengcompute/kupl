#!/bin/bash
# Copyright (c) 2026 Huawei Technologies Co., Ltd. All Rights Reserved.
#
# KUPL is licensed under Mulan PSL v2.
# You can use this software according to the terms and conditions of the Mulan PSL v2.
# You may obtain a copy of Mulan PSL v2 at:
#        http://license.coscl.org.cn/MulanPSL2
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
# See the Mulan PSL v2 for more details.

set -e
PROJ_PATH=$(cd "$(dirname "$0")"; pwd -P)

function usage()
{
  cat <<EOF
Usage: $(basename "$0") [test|fuzz|cida] [gcc|clang] [install_path] [options]

  test            run the functional tests and generate the report
  fuzz            run the fuzz targets and generate the report
  cida            run the functional tests only, no coverage report
  gcc|clang       override the toolchain detected from the build
  install_path    override the binary directory detected from the build
  --kind=K        test | fuzz | cida
  --compiler=C    gcc | clang
  --install=P     directory holding the test/fuzz binaries
  --report-only   skip the test/fuzz run and regenerate the report from the existing .gcda
  -h, --help      show this help

When omitted, the build kind and the compiler are read from build/src/CMakeCache.txt.

Examples:
  sh run_lcov.sh
  sh run_lcov.sh clang
  sh run_lcov.sh --kind=fuzz --compiler=clang --report-only
EOF
}

# Print the build kind recorded by the last build.sh run: test, fuzz, cida or src.
function detect_kind()
{
  local cache="$PROJ_PATH/build/src/CMakeCache.txt"
  local kind=""
  if [ -f "$cache" ]; then
    kind=$(sed -n 's/^KUPL_BUILD_KIND:[A-Z]*=//p' "$cache" | head -n 1)
  fi
  case "${kind}" in
    test|fuzz|cida|src) echo "${kind}"; return 0 ;;
  esac
  if [ -d "$PROJ_PATH/build/fuzz" ]; then
    echo "fuzz"; return 0
  fi
  if [ -d "$PROJ_PATH/build/functest" ]; then
    echo "test"; return 0
  fi
  if [ -d "$PROJ_PATH/build/cida" ]; then
    echo "cida"; return 0
  fi
  if [ -d "$PROJ_PATH/build/src" ]; then
    echo "src"; return 0
  fi
  return 1
}

# Print the compiler which produced the coverage data: gcc or clang.
function detect_compiler()
{
  local cache="$PROJ_PATH/build/src/CMakeCache.txt"
  local cxx=""
  if [ -f "$cache" ]; then
    cxx=$(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "$cache" | head -n 1)
  fi
  if [ -n "${cxx}" ] && [ -x "${cxx}" ]; then
    local version=""
    version=$("${cxx}" --version 2>/dev/null | head -n 1)
    case "${version}" in
      *clang*|*Clang*) echo "clang"; return 0 ;;
      *GCC*|*g++*|*gcc*) echo "gcc"; return 0 ;;
    esac
  fi
  local id_file=""
  id_file=$(ls "$PROJ_PATH"/build/src/CMakeFiles/*/CMakeCXXCompiler.cmake 2>/dev/null | head -n 1)
  if [ -n "${id_file}" ]; then
    local id=""
    id=$(sed -n 's/^set(CMAKE_CXX_COMPILER_ID "\(.*\)")/\1/p' "${id_file}" | head -n 1)
    case "${id}" in
      GNU) echo "gcc"; return 0 ;;
      Clang) echo "clang"; return 0 ;;
    esac
  fi
  return 1
}

# Options can appear in any position; the positional arguments keep the old form
#   run_lcov.sh [test|fuzz|cida] [gcc|clang] [install_path]
KIND_OPT=""
COMPILER_OPT=""
INSTALL_OPT=""
REPORT_ONLY=0
positional=()
for arg in "$@"; do
  case "${arg}" in
    --report-only) REPORT_ONLY=1 ;;
    -h|--help) usage; exit 0 ;;
    --kind=*) KIND_OPT=${arg#*=} ;;
    --compiler=*) COMPILER_OPT=${arg#*=} ;;
    --install=*) INSTALL_OPT=${arg#*=} ;;
    *) positional+=("${arg}") ;;
  esac
done

# Normalize the positional arguments: a leading gcc/clang selects the default kind, test.
BUILD_KIND=""
BUILD_COMPILER=""
INSTALL_PATH=""
if [ ${#positional[@]} -ge 1 ]; then
  case "${positional[0]}" in
    test|fuzz|cida)
      BUILD_KIND=${positional[0]}
      BUILD_COMPILER=${positional[1]-}
      INSTALL_PATH=${positional[2]-}
      ;;
    gcc|clang)
      BUILD_KIND=test
      BUILD_COMPILER=${positional[0]}
      INSTALL_PATH=${positional[1]-}
      ;;
    *)
      echo "invalid build kind '${positional[0]}'" >&2
      usage >&2
      exit 1
      ;;
  esac
fi
BUILD_KIND=${KIND_OPT:-${BUILD_KIND}}
BUILD_COMPILER=${COMPILER_OPT:-${BUILD_COMPILER}}
INSTALL_PATH=${INSTALL_OPT:-${INSTALL_PATH:-${PROJ_PATH}/install}}

if [ -z "${BUILD_KIND}" ]; then
  if ! BUILD_KIND=$(detect_kind); then
    echo "cannot detect the build kind: build with --build_kind=test|fuzz first, or pass --kind=" >&2
    usage >&2
    exit 1
  fi
  KIND_SOURCE="detected from build/src/CMakeCache.txt"
else
  KIND_SOURCE="from the command line"
fi

case "${BUILD_KIND}" in
  test|fuzz|cida) ;;
  src)
    echo "the runtime was built with --build_kind=src: no coverage data, build with test or fuzz instead" >&2
    exit 1
    ;;
  *)
    echo "invalid build kind '${BUILD_KIND}'" >&2
    usage >&2
    exit 1
    ;;
esac

COMPILER_SOURCE="not needed for a cida build"
if [ "${BUILD_KIND}" != "cida" ]; then
  if [ -z "${BUILD_COMPILER}" ]; then
    if BUILD_COMPILER=$(detect_compiler); then
      COMPILER_SOURCE="detected from build/src/CMakeCache.txt"
    else
      echo "cannot detect the compiler: pass --compiler=gcc|clang" >&2
      exit 1
    fi
  else
    COMPILER_SOURCE="from the command line"
  fi
  case "${BUILD_COMPILER}" in
    gcc|clang) ;;
    *)
      echo "invalid compiler '${BUILD_COMPILER}'" >&2
      usage >&2
      exit 1
      ;;
  esac
fi

echo "PROJ_PATH:    " "$PROJ_PATH"
echo "INSTALL_PATH: " "$INSTALL_PATH"
echo "BUILD_KIND:   " "$BUILD_KIND" "(${KIND_SOURCE})"
if [ "${BUILD_KIND}" == "cida" ]; then
  echo "COMPILER:      n/a (cida build does not generate a report)"
else
  echo "COMPILER:     " "$BUILD_COMPILER" "(${COMPILER_SOURCE})"
fi
echo "REPORT_ONLY:  " "$REPORT_ONLY"

if [ -d "$PROJ_PATH/lcov" ];then
  rm -rf "$PROJ_PATH/lcov"
fi

hbw_detected=0
# A NUMA node with no cpu core is HBW node
if lscpu | grep -q 'NUMA node.* CPU(s):[^0-9]*$'; then
  if !(numactl --hardware | grep -q 'node [0-9]* size: 0 MB'); then
    hbw_detected=1
  fi
fi

zcopy_detected=0
if lsmod | grep zcopy; then
  zcopy_detected=1
fi

sdma_detected=0
if lsmod | grep sdma; then
  sdma_detected=1
fi

mkdir -p "$PROJ_PATH/lcov"
cd "$PROJ_PATH/lcov"

if [ "${BUILD_KIND}" == "cida" ] && [ "${REPORT_ONLY}" == "1" ]; then
  echo "warning: --report-only is ignored for a cida build, running the test suite" >&2
  REPORT_ONLY=0
fi

# 1. perform test
if [[ "${REPORT_ONLY}" == "1" ]]; then
  echo "report only: reuse the coverage data of the previous run"
elif [[ "${BUILD_KIND}" == "test" || "${BUILD_KIND}" == "cida" ]]; then
  if ! [ -f "$INSTALL_PATH/bin/test_pthread_main" ]; then
    echo "$INSTALL_PATH/bin/test_pthread_main not exist."
    exit 0
  fi
  if [ $hbw_detected -eq 1 ]; then
    KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml"
    KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq numactl -N 0 --membind=16 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=*kupl_malloc*"
  else
    KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=-*hbw*:*kupl_mem_*"
  fi
  KUPL_EXECUTOR_COUNT=4 KUPL_DISPLAY_AFFINITY=1 KUPL_PLACES="cores(3)" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_executor.kupl_proc_bind"
  KUPL_EXECUTOR_COUNT=4 KUPL_DISPLAY_AFFINITY=1 KUPL_PLACES="numa_domains" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_executor.kupl_proc_bind"
  KUPL_EXECUTOR_COUNT=4 KUPL_DISPLAY_AFFINITY=1 KUPL_PLACES="sockets" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_executor.kupl_proc_bind"
  KUPL_EXECUTOR_COUNT=4 KUPL_DISPLAY_AFFINITY=1 KUPL_PLACES="{0,3,6}:4:2" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_executor.kupl_proc_bind"
  KUPL_EXECUTOR_COUNT=4 KUPL_DISPLAY_AFFINITY=1 KUPL_PROC_BIND=false KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_executor.kupl_proc_bind"
  KUPL_EXECUTOR_COUNT=4 KUPL_DISPLAY_AFFINITY=1 KUPL_PROC_BIND=close KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_executor.kupl_proc_bind"

  # With sdma ready every large pinned copy takes the sdma path; disable it once so the multi-thread
  # fallbacks of kupl_memcpy() and kupl_memcpy2d() are covered on an sdma machine too.
  if [ $sdma_detected -eq 1 ] && [ "${BUILD_KIND}" == "test" ]; then
    KUPL_ENABLE_SDMA=0 KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq numactl -N 0 \
      "$INSTALL_PATH/bin/test_pthread_main" \
      "--gtest_output=xml:$PROJ_PATH/lcov/report/test_memcpy_mt_detail.xml" \
      "--gtest_filter=test_memory.kupl_memcpy:test_memory.kupl_memcpy2d"
  fi

  KUPL_SCHED_MQ_PLACEQ_AFFINITY="0|0,1|0-1023|6-5|1025-1026|*" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=*queue_event*"
  KUPL_SCHED_MQ_PLACEQ_AFFINITY="" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=*queue_event*"
  KUPL_SCHED_MQ_PLACEQ_AFFINITY="0,1" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=*queue_event*"
  KUPL_SCHED_MQ_PLACEQ_AFFINITY="0" KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=*queue_event*"
  KUPL_EXECUTOR_COUNT=1 KUPL_ENABLE_PRIORITY=1 KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_queue_priority.*"
  KUPL_EXECUTOR_COUNT=1 KUPL_ENABLE_PRIORITY=1 KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_queue_priority.*"

  KUPL_ENABLE_HUGEPAGES=1 KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=mq numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=*kupl_malloc*"
  KUPL_MAX_ACTIVE_LEVELS=2 KUPL_EXECUTOR_BACKEND=pthread numactl -N 0 "$INSTALL_PATH/bin/test_pthread_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_pthread_detail.xml" "--gtest_filter=test_ult_pf.kupl_pf_in_parallel"

  if [ -f "$INSTALL_PATH/bin/test_init_main" ]; then
    KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq timeout 180 numactl -N 0 "$INSTALL_PATH/bin/test_init_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_init_detail.xml"
  fi

  if [ -f "$INSTALL_PATH/bin/test_init_fail_main" ]; then
    timeout 120 "$INSTALL_PATH/bin/test_init_fail_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_init_fail_detail.xml"
  fi

  if [ $hbw_detected -eq 1 ]; then
    KUPL_EXECUTOR_BACKEND=omp KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/test_omp_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_detail.xml"
    KUPL_EXECUTOR_BACKEND=omp KUPL_SCHED_POLICY=static_mq numactl -N 0 --membind=16 "$INSTALL_PATH/bin/test_omp_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_detail.xml" "--gtest_filter=*kupl_malloc*"
  else
    KUPL_EXECUTOR_BACKEND=omp KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/test_omp_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_detail.xml" "--gtest_filter=-*hbw*:*kupl_mem_*"
  fi

  if ! [ -f "$INSTALL_PATH/bin/test_shm_main" ]; then
    echo "$INSTALL_PATH/bin/test_shm_main not exist."
    exit 0
  fi
  np_list=(1 3 4)
  # np=1 has no peer, so the collective algorithm selection is only exercised from two ranks up.
  np_algo_list=(3 4)
  # "0" selects the auto algorithm, which the unfiltered runs below already cover.
  bcast_algo_list=("1" "2" "3" "4" "5" "6")
  allreduce_algo_list=("1" "2")
  alltoall_algo_list=("1" "2")
  fence_algo_list=("1" "2")

  # Full suite once per rank count: covers win_alloc / win_query / request_null and the auto algorithms.
  for np in "${np_list[@]}"; do
    mpirun --allow-run-as-root -np ${np} -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_shm_detail.xml"
  done

  # One run per algorithm, restricted to the tests that consume it, so a run no longer repeats the
  # whole suite for a single collective.
  for np in "${np_algo_list[@]}"; do
    for allreduce_algo in "${allreduce_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_ALLREDUCE_ALGORITHM=${allreduce_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main" "--gtest_filter=*allreduce*"
    done
    for bcast_algo in "${bcast_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_BCAST_ALGORITHM=${bcast_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main" "--gtest_filter=*bcast*"
    done
    for alltoall_algo in "${alltoall_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_ALLTOALL_ALGORITHM=${alltoall_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main" "--gtest_filter=*alltoall*"
    done
    for fence_algo in "${fence_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_FENCE_ALGORITHM=${fence_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main" "--gtest_filter=*fence*"
    done
  done
  if [ $zcopy_detected -eq 1 ]; then
    # hugepage=off is the default and is already covered by the runs above, so only the hugepage matrix is kept.
    mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main"
    mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x KUPL_ENABLE_MPOOL=y -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main"
    mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x KUPL_SHM_ON_PACKAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main"
    mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x KUPL_ENABLE_MPOOL=y -x KUPL_SHM_ON_PACKAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main"
    mpirun --allow-run-as-root -np 4 -bind-to core -x KUPL_SHM_TYPE=sls -x KUPL_ENABLE_MPOOL=y -x UCX_TLS=sm "$INSTALL_PATH/bin/test_shm_main" "--gtest_filter=*kupl_comm_test_win_alloc_multiple_comm_overlap*"
  fi

  if ! [ -f "$INSTALL_PATH/bin/test_mma_main" ]; then
    echo "$INSTALL_PATH/bin/test_mma_main not exist."
    exit 0
  fi
  "$INSTALL_PATH/bin/test_mma_main" "--gtest_output=xml:$PROJ_PATH/lcov/report/test_mma_detail.xml"
elif [[ "${BUILD_KIND}" == "fuzz" ]]; then
  if ! [ -f "$INSTALL_PATH/bin/fuzz_omp_main" ]; then
    echo "$INSTALL_PATH/bin/fuzz_omp_main not exist."
    exit 0
  fi
  OMP_PROC_BIND=close KUPL_LOG_LEVEL=4 KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/fuzz_omp_main" all 30000
  KUPL_EXECUTOR_BACKEND=pthread KUPL_LOG_LEVEL=4 KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/fuzz_omp_main" all 30000
  KUPL_EXECUTOR_COUNT=4 KUPL_PLACES="cores(3)" KUPL_EXECUTOR_BACKEND=pthread "$INSTALL_PATH/bin/fuzz_omp_main" proc_bind 30000
  KUPL_EXECUTOR_COUNT=4 KUPL_PLACES="numa_domains" KUPL_EXECUTOR_BACKEND=pthread "$INSTALL_PATH/bin/fuzz_omp_main" proc_bind 30000
  KUPL_EXECUTOR_COUNT=4 KUPL_PLACES="sockets" KUPL_EXECUTOR_BACKEND=pthread "$INSTALL_PATH/bin/fuzz_omp_main" proc_bind 30000
  KUPL_EXECUTOR_COUNT=4 KUPL_PLACES="{0,3,6}:4:2" KUPL_EXECUTOR_BACKEND=pthread "$INSTALL_PATH/bin/fuzz_omp_main" proc_bind 30000
  KUPL_EXECUTOR_COUNT=4 KUPL_PLACES="{0:6}:4:2" KUPL_EXECUTOR_BACKEND=pthread "$INSTALL_PATH/bin/fuzz_omp_main" proc_bind 30000
  KUPL_EXECUTOR_COUNT=4 KUPL_PROC_BIND=false KUPL_EXECUTOR_BACKEND=pthread "$INSTALL_PATH/bin/fuzz_omp_main" proc_bind 30000
  KUPL_EXECUTOR_COUNT=4 KUPL_PROC_BIND=close KUPL_EXECUTOR_BACKEND=pthread "$INSTALL_PATH/bin/fuzz_omp_main" proc_bind 30000
  # On an sdma machine every large pinned copy takes the sdma path, so the multi-thread fallback inside
  # kupl_memcpy() would never run; rerun the big-copy case with sdma disabled to cover it.
  if [ $sdma_detected -eq 1 ]; then
    KUPL_ENABLE_SDMA=0 KUPL_EXECUTOR_BACKEND=pthread KUPL_SCHED_POLICY=static_mq numactl -N 0 "$INSTALL_PATH/bin/fuzz_omp_main" memcpy1d 30000
  fi
  if ! [ -f "$INSTALL_PATH/bin/fuzz_shm_main" ]; then
    echo "$INSTALL_PATH/bin/fuzz_shm_main not exist."
    exit 0
  fi
  np_list=(1 4 8 12 16)
  bcast_algo_list=("1" "2" "3" "4" "5" "6")
  allreduce_algo_list=("1" "2")
  alltoall_algo_list=("1" "2")
  fence_algo_list=("0" "1" "2")
  for np in "${np_list[@]}"; do
    mpirun --allow-run-as-root -np ${np} -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" all 30000
    for allreduce_algo in "${allreduce_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_ALLREDUCE_ALGORITHM=${allreduce_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" allreduce 30000
    done
    for bcast_algo in "${bcast_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_BCAST_ALGORITHM=${bcast_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" bcast 30000
    done
    for alltoall_algo in "${alltoall_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_ALLTOALL_ALGORITHM=${alltoall_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" alltoall 30000
    done
    for fence_algo in "${fence_algo_list[@]}"; do
      mpirun --allow-run-as-root -np ${np} -x KUPL_SHM_FENCE_ALGORITHM=${fence_algo} -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" bcast 30000
    done
  done

  shm_method=("win_alloc" "win_query" "win_barrier" "allreduce" "alltoall")
  if [ $zcopy_detected -eq 1 ]; then
    for method in "${shm_method[@]}"; do
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x KUPL_ENABLE_MPOOL=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x KUPL_SHM_ON_PACKAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ENABLE_HUGEPAGE=y -x KUPL_ENABLE_MPOOL=y -x KUPL_SHM_ON_PACKAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_ENABLE_MPOOL=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_SHM_ON_PACKAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 1 -x KUPL_SHM_TYPE=sls -x KUPL_ENABLE_MPOOL=y -x KUPL_SHM_ON_PACKAGE=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" ${method} 300
      mpirun --allow-run-as-root -np 2 -x KUPL_SHM_TYPE=sls -x KUPL_ENABLE_MPOOL=y -x UCX_TLS=sm "$INSTALL_PATH/bin/fuzz_shm_main" win_query 300
    done
  fi

  if ! [ -f "$INSTALL_PATH/bin/fuzz_mma_main" ]; then
    echo "$INSTALL_PATH/bin/fuzz_mma_main not exist."
    exit 0
  fi
  "$INSTALL_PATH/bin/fuzz_mma_main" all 30000
fi

if [[ "${BUILD_KIND}" == "cida" ]]; then
  echo "cida build: test suite finished, coverage report skipped"
  exit 0
fi

# 2. create test coverage data file
if [[ "${BUILD_COMPILER}" == "gcc" ]]; then
  lcov --rc lcov_branch_coverage=1 -d "$PROJ_PATH" -c -o total.kupl.info -q
elif [[ "${BUILD_COMPILER}" == "clang" ]]; then
  echo "Using llvm-gcov to analyze."
  # The executable bit is tracked by git, but a checkout on a filesystem that does not keep it loses
  # the bit; restore it for this run so lcov can exec the wrapper.
  if [ ! -x "$PROJ_PATH/llvm-gcov.sh" ]; then
    chmod +x "$PROJ_PATH/llvm-gcov.sh" || echo "warning: cannot make llvm-gcov.sh executable"
  fi
  lcov --gcov-tool "$PROJ_PATH/llvm-gcov.sh" --rc lcov_branch_coverage=1 -d "$PROJ_PATH" -c -o total.kupl.info -q
fi

if ! grep -q '^SF:' total.kupl.info; then
  echo "no coverage data under $PROJ_PATH: build with --build_kind=test|fuzz and run the tests first"
  exit 1
fi

# 3. remove files that don't need to be tracked
if [[ "${BUILD_KIND}" == "test" ]]; then
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*install*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "/usr/include/*" -o total.kupl.info -q
  if [ 0 != $? ];then
    echo "Failed to remove install from coverage info"
    exit 1
  fi

  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*test*" -o total.kupl.info -q
  if [ 0 != $? ];then
    echo "Failed to remove test from coverage info"
    exit 1
  fi

  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*gtest*" -o total.kupl.info -q
  if [ 0 != $? ];then
    echo "Failed to remove gtest from coverage info"
    exit 1
  fi

  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*gcc*" -o total.kupl.info -q
  if [ 0 != $? ];then
    echo "Failed to remove gcc from coverage info"
    exit 1
  fi

  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*include/c++*" -o total.kupl.info -q
  if [ 0 != $? ];then
    echo "Failed to remove c++ from coverage info"
    exit 1
  fi

  if [ $hbw_detected -eq 0 ]; then
    lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/hbw/*.cpp*" -o total.kupl.info -q
  fi

  if [ $zcopy_detected -eq 0 ]; then
    lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/shm/sls/*.cpp*" -o total.kupl.info -q
    lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/shm/sls/sls_kernel/*.cpp*" -o total.kupl.info -q
  fi

  if [ $sdma_detected -eq 0 ]; then
    lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/utils/thirdpart/*.cpp*" -o total.kupl.info -q
    lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/mt/kupl_event.cpp" -o total.kupl.info -q
    lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/mt/kupl_queue.cpp" -o total.kupl.info -q
  fi
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/core/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/executor/kupl_executor.cpp" -o total.kupl.info -q
  # lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/dm/memcpy/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/hbw/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/mpool/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/shm/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/shm/allreduce/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/shm/alltoall/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/memory/shm/posix/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/mt/barrier/*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/mt/scheduler/plugin/*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/mt/scheduler/plugin/static_mq/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/mt/scheduler/plugin/mq/*.cpp*" -o total.kupl.info -q
  lcov --rc lcov_branch_coverage=1 -r total.kupl.info "*/utils/kupl_utils.cpp" -o total.kupl.info -q

elif [[ "${BUILD_KIND}" == "fuzz" ]]; then
  lcov --rc lcov_branch_coverage=1 --extract total.kupl.info '*/executor/backend/omp/*' \
                                                              '*/kupl_executor.cpp' \
                                                              '*/kupl_executor_group.cpp' \
                                                              '*/kupl_parallel_for.cpp' \
                                                              '*/kupl_graph.cpp' \
                                                              '*/kupl_static_graph.cpp' \
                                                              '*/kupl_task.cpp' \
                                                              '*/kupl_dag.*' \
                                                              '*/kupl_taskbase.h' \
                                                              '*/kupl_queue.*' \
                                                              '*/kupl_event.*' \
                                                              '*/dm/memcpy/kupl_memcpy.cpp' \
                                                              '*/memory/mpool/*.cpp' \
                                                              '*/memory/hbw/*.cpp' \
                                                              '*/memory/mem/*.cpp' \
                                                              '*/mt/scheduler/kupl_sched.cpp' \
                                                              '*/mt/scheduler/plugin/static_mq/*.cpp' \
                                                              '*/mt/kupl_check.cpp' \
                                                              '*/utils/config/*' \
                                                              '*/utils/struct/*' \
                                                              '*/utils/lock/kupl_lock.*' \
                                                              '*/utils/lock/pthread_spinlock/*.cpp' \
                                                              '*/mt/barrier/kupl_barrier.cpp' \
                                                              '*/mt/barrier/kupl_barrier_dist.cpp' \
                                                              '*/memory/shm/fence/kupl_fence_linear.cpp' \
                                                              '*/memory/shm/fence/kupl_fence_peer.cpp' \
                                                              '*/shm/posix/*.cpp' \
                                                              '*/shm/allreduce/*.cpp' \
                                                              '*/shm/alltoall/*.cpp' \
                                                              '*/shm/bcast/*.cpp' \
                                                              '*/mma/*.h' \
                                                              -o total.kupl.info -q
  if [ 0 != $? ];then
    echo "Failed to extract exactly from coverage info"
    exit 1
  fi
fi

# 4. generate html
genhtml --rc lcov_branch_coverage=1 -o ./report total.kupl.info --show-details --legend
