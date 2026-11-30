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

#include <arm_bf16.h>
#include <cstdint>
#include <stdexcept>
#include "gtest/gtest.h"
#include "kupl_mma.h"
using namespace kupl::tensor;

#if defined(__clang__)
#define test_kupl_za        __kupl_mma
#define test_kupl_streaming
#elif defined(__GNUC__)
#define test_kupl_za        __arm_new("za")
#define test_kupl_streaming __arm_streaming
#endif

test_kupl_za
void KP36_32x1_F64_TRANS_RM2CM_kernel(double *dst, double *src) test_kupl_streaming
{
    constexpr int M = 32;
    constexpr int K = 512;
    auto shape_d = make_shape(Int<M>{}, Int<K>{});
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    auto stride_d = make_stride(Int<1>{}, Int<32>{});
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<1>{}, Int<K / 1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_32x1_F64_TRANS_RM2CM>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_32x1_F64_TRANS_RM2CM)
{
    constexpr int M = 32;
    constexpr int K = 512;
    double *dst = static_cast<double *>(malloc(sizeof(double) * M * K));
    double *src = static_cast<double *>(malloc(sizeof(double) * M * K));
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = 0.0;
            src[m * K + k] = 1.0 * m * K + k;
        }
    }

    KP36_32x1_F64_TRANS_RM2CM_kernel(dst, src);

    bool res = true;
    for (int k = 0; k < K; k++) {
        for (int m = 0; m < M; m++) {
            if (dst[k * M + m] != 1.0 * m * K + k) {
                res = false;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_1x16_F64_TRANS_CM2RM_kernel(double *dst, double *src) test_kupl_streaming
{
    constexpr int K = 512;
    constexpr int N = 16;
    auto shape_d = make_shape(Int<K>{}, Int<N>{});
    auto shape_s = make_shape(Int<K>{}, Int<N>{});

    auto stride_d = make_stride(Int<16>{}, Int<1>{});
    auto stride_s = make_stride(Int<1>{}, Int<K>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<K / 1>{}, Int<1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_1x16_F64_TRANS_CM2RM>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_1x16_F64_TRANS_CM2RM)
{
    constexpr int K = 512;
    constexpr int N = 16;
    double *dst = static_cast<double *>(malloc(sizeof(double) * K * N));
    double *src = static_cast<double *>(malloc(sizeof(double) * K * N));
    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            dst[n * K + k] = 0.0;
            src[n * K + k] = 1.0 * n * K + k;
        }
    }

    KP36_1x16_F64_TRANS_CM2RM_kernel(dst, src);

    bool res = true;
    for (int k = 0; k < K; k++) {
        for (int n = 0; n < N; n++) {
            if (dst[k * N + n] != 1.0 * n * K + k) {
                res = false;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

#if defined(__clang__)
bfloat16_t float_to_bf16_arm_copy(float x) {
    return (bfloat16_t)x;
}
float bf16_to_float_arm_copy(bfloat16_t x) {
    return (float)x;
}
#elif defined(__GNUC__)
bfloat16_t float_to_bf16_arm_copy(float x) {
    return vcvth_bf16_f32(x);
}
float bf16_to_float_arm_copy(bfloat16_t x) {
    return vcvtah_f32_bf16(x);
}
#endif

test_kupl_za
void KP36_16x2_BF16_TRANS_RM2ZZ_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int M = 16;
    constexpr int K = 576;
    auto shape_d = make_shape(Int<M>{}, make_shape(Int<2>{}, Int<K / 2>{}));
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    auto stride_d = make_stride(Int<2>{}, make_stride(Int<1>{}, Int<32>{}));
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<1>{}, Int<K / 2>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_16x2_BF16_TRANS_RM2ZZ>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_16x2_BF16_TRANS_RM2ZZ)
{
    constexpr int M = 16;
    constexpr int K = 576;
    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * M * K));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * M * K));
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = float_to_bf16_arm_copy(0.0);
            src[m * K + k] = float_to_bf16_arm_copy(1.0 * ((m * K + k) % 100));
        }
    }

    KP36_16x2_BF16_TRANS_RM2ZZ_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 2) {
        for (int m = 0; m < M; m++) {
            for (int k = tile_k; k < tile_k + 2; k++) {
                res = (bf16_to_float_arm_copy(dst[tile_k * M + m * 2 + k - tile_k]) != 1.0 * ((m * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_32x2_BF16_TRANS_RM2ZZ_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int M = 32;
    constexpr int K = 576;
    auto shape_d = make_shape(Int<M>{}, make_shape(Int<2>{}, Int<K / 2>{}));
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    auto stride_d = make_stride(Int<2>{}, make_stride(Int<1>{}, Int<64>{}));
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<1>{}, Int<K / 2>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_32x2_BF16_TRANS_RM2ZZ>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_32x2_BF16_TRANS_RM2ZZ)
{
    constexpr int M = 32;
    constexpr int K = 576;
    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * M * K));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * M * K));
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = float_to_bf16_arm_copy(0.0);
            src[m * K + k] = float_to_bf16_arm_copy(1.0 * ((m * K + k) % 100));
        }
    }

    KP36_32x2_BF16_TRANS_RM2ZZ_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 2) {
        for (int m = 0; m < M; m++) {
            for (int k = tile_k; k < tile_k + 2; k++) {
                res = (bf16_to_float_arm_copy(dst[tile_k * M + m * 2 + k - tile_k]) != 1.0 * ((m * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_2x64_BF16_TRANS_CM2NN_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int K = 576;
    constexpr int N = 64;
    auto shape_d = make_shape(make_shape(Int<2>{}, Int<K / 2>{}), Int<N>{});
    auto shape_s = make_shape(Int<K>{}, Int<N>{});

    auto stride_d = make_stride(make_stride(Int<1>{}, Int<128>{}), Int<2>{});
    auto stride_s = make_stride(Int<1>{}, Int<K>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<K / 2>{}, Int<1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_2x64_BF16_TRANS_CM2NN>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_2x64_BF16_TRANS_CM2NN)
{
    constexpr int K = 576;
    constexpr int N = 64;
    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * K * N));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * K * N));
    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            dst[n * K + k] = float_to_bf16_arm_copy(0.0);
            src[n * K + k] = float_to_bf16_arm_copy(1.0 * ((n * K + k) % 100));
        }
    }

    KP36_2x64_BF16_TRANS_CM2NN_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 2) {
        for (int n = 0; n < N; n++) {
            for (int k = tile_k; k < tile_k + 2; k++) {
                res = (bf16_to_float_arm_copy(dst[tile_k * N + n * 2 + k - tile_k]) != 1.0 * ((n * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_2x32_BF16_TRANS_CM2NN_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int K = 576;
    constexpr int N = 32;
    auto shape_d = make_shape(make_shape(Int<2>{}, Int<K / 2>{}), Int<N>{});
    auto shape_s = make_shape(Int<K>{}, Int<N>{});

    auto stride_d = make_stride(make_stride(Int<1>{}, Int<64>{}), Int<2>{});
    auto stride_s = make_stride(Int<1>{}, Int<K>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<K / 2>{}, Int<1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_2x32_BF16_TRANS_CM2NN>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_2x32_BF16_TRANS_CM2NN)
{
    constexpr int K = 576;
    constexpr int N = 32;
    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * K * N));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * K * N));
    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            dst[n * K + k] = float_to_bf16_arm_copy(0.0);
            src[n * K + k] = float_to_bf16_arm_copy(1.0 * ((n * K + k) % 100));
        }
    }

    KP36_2x32_BF16_TRANS_CM2NN_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 2) {
        for (int n = 0; n < N; n++) {
            for (int k = tile_k; k < tile_k + 2; k++) {
                res = (bf16_to_float_arm_copy(dst[tile_k * N + n * 2 + k - tile_k]) != 1.0 * ((n * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_16x1_BF16_TRANS_RM2CM_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int M = 16;
    constexpr int K = 576;
    auto shape_d = make_shape(Int<M>{}, Int<K>{});
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    auto stride_d = make_stride(Int<1>{}, Int<16>{});
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<1>{}, Int<K>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_16x1_BF16_TRANS_RM2CM>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_16x1_BF16_TRANS_RM2CM)
{
    constexpr int M = 16;
    constexpr int K = 576;
    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * M * K));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * M * K));
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = float_to_bf16_arm_copy(0.0);
            src[m * K + k] = float_to_bf16_arm_copy(1.0 * ((m * K + k) % 100));
        }
    }

    KP36_16x1_BF16_TRANS_RM2CM_kernel(dst, src);

    bool res = true;
    for (int k = 0; k < K; k++) {
        for (int m = 0; m < M; m++) {
            if (bf16_to_float_arm_copy(dst[k * M + m]) != 1.0 * ((m * K + k) % 100)) {
                res = false;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_16x1_BF16_TRANS_RM2CM_multi_tile_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int M = 32;
    constexpr int K = 576;
    auto shape_d = make_shape(Int<M>{}, Int<K>{});
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    // 转置 atom 不使用 Layout 的 stride，这里仅用于构造 Tensor；
    // 实际写入的是「16 行一块、块内列主序」的分块布局。
    auto stride_d = make_stride(Int<1>{}, Int<16>{});
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    // AtomShapeM = 2 -> size_m = 16 * 2 = 32，覆盖两个 16 行 tile
    auto atom_copy_shape = make_shape(Int<2>{}, Int<K>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_16x1_BF16_TRANS_RM2CM>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

// 回归用例：多 tile 时目的地下标必须用块内相对行号 (m - tile_m)。
// 旧实现写成绝对行号 m，第二块起整体后移 16 个元素并越界写。
TEST(test_copy, KP36_16x1_BF16_TRANS_RM2CM_multi_tile)
{
    constexpr int M = 32;
    constexpr int K = 576;
    constexpr int SENTINEL = 64;
    constexpr float SENTINEL_VALUE = 512.0; // bf16 可精确表示

    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * (M * K + SENTINEL)));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * M * K));
    ASSERT_NE(dst, nullptr);
    ASSERT_NE(src, nullptr);

    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = float_to_bf16_arm_copy(0.0);
            src[m * K + k] = float_to_bf16_arm_copy(1.0 * ((m * K + k) % 100));
        }
    }
    for (int i = 0; i < SENTINEL; i++) {
        dst[M * K + i] = float_to_bf16_arm_copy(SENTINEL_VALUE);
    }

    KP36_16x1_BF16_TRANS_RM2CM_multi_tile_kernel(dst, src);

    bool res = true;
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            int idx = (m / 16) * 16 * K + k * 16 + (m % 16);
            if (bf16_to_float_arm_copy(dst[idx]) != bf16_to_float_arm_copy(src[m * K + k])) {
                res = false;
            }
        }
    }
    ASSERT_TRUE(res) << "payload mismatch: multi-tile transpose wrote to wrong offsets";

    res = true;
    for (int i = 0; i < SENTINEL; i++) {
        if (bf16_to_float_arm_copy(dst[M * K + i]) != SENTINEL_VALUE) {
            res = false;
        }
    }
    ASSERT_TRUE(res) << "write past the end of dst buffer";

    free(src);
    free(dst);
}

test_kupl_za
void KP36_1x64_BF16_TRANS_CM2RM_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int K = 576;
    constexpr int N = 64;
    auto shape_d = make_shape(Int<K>{}, Int<N>{});
    auto shape_s = make_shape(Int<K>{}, Int<N>{});

    auto stride_d = make_stride(Int<64>{}, Int<1>{});
    auto stride_s = make_stride(Int<1>{}, Int<K>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<K>{}, Int<1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_1x64_BF16_TRANS_CM2RM>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_1x64_BF16_TRANS_CM2RM)
{
    constexpr int K = 576;
    constexpr int N = 64;
    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * K * N));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * K * N));
    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            dst[n * K + k] = float_to_bf16_arm_copy(0.0);
            src[n * K + k] = float_to_bf16_arm_copy(1.0 * ((n * K + k) % 100));
        }
    }

    KP36_1x64_BF16_TRANS_CM2RM_kernel(dst, src);

    bool res = true;
    for (int k = 0; k < K; k++) {
        for (int n = 0; n < N; n++) {
            if (bf16_to_float_arm_copy(dst[k * N + n]) != 1.0 * ((n * K + k) % 100)) {
                res = false;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_1x64_BF16_TRANS_CM2RM_multi_tile_kernel(bfloat16_t *dst, bfloat16_t *src) test_kupl_streaming
{
    constexpr int K = 576;
    constexpr int N = 128;
    auto shape_d = make_shape(Int<K>{}, Int<N>{});
    auto shape_s = make_shape(Int<K>{}, Int<N>{});

    // 转置 atom 不使用 Layout 的 stride，这里仅用于构造 Tensor；
    // 实际写入的是「64 列一块、块内行主序」的分块布局。
    auto stride_d = make_stride(Int<64>{}, Int<1>{});
    auto stride_s = make_stride(Int<1>{}, Int<K>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    // AtomShapeN = 2 -> size_n = 64 * 2 = 128，覆盖两个 64 列 tile
    auto atom_copy_shape = make_shape(Int<K>{}, Int<2>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_1x64_BF16_TRANS_CM2RM>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

// 回归用例：多 tile 时目的地下标必须用块内相对列号 (n - tile_n)。
// 旧实现写成绝对列号 n，第二块起整体后移 64 个元素并越界写。
TEST(test_copy, KP36_1x64_BF16_TRANS_CM2RM_multi_tile)
{
    constexpr int K = 576;
    constexpr int N = 128;
    constexpr int SENTINEL = 64;
    constexpr float SENTINEL_VALUE = 512.0; // bf16 可精确表示

    bfloat16_t *dst = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * (K * N + SENTINEL)));
    bfloat16_t *src = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t) * K * N));
    ASSERT_NE(dst, nullptr);
    ASSERT_NE(src, nullptr);

    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            dst[n * K + k] = float_to_bf16_arm_copy(0.0);
            src[n * K + k] = float_to_bf16_arm_copy(1.0 * ((n * K + k) % 100));
        }
    }
    for (int i = 0; i < SENTINEL; i++) {
        dst[K * N + i] = float_to_bf16_arm_copy(SENTINEL_VALUE);
    }

    KP36_1x64_BF16_TRANS_CM2RM_multi_tile_kernel(dst, src);

    bool res = true;
    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            int idx = (n / 64) * 64 * K + k * 64 + (n % 64);
            if (bf16_to_float_arm_copy(dst[idx]) != bf16_to_float_arm_copy(src[n * K + k])) {
                res = false;
            }
        }
    }
    ASSERT_TRUE(res) << "payload mismatch: multi-tile transpose wrote to wrong offsets";

    res = true;
    for (int i = 0; i < SENTINEL; i++) {
        if (bf16_to_float_arm_copy(dst[K * N + i]) != SENTINEL_VALUE) {
            res = false;
        }
    }
    ASSERT_TRUE(res) << "write past the end of dst buffer";

    free(src);
    free(dst);
}

test_kupl_za
void KP36_16x4_INT8_TRANS_RM2ZZ_kernel(int8_t *dst, int8_t *src) test_kupl_streaming
{
    constexpr int M = 16;
    constexpr int K = 576;
    auto shape_d = make_shape(Int<M>{}, make_shape(Int<4>{}, Int<K / 4>{}));
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    auto stride_d = make_stride(Int<4>{}, make_stride(Int<1>{}, Int<64>{}));
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<1>{}, Int<K / 4>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_16x4_INT8_TRANS_RM2ZZ>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_16x4_INT8_TRANS_RM2ZZ)
{
    constexpr int M = 16;
    constexpr int K = 576;
    int8_t *dst = static_cast<int8_t *>(malloc(sizeof(int8_t) * M * K));
    int8_t *src = static_cast<int8_t *>(malloc(sizeof(int8_t) * M * K));
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = 0.0;
            src[m * K + k] = 1.0 * ((m * K + k) % 100);
        }
    }

    KP36_16x4_INT8_TRANS_RM2ZZ_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 4) {
        for (int m = 0; m < M; m++) {
            for (int k = tile_k; k < tile_k + 4; k++) {
                res = (dst[tile_k * M + m * 4 + k - tile_k] != 1.0 * ((m * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_4x64_INT8_TRANS_CM2NN_kernel(int8_t *dst, int8_t *src) test_kupl_streaming
{
    constexpr int K = 576;
    constexpr int N = 64;

    auto shape_d = make_shape(make_shape(Int<4>{}, Int<K / 4>{}), Int<N>{});
    auto shape_s = make_shape(Int<K>{}, Int<N>{});

    auto stride_d = make_stride(make_stride(Int<1>{}, Int<256>{}), Int<4>{});
    auto stride_s = make_stride(Int<1>{}, Int<K>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<K / 4>{}, Int<1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_4x64_INT8_TRANS_CM2NN>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_4x64_INT8_TRANS_CM2NN)
{
    constexpr int K = 576;
    constexpr int N = 64;
    int8_t *dst = static_cast<int8_t *>(malloc(sizeof(int8_t) * K * N));
    int8_t *src = static_cast<int8_t *>(malloc(sizeof(int8_t) * K * N));
    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            dst[n * K + k] = 0.0;
            src[n * K + k] = 1.0 * ((n * K + k) % 100);
        }
    }

    KP36_4x64_INT8_TRANS_CM2NN_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 4) {
        for (int n = 0; n < N; n++) {
            for (int k = tile_k; k < tile_k + 4; k++) {
                res = (dst[tile_k * N + n * 4 + k - tile_k] != 1.0 * ((n * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_32x4_INT8_TRANS_RM2ZZ_kernel(int8_t *dst, int8_t *src) test_kupl_streaming
{
    constexpr int M = 32;
    constexpr int K = 576;
    auto shape_d = make_shape(Int<M>{}, make_shape(Int<4>{}, Int<K / 4>{}));
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    auto stride_d = make_stride(Int<4>{}, make_stride(Int<1>{}, Int<128>{}));
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<1>{}, Int<K / 4>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_32x4_INT8_TRANS_RM2ZZ>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_32x4_INT8_TRANS_RM2ZZ)
{
    constexpr int M = 32;
    constexpr int K = 576;
    int8_t *dst = static_cast<int8_t *>(malloc(sizeof(int8_t) * M * K));
    int8_t *src = static_cast<int8_t *>(malloc(sizeof(int8_t) * M * K));
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = 0.0;
            src[m * K + k] = 1.0 * ((m * K + k) % 100);
        }
    }

    KP36_32x4_INT8_TRANS_RM2ZZ_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 4) {
        for (int m = 0; m < M; m++) {
            for (int k = tile_k; k < tile_k + 4; k++) {
                res = (dst[tile_k * M + m * 4 + k - tile_k] != 1.0 * ((m * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

test_kupl_za
void KP36_4x32_INT8_TRANS_CM2NN_kernel(int8_t *dst, int8_t *src) test_kupl_streaming
{
    constexpr int K = 576;
    constexpr int N = 32;
    auto shape_d = make_shape(make_shape(Int<4>{}, Int<K / 4>{}), Int<N>{});
    auto shape_s = make_shape(Int<K>{}, Int<N>{});

    auto stride_d = make_stride(make_stride(Int<1>{}, Int<128>{}), Int<4>{});
    auto stride_s = make_stride(Int<1>{}, Int<K>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    auto atom_copy_shape = make_shape(Int<K / 4>{}, Int<1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_4x32_INT8_TRANS_CM2NN>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_4x32_INT8_TRANS_CM2NN)
{
    constexpr int K = 576;
    constexpr int N = 32;
    int8_t *dst = static_cast<int8_t *>(malloc(sizeof(int8_t) * K * N));
    int8_t *src = static_cast<int8_t *>(malloc(sizeof(int8_t) * K * N));
    for (int n = 0; n < N; n++) {
        for (int k = 0; k < K; k++) {
            dst[n * K + k] = 0.0;
            src[n * K + k] = 1.0 * ((n * K + k) % 100);
        }
    }

    KP36_4x32_INT8_TRANS_CM2NN_kernel(dst, src);

    bool res = true;
    for (int tile_k = 0; tile_k < K; tile_k += 4) {
        for (int n = 0; n < N; n++) {
            for (int k = tile_k; k < tile_k + 4; k++) {
                res = (dst[tile_k * N + n * 4 + k - tile_k] != 1.0 * ((n * K + k) % 100)) ? false : true;
            }
        }
    }
    ASSERT_TRUE(res);

    free(src);
    free(dst);
}

TEST(test_copy, KP36_PREFETCH_L1STRM)
{
    auto atom_prefetch_shape = make_shape(Int<1>{});
    auto tiled_prefetch_L1 = make_tiled_copy(Ops<KP36_PREFETCH_L1STRM>{}, atom_prefetch_shape);

    // double
    double *buf_ds = static_cast<double *>(malloc(sizeof(double *) * 8));
    auto shape_ds = make_shape(Int<8>{});
    auto stride_ds = make_stride(Int<1>{});
    auto layout_ds = make_layout(shape_ds, stride_ds);
    auto tensor_ds = make_tensor(buf_ds, layout_ds);
    copy(tiled_prefetch_L1, tensor_ds);
    free(buf_ds);

    // float
    float *buf_fs = static_cast<float *>(malloc(sizeof(float *) * 16));
    auto shape_fs = make_shape(Int<16>{});
    auto stride_fs = make_stride(Int<1>{});
    auto layout_fs = make_layout(shape_fs, stride_fs);
    auto tensor_fs = make_tensor(buf_fs, layout_fs);
    copy(tiled_prefetch_L1, tensor_fs);
    free(buf_fs);

    // bfloat16_t
    bfloat16_t *buf_bs = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t *) * 32));
    auto shape_bs = make_shape(Int<32>{});
    auto stride_bs = make_stride(Int<1>{});
    auto layout_bs = make_layout(shape_bs, stride_bs);
    auto tensor_bs = make_tensor(buf_bs, layout_bs);
    copy(tiled_prefetch_L1, tensor_bs);
    free(buf_bs);

    // int8_t
    int8_t *buf_is = static_cast<int8_t *>(malloc(sizeof(int8_t *) * 64));
    auto shape_is = make_shape(Int<64>{});
    auto stride_is = make_stride(Int<1>{});
    auto layout_is = make_layout(shape_is, stride_is);
    auto tensor_is = make_tensor(buf_is, layout_is);
    copy(tiled_prefetch_L1, tensor_is);
    free(buf_is);
}

TEST(test_copy, KP36_PREFETCH_L1KEEP)
{
    auto atom_prefetch_shape = make_shape(Int<1>{});
    auto tiled_prefetch_L1 = make_tiled_copy(Ops<KP36_PREFETCH_L1KEEP>{}, atom_prefetch_shape);

    // double
    double *buf_ds = static_cast<double *>(malloc(sizeof(double *) * 8));
    auto shape_ds = make_shape(Int<8>{});
    auto stride_ds = make_stride(Int<1>{});
    auto layout_ds = make_layout(shape_ds, stride_ds);
    auto tensor_ds = make_tensor(buf_ds, layout_ds);
    copy(tiled_prefetch_L1, tensor_ds);
    free(buf_ds);

    // float
    float *buf_fs = static_cast<float *>(malloc(sizeof(float *) * 16));
    auto shape_fs = make_shape(Int<16>{});
    auto stride_fs = make_stride(Int<1>{});
    auto layout_fs = make_layout(shape_fs, stride_fs);
    auto tensor_fs = make_tensor(buf_fs, layout_fs);
    copy(tiled_prefetch_L1, tensor_fs);
    free(buf_fs);

    // bfloat16_t
    bfloat16_t *buf_bs = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t *) * 32));
    auto shape_bs = make_shape(Int<32>{});
    auto stride_bs = make_stride(Int<1>{});
    auto layout_bs = make_layout(shape_bs, stride_bs);
    auto tensor_bs = make_tensor(buf_bs, layout_bs);
    copy(tiled_prefetch_L1, tensor_bs);
    free(buf_bs);

    // int8_t
    int8_t *buf_is = static_cast<int8_t *>(malloc(sizeof(int8_t *) * 64));
    auto shape_is = make_shape(Int<64>{});
    auto stride_is = make_stride(Int<1>{});
    auto layout_is = make_layout(shape_is, stride_is);
    auto tensor_is = make_tensor(buf_is, layout_is);
    copy(tiled_prefetch_L1, tensor_is);
    free(buf_is);
}

TEST(test_copy, KP36_PREFETCH_L2STRM)
{
    auto atom_prefetch_shape = make_shape(Int<1>{});
    auto tiled_prefetch_L2 = make_tiled_copy(Ops<KP36_PREFETCH_L2STRM>{}, atom_prefetch_shape);

    // double
    double *buf_ds = static_cast<double *>(malloc(sizeof(double *) * 8));
    auto shape_ds = make_shape(Int<8>{});
    auto stride_ds = make_stride(Int<1>{});
    auto layout_ds = make_layout(shape_ds, stride_ds);
    auto tensor_ds = make_tensor(buf_ds, layout_ds);
    copy(tiled_prefetch_L2, tensor_ds);
    free(buf_ds);

    // float
    float *buf_fs = static_cast<float *>(malloc(sizeof(float *) * 16));
    auto shape_fs = make_shape(Int<16>{});
    auto stride_fs = make_stride(Int<1>{});
    auto layout_fs = make_layout(shape_fs, stride_fs);
    auto tensor_fs = make_tensor(buf_fs, layout_fs);
    copy(tiled_prefetch_L2, tensor_fs);
    free(buf_fs);

    // bfloat16_t
    bfloat16_t *buf_bs = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t *) * 32));
    auto shape_bs = make_shape(Int<32>{});
    auto stride_bs = make_stride(Int<1>{});
    auto layout_bs = make_layout(shape_bs, stride_bs);
    auto tensor_bs = make_tensor(buf_bs, layout_bs);
    copy(tiled_prefetch_L2, tensor_bs);
    free(buf_bs);

    // int8_t
    int8_t *buf_is = static_cast<int8_t *>(malloc(sizeof(int8_t *) * 64));
    auto shape_is = make_shape(Int<64>{});
    auto stride_is = make_stride(Int<1>{});
    auto layout_is = make_layout(shape_is, stride_is);
    auto tensor_is = make_tensor(buf_is, layout_is);
    copy(tiled_prefetch_L2, tensor_is);
    free(buf_is);
}

TEST(test_copy, KP36_PREFETCH_L2KEEP)
{
    auto atom_prefetch_shape = make_shape(Int<1>{});
    auto tiled_prefetch_L2 = make_tiled_copy(Ops<KP36_PREFETCH_L2KEEP>{}, atom_prefetch_shape);

    // double
    double *buf_ds = static_cast<double *>(malloc(sizeof(double *) * 8));
    auto shape_ds = make_shape(Int<8>{});
    auto stride_ds = make_stride(Int<1>{});
    auto layout_ds = make_layout(shape_ds, stride_ds);
    auto tensor_ds = make_tensor(buf_ds, layout_ds);
    copy(tiled_prefetch_L2, tensor_ds);
    free(buf_ds);

    // float
    float *buf_fs = static_cast<float *>(malloc(sizeof(float *) * 16));
    auto shape_fs = make_shape(Int<16>{});
    auto stride_fs = make_stride(Int<1>{});
    auto layout_fs = make_layout(shape_fs, stride_fs);
    auto tensor_fs = make_tensor(buf_fs, layout_fs);
    copy(tiled_prefetch_L2, tensor_fs);
    free(buf_fs);

    // bfloat16_t
    bfloat16_t *buf_bs = static_cast<bfloat16_t *>(malloc(sizeof(bfloat16_t *) * 32));
    auto shape_bs = make_shape(Int<32>{});
    auto stride_bs = make_stride(Int<1>{});
    auto layout_bs = make_layout(shape_bs, stride_bs);
    auto tensor_bs = make_tensor(buf_bs, layout_bs);
    copy(tiled_prefetch_L2, tensor_bs);
    free(buf_bs);

    // int8_t
    int8_t *buf_is = static_cast<int8_t *>(malloc(sizeof(int8_t *) * 64));
    auto shape_is = make_shape(Int<64>{});
    auto stride_is = make_stride(Int<1>{});
    auto layout_is = make_layout(shape_is, stride_is);
    auto tensor_is = make_tensor(buf_is, layout_is);
    copy(tiled_prefetch_L2, tensor_is);
    free(buf_is);
}

test_kupl_za
void KP36_VEC_COPY_HOR_kernel(float *out) test_kupl_streaming
{
    svbool_t pg = svptrue_b32();
    auto sve_layout = make_layout(make_shape(Int<16>{}), make_stride(Int<1>{}));
    auto vec = make_tensor<float>(sve_layout);

    {
        auto c_layout = make_layout(make_shape(Int<16>{}, Int<64>{}), make_stride(Int<64>{}, Int<1>{}));
        auto za = make_tensor<float>(c_layout);
        auto za_tile = za.tile(Int<0>{});
        for (uint32_t row = 0; row < 16; ++row) {
            float seed[16];
            for (int i = 0; i < 16; ++i) {
                seed[i] = static_cast<float>(row * 16 + i);
            }
            auto src_mem = make_tensor(seed, sve_layout);
            copy(TiledCopy<Ops<KP36_VEC_LOAD>, Shape<Int<1>>>{}, vec, src_mem);
            auto dst_tile = za_tile(make_coord(static_cast<int>(row), Underscore{}));
            copy(TiledCopy<Ops<KP36_VEC_COPY_HOR>, Shape<Int<1>>>{}, dst_tile, vec);
            svfloat32_t v = svread_hor_za32_m(vec.data(), pg, 0, row);
            svst1_f32(pg, out + row * 16, v);
        }
        for (uint32_t row = 0; row < 16; ++row) {
            float seed[16];
            for (int i = 0; i < 16; ++i) {
                seed[i] = static_cast<float>(row * 16 + i);
            }
            svfloat32_t v = svld1_f32(pg, seed);
            svwrite_hor_za32_m(0, row, pg, v);
            copy(TiledCopy<Ops<KP36_VEC_COPY_HOR>, Shape<Int<1>>>{}, vec,
                 za_tile(make_coord(static_cast<int>(row), Underscore{})));
            auto dst_mem = make_tensor(out + 16 * 16 + row * 16, sve_layout);
            copy(TiledCopy<Ops<KP36_VEC_STORE>, Shape<Int<1>>>{}, dst_mem, vec);
        }
    }
    {
        auto c_layout = make_layout(make_shape(Int<32>{}, Int<32>{}), make_stride(Int<32>{}, Int<1>{}));
        auto za = make_tensor<float>(c_layout);
        auto za_tile = za.tile(Int<0>{});
        for (uint32_t row = 0; row < 16; ++row) {
            float seed[16];
            for (int i = 0; i < 16; ++i) {
                seed[i] = static_cast<float>(row * 16 + i);
            }
            auto src_mem = make_tensor(seed, sve_layout);
            copy(TiledCopy<Ops<KP36_VEC_LOAD>, Shape<Int<1>>>{}, vec, src_mem);
            auto dst_tile = za_tile(make_coord(static_cast<int>(row), Underscore{}));
            copy(TiledCopy<Ops<KP36_VEC_COPY_HOR>, Shape<Int<1>>>{}, dst_tile, vec);
            svfloat32_t v = svread_hor_za32_m(vec.data(), pg, 0, row);
            svst1_f32(pg, out + 2 * 16 * 16 + row * 16, v);
        }
        for (uint32_t row = 0; row < 16; ++row) {
            float seed[16];
            for (int i = 0; i < 16; ++i) {
                seed[i] = static_cast<float>(row * 16 + i);
            }
            svfloat32_t v = svld1_f32(pg, seed);
            svwrite_hor_za32_m(0, row, pg, v);
            copy(TiledCopy<Ops<KP36_VEC_COPY_HOR>, Shape<Int<1>>>{}, vec,
                 za_tile(make_coord(static_cast<int>(row), Underscore{})));
            auto dst_mem = make_tensor(out + 3 * 16 * 16 + row * 16, sve_layout);
            copy(TiledCopy<Ops<KP36_VEC_STORE>, Shape<Int<1>>>{}, dst_mem, vec);
        }
    }
}

TEST(test_copy, KP36_VEC_COPY_HOR)
{
    float out[4 * 16 * 16] = {0};
    KP36_VEC_COPY_HOR_kernel(out);
    bool res = true;
    for (int seg = 0; seg < 4; ++seg) {
        for (int row = 0; row < 16; ++row) {
            for (int i = 0; i < 16; ++i) {
                if (out[seg * 16 * 16 + row * 16 + i] != static_cast<float>(row * 16 + i)) {
                    res = false;
                }
            }
        }
    }
    ASSERT_TRUE(res);
}

// 负向测试： 转置时 N 维度不满足对齐（AtomShapeN=1，KP36_32x1_F64_TRANS_RM2CM 要求 N 为 8 的倍数），
// 触发 TiledCopy::call 中的 throw std::invalid_argument 分支
test_kupl_za
void KP36_32x1_F64_TRANS_RM2CM_alignment_kernel(double *dst, double *src) test_kupl_streaming
{
    constexpr int M = 32;
    constexpr int K = 512;
    auto shape_d = make_shape(Int<M>{}, Int<K>{});
    auto shape_s = make_shape(Int<M>{}, Int<K>{});

    auto stride_d = make_stride(Int<1>{}, Int<32>{});
    auto stride_s = make_stride(Int<K>{}, Int<1>{});

    auto layout_d = make_layout(shape_d, stride_d);
    auto layout_s = make_layout(shape_s, stride_s);

    // AtomShapeN=1，使得 (N * AtomShapeN) % AlignmentN = 1 % 8 != 0，触发对齐检查 throw
    auto atom_copy_shape = make_shape(Int<1>{}, Int<1>{});
    auto tiled_copy = make_tiled_copy(Ops<KP36_32x1_F64_TRANS_RM2CM>{}, atom_copy_shape);

    auto tensor_d = make_tensor(dst, layout_d);
    auto tensor_s = make_tensor(src, layout_s);
    copy(tiled_copy, tensor_d, tensor_s);
}

TEST(test_copy, KP36_32x1_F64_TRANS_RM2CM_alignment_throw)
{
    constexpr int M = 32;
    constexpr int K = 512;
    double *dst = static_cast<double *>(malloc(sizeof(double) * M * K));
    double *src = static_cast<double *>(malloc(sizeof(double) * M * K));
    for (int m = 0; m < M; m++) {
        for (int k = 0; k < K; k++) {
            dst[m * K + k] = 0.0;
            src[m * K + k] = 1.0 * m * K + k;
        }
    }

    EXPECT_THROW(KP36_32x1_F64_TRANS_RM2CM_alignment_kernel(dst, src), std::invalid_argument);

    free(src);
    free(dst);
}