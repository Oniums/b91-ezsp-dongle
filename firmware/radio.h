/**
 * @file radio.h
 * 协调器与 Telink 栈之间的事件与命令接口.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-10
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_FIRMWARE_RADIO_H
#define B91_FIRMWARE_RADIO_H

/* Telink SDK */
#include "tl_common.h"
#include "zb_api.h"

/**
 * 将收到的 APS 数据转为主机事件，调用方保留 SDK 缓冲区所有权.
 *
 * @param[in] ind 来自 SDK 的 APS 寻址与链路信息。
 * @param[in] data APS 负载。
 * @param[in] len 负载字节数。
 */
void radio_indication(const aps_data_ind_t *ind, const u8 *data, unsigned len);

/**
 * 处理应用端点的入站数据，转发后释放 SDK 指示缓冲区.
 *
 * @param[in] arg SDK 移交的 apsdeDataInd_t 缓冲区。
 */
void radio_receive(void *arg);

/**
 * 按目标地址和 APS 计数匹配待确认发送，主循环稍后上送结果.
 *
 * @param[in] arg SDK 提供的 apsdeDataConf_t，仅读取本次回调所需字段。
 */
void radio_confirm(void *arg);

/**
 * 在主循环推进 ASH、射频扫描、路由和等待发送的回调.
 */
void radio_clock_poll(void);

/**
 * BDB 初始化结束时恢复本机网络及 Trust Center 状态.
 *
 * @param[in] initialized SDK 初始化成功时为 true。
 */
void radio_ready(bool initialized);

/**
 * 将可解析短地址的离网设备上报给主机.
 *
 * @param[in] ieee 设备的 8 字节 IEEE 地址。
 * @param[in] rejoin SDK 传入的重入网标志，当前回调保留此参数。
 */
void radio_leave(const u8 *ieee, u8 rejoin);

/**
 * 记录 BDB 建网结果，成功时准备向新设备分发活动密钥.
 *
 * @param[in] status SDK 的 BDB commissioning 状态。
 */
void radio_formation_status(u8 status);

/**
 * 按集中器策略统计失败并安排下一次路由发现.
 *
 * @param[in] delivery true 表示投递失败，false 表示路由错误。
 */
void radio_route_error(bool delivery);

/**
 * 按当前 Trust Center 策略判定设备加入并上报主机.
 *
 * @param[in] ind SDK 提供的子设备地址、父节点和加入类型。
 * @return 允许 SDK 继续处理时返回 true。
 */
bool radio_tc_join(zdo_tc_join_ind_t *ind);

/**
 * 提交能量扫描，后续结果由主循环上报.
 *
 * @param[in] p 六字节 EZSP 参数，依次为扫描类型、信道掩码和时长指数。
 * @return 0 表示已接受，其他值表示参数无效或忙。
 */
u8 radio_scan_start(const u8 *p);

/**
 * 取消适配层当前扫描及尚待上报的结果.
 */
void radio_scan_cancel(void);

/**
 * 推进单信道扫描并提交能量值和完成事件.
 *
 * @param[in] now 主循环单调毫秒时钟。
 */
void radio_scan_poll(u32 now);

/**
 * 清空当前主机会话的地址缓存与扩展超时设置.
 */
void peers_reset(void);

/**
 * 查询主机地址表容量.
 *
 * @return 最大可用条目数。
 */
u8 peers_capacity(void);

/**
 * 检查对指定节点的发送是否使用扩展超时.
 *
 * @param[in] dst Zigbee 短地址。
 * @return 条目存在且启用了扩展超时时为 true。
 */
bool peer_extended(u16 dst);

/**
 * 执行地址与扩展超时命令，将线格式应答写入调用方缓冲区.
 *
 * @param[in] id EZSP v13 命令 ID。
 * @param[in] p 已剥离帧头的参数。
 * @param[in] n 参数字节数。
 * @param[out] out 调用方预留的 EZSP 应答参数区（至少 ASH_MTU - 5 字节）。
 * @return 非负数为应答字节数；负数为 RADIO_* 分派错误。
 */
int peer_command(u16 id, const u8 *p, unsigned n, u8 *out);

/**
 * 在 BDB 保存并返回空闲后回读网络和安全参数，提交最终建网状态.
 */
void radio_formation_saved(void);

#endif /* B91_FIRMWARE_RADIO_H */
