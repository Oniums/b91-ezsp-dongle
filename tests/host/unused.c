/**
 * @file unused.c
 * 捕获模拟器中意外的 SDK 缓冲区释放.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#include "tl_common.h"
/* Unexpected SDK buffer ownership transfers must fail the model test. */
buf_sts_t ev_buf_free(u8 *pBuf)
{
    __builtin_trap();
}
