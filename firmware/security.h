/**
 * @file security.h
 * Trust Center 安全状态与临时密钥接口.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_FIRMWARE_SECURITY_H
#define B91_FIRMWARE_SECURITY_H

/* Telink SDK */
#include "tl_common.h"
#include "zb_api.h"

/** @return SDK 的备用密钥是否对应下一个序号。 */
bool tc_next_key(void);
/** @param[in] key 主机指定的 16 字节新密钥，全零表示由协调器生成。
 * @return EZSP 栈状态。 */
u8 tc_distribute_key(const u8 *key);
/** @return 广播已分发密钥的切换请求后的 EZSP 栈状态。 */
u8 tc_switch_key(void);

/**
 * 配置 Trust Center 对链路密钥请求的处理方式.
 *
 * @param[in] value EZSP 的拒绝、返回当前密钥或生成新密钥策略值。
 */
void tc_policy(u8 value);

/**
 * 恢复本机网络对应的 Trust Center 根密钥，读取失败时保持未加载状态.
 */
void tc_resume(void);

/**
 * 清除内存中的 Trust Center 根密钥并关闭链路密钥请求.
 */
void tc_forget(void);

/**
 * 在尚未入网时设置初始安全材料.
 *
 * @param[in] p 已校验长度的 43 字节 EZSP InitialSecurityState 参数。
 * @return 0 表示成功，其他值表示参数、状态或持久化错误。
 */
u8 tc_initial(const u8 *p);

/**
 * 查询 Trust Center 根密钥加载状态.
 *
 * @return 有效根密钥驻留在内存中时为 true。
 */
bool tc_has_root(void);

/**
 * 导出当前网络或 Trust Center 的密钥材料.
 *
 * @param[in] type EZSP 密钥类型，1 为网络，2 为 Trust Center。
 * @param[in] index 活动条目的索引，当前支持 0。
 * @param[out] key 至少 16 字节，成功时写入。
 * @return 0 表示成功，其他值表示不可用。
 */
u8 tc_export(u8 type, u8 index, u8 *key);

/**
 * 执行设备链路密钥表命令，将线格式应答写入调用方缓冲区.
 *
 * @param[in] id EZSP v13 命令 ID。
 * @param[in] p 已剥离帧头的参数。
 * @param[in] n 参数字节数。
 * @param[out] out 调用方预留的 EZSP 应答参数区（至少 ASH_MTU - 5 字节）。
 * @return 非负数为应答字节数；负数为 RADIO_* 分派错误。
 */
int tc_table_command(u16 id, const u8 *p, unsigned n, u8 *out);

/**
 * 结束所有临时入网凭据的有效期，保留已验证的设备密钥.
 */
void tc_transient_clear(void);

/**
 * 按加入时间清理已过期的临时凭据.
 *
 * @param[in] now 单调毫秒时钟。
 * @param[in] seconds 临时凭据的有效期，单位为秒。
 */
void tc_transient_expire(u32 now, u16 seconds);

/**
 * 为指定设备暂存限时入网凭据.
 *
 * @param[in] ieee 设备的 8 字节 IEEE 地址。
 * @param[in] key 16 字节临时链路密钥。
 * @param[in] now 单调毫秒时钟。
 * @return 0 表示成功，其他值表示冲突、表满或存储失败。
 */
u8 tc_transient_add(const u8 *ieee, const u8 *key, u32 now);

/**
 * 查询指定设备是否有已登记的临时凭据.
 *
 * @param[in] ieee 设备的 8 字节 IEEE 地址。
 * @return 找到匹配条目时为 true。
 */
bool tc_transient_known(const u8 *ieee);

/**
 * 查询临时凭据表是否非空.
 *
 * @return 至少存在一个条目时为 true。
 */
bool tc_transient_any(void);

/**
 * 为 SDK 已选定的设备准备本次请求的链路密钥.
 * @param[out] key SDK 密钥缓存中的目标槽位。
 * @param[in] len SDK 请求的字节数。
 */
void b91_request_link_key(u8 *key, u8 len);

/**
 * 在 Verify Key 校验通过后决定是否保留原条目的重放计数.
 * @param[in] ieee SDK 正在验证的设备地址，8 字节。
 * @return SDK NV 操作状态；保留已有条目时返回 NV_SUCC。
 */
u8 b91_prepare_verified_key(u8 *ieee);

/**
 * 完成前一次 b91_prepare_verified_key 对应的持久化操作.
 * @param[in] pair SDK 刚验证通过的设备密钥条目。
 */
void b91_store_verified_key(ss_dev_pair_set_t *pair);

#endif /* B91_FIRMWARE_SECURITY_H */
