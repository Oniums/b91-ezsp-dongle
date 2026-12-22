# B91 USB Zigbee 协调器

适用硬件为 Telink 参考板 `BOARD_B91_DONGLE`，使用原生 USB CDC，无外置 PA。B91 运行 Telink Zigbee 3.7.2.0 协调器协议栈，通过 ASH v2 和 EZSP v13 与电脑通信。同一镜像可供 ZHA 或 Zigbee2MQTT 单独使用。

## 连接

参考板可直接下载 [build 8 预发布固件（BIN）](https://github.com/Oniums/b91-ezsp-dongle/releases/download/v0.2.0-build.8/b91-ezsp-v13-build8.bin)。[发布页](https://github.com/Oniums/b91-ezsp-dongle/releases/tag/v0.2.0-build.8) 提供 SHA-256 校验文件。

将 BIN 作为独立应用写入 Flash 偏移 `0x000000`。升级已有网络时，只更新应用区，保留网络 NV。主机选择枚举出的 USB CDC 串口。此镜像用于新建网络或恢复本固件创建的网络。切换已有 ZiGate 网络的迁移流程尚未验证。

Zigbee2MQTT 的 `configuration.yaml` 中使用如下配置，将 `COM5` 替换为实际端口。按正常方式启动即可。

```yaml
serial:
  port: COM5
  adapter: ember
  baudrate: 115200
  rtscts: false
```

Home Assistant 添加 ZHA 集成，选择 **EZSP**，选择同一个 Dongle 对应的串口，速率 115200，关闭硬件流控。切换主机软件前先释放串口。

## 协调器型号

从 0.2.0 build 5 开始，ZCL Basic 的厂商、型号分别为 `TELINK` 和 `B91-EZSP`，电源类型为直流。bellows 通过 EZSP 制造信息读取同一份厂商和型号，固件版本通过 EZSP 版本接口单独读取。

## 板载灯和按键（build 6 起）

三颗蓝灯可按参考板上的 D 编号区分。

| 丝印 | 显示内容 |
| --- | --- |
| D9 红（PB4） | 固件已进入应用。收到本机 ZCL Identify 时按标识时长闪烁。 |
| D11 蓝（PE3） | 主机已完成本次 EZSP 版本协商。ASH 复位或重传超时后熄灭。主机仅关闭应用时，灯可能保持原状态。 |
| D7 黄（PB5） | 协调器已建网或已恢复自己的网络。 |
| D6 绿（PB0） | 本协调器的 MAC 允许设备关联。窗口关闭后熄灭。 |
| D8 蓝（PB7） | 收到转交给适配层的 Zigbee 数据，点亮约 120 ms。 |
| D10 蓝（PB1） | Telink 栈已接受一笔主机发出的远端 APS 请求，点亮约 120 ms。设备是否收到以发送确认和设备响应为准。 |

- **SW2（PB2）** 按下再松开，切换夜间熄灯。再按一次恢复，断电后回到正常显示。
- **SW7（PB3）** 按下再松开，六颗灯按 D6 到 D11 依次点亮，每颗 200 ms，循环 6 秒后自动恢复。熄灯模式下也能查灯。
- 按键消抖 30 ms。长按只在松开时执行一次，同时按住两键或按住按键上电会忽略本次操作。两个按键只改变显示，配对窗口由 ZHA 或 Zigbee2MQTT 控制。

实板快检可以从主机开启再关闭入网，观察 D6 跟随变化，开放窗口时 D7 应保持亮。配对后的 SNZB-01P 按一下，核对 D8 脉冲和主机收到的按键事件。熄灯后再按 SNZB-01P，事件应照常送达。

## 多支 USB 协调器与串口拥塞（build 6 起）

USB 使用物理 Flash 的 UID 生成序列号，恢复另一份 Zigbee 备份时仍指向同一支板。首次升级后 Windows 的 COM 号或 Linux 的 `/dev/serial/by-id/` 路径可能改变，重新选择该端口即可。无法读取有效 UID 的板子沿用 SDK 的 `TLSR`，多支这类板子可按 USB 插口路径区分。

ASH 保留独立的同步应答槽，另可缓存 20 帧异步回调（含正在等待确认的回调）。主机恢复读取时，先完成当前在途帧，再优先返回同步应答，已缓存的回调按原顺序送出。缓存满时可重试的事件留在生产端；无法重试的回调丢失时，后续 EZSP 帧通过 `OVERFLOW` 标志通知主机。

## build 8：ZHA 多端点读写

zigpy 访问设备 EP2 时，可能同时指定协调器 EP2 为源端点。默认情况下，协调器 EP2 属于 ZLL，不能接收 HA 的响应，EP3、EP4 则没有注册。build 8 发送 HA（`0x0104`）单播时，若指定的本地应用端点不匹配且 EP1 已注册为 HA，就改从 EP1 发送。设备目的端点不变，发送确认保留主机原始端点，入站消息报告实际端点。已匹配的源端点、ZDO、Green Power、组播和广播不走这条回退路径。

bellows 建网过程中可能重置 ASH 而不重新注册端点。此时保留内存中的 AF 表；新会话先成功发包就沿用原表，先注册则用新表替换。重新上电仍由主机注册。

主机回归在模拟终端上扩展了四路 `0x0007` 服务端，验证 bellows 和 ember 分别写入并读回 `SwitchActions`（`0x0010`）。模型检查本地端点和 Profile，但不运行实板射频。实测时确认版本为 `0.2.0.0 build 8`，唤醒终端后逐路读取、写入不同值并重新读取，检查其他端点不受影响，最后恢复原值。若写入超时，先读回再决定是否重试。

## ZHA 恢复网络与协调器 IEEE 地址

0.2.0 build 4 增加了 bellows 迁移时使用的可重写地址 token。build 3 在目标 IEEE 与板子当前地址不同时会触发 “Please upgrade your adapter firmware”。普通建网和使用本板原地址的测试不会触发这项检查。

从 build 3 升级时先停用占用串口的主机程序，将应用写入偏移 `0x000000`，保留网络 NV 和板上出厂地址。ZHA 选择 **EZSP**，确认显示 build 4 或更新版本后重试原操作。普通重启和离网保留恢复的 IEEE，显式工厂复位或清除地址 token 会恢复板上原地址。ZHA 执行备份恢复会重建目标网络；迁移时请让原协调器保持断开。

## 从 build 2 升级

0.2.0 build 3 修复了普通设备加入时收到全零网络密钥的问题。B91 在建网时采用主机指定的网络密钥，建网完成后切换为向新设备加密下发活动网络密钥。恢复本固件已有网络时也会修正 build 2 留下的预配置标志，保留 PAN、密钥、序号与帧计数。

从旧版升级前停止 Z2M，保留板上网络 NV 和 Z2M 数据目录。旧版使用外部烧录器更新应用，已运行 build 7 的板子可使用下文的 USB 更新工具。重新启动后检查版本为相应的新 build，已有网络应显示 `started (resumed)`。对曾访谈失败的 SNZB-01P 重新开放入网并让按钮进入配对，实板验收看设备访谈成功和实际按键事件。

## build 7 的协调器功能

| 功能 | 当前行为及验证范围 |
| --- | --- |
| 运行与诊断 | 启用 SDK 硬件看门狗。APS 发送超过 60 秒没有栈确认时，向主机返回投递失败。主机拥塞时保留待交付的确认。邻居表返回实际地址、LQI、开销和年龄，路由表返回目的地址、下一跳和状态。SDK 没有提供 EZSP 定义的路由闲置秒数，此字段为 0。 |
| 网络管理 | 主机可提交 Remove Device 请求。网络密钥轮换分为分发与切换，支持重发相同的待切换密钥。设备重启后先重新分发，再请求切换。命令成功表示本地 SDK 已受理。 |
| Green Power | 使用 Telink GP Proxy 的端点 242、安全处理和代理表，将主机的 commissioning/pairing 下发给代理，并把代理产生的通知交给主机。原版 ember 已在模型中收到一条模拟通知。GPD 首次配对、加密报文和重启后的代理表仍待实测。 |
| Touchlink | 支持扫描、读取设备信息和 Identify。扫描超时 30 秒或 ASH 复位会恢复工作信道。原版 ember 已在模型中切换信道、发出扫描并从另一个 PAN 收到响应。跨 PAN 恢复出厂和跨 PAN 建网命令暂不支持。 |
| 迁移 | 原版 bellows 在两个具有不同出厂 IEEE 的独立模型之间恢复了协调器 IEEE、PAN、网络密钥、设备链路密钥和一个直接子设备。目标重启后复核了子设备短地址及网络发送计数。bellows v13 的链路密钥导入命令只携带 IEEE 与密钥，逐设备 APS 计数迁移尚未验证。 |
| 终端 OTA | ZHA/Z2M 负责选择终端镜像，B91 传递标准 OTA Upgrade 集群。原版 zigpy 与模拟终端完成查询、分块传输和 Upgrade End，逐字节比对了完整的 830 字节测试镜像。 |
| 长报文与压力 | 本版与 herdsman 11.2.0 的 EZSP 帧上限均为 220 字节。扣除 v13 帧头和 incomingMessageHandler 字段，一次最多上交 196 字节 APS 数据。超长入站包整体丢弃并在下一帧报告 OVERFLOW，避免上层把部分 ZCL 当作完整消息处理。ASH 回归在包含毫秒时钟回绕的 24 个模拟小时内按序交付 57,600 条回调。 |

### 从 USB 更新协调器应用

首次安装或从 build 6 及更早版本升级，使用外部烧录器将本板独立应用 BIN 写入偏移 `0x000000`，保留网络 NV。已运行 build 7 或更新版本的板子可以通过 USB 升级。先备份协调器网络并停止占用串口的 ZHA/Z2M，在安装了 `bellows==1.3.0` 的 Python 环境执行以下命令，把端口和文件名换成实际值。

```sh
python tools/usb-update.py COM5 b91-ezsp-v13-build8.bin
```

工具经 EZSP customFrame 将镜像按 128 字节发送。固件只擦写非活动槽，检查板型标识、镜像长度和 Telink CRC，再更新启动标记并重启。若传输阶段断连，可重新运行同一命令。若恰在两个启动标记切换之间断电，两槽都可能保留有效标记，此时工具会拒绝擦写，应使用烧录器核对启动标记并恢复。CRC 用于检出传输或存储损坏，镜像来源及发布包 SHA-256 需单独核对。

build 7 为实板验收前版本。实板上还需覆盖两支 B91 之间带路由器和休眠终端的迁移、真实终端 OTA 后的版本回读、USB 升级各阶段断电恢复、Green Power 与 Touchlink 设备互通，以及繁忙网络长时间连续运行。

## 构建

工具链为 Telink D25F V5F GCC 7.4.0。Linux 需要 CMake、Ninja、Python 3.9+ 和 SDK 内附的 Linux 镜像校验工具。将包含 `riscv32-elf-gcc` 的目录加入 PATH，然后指定含 `zigbee/` 与 `platform/` 的 SDK 根目录。

```sh
git clone --depth 1 --branch V3.7.2.0 https://github.com/telink-semi/telink_zigbee_sdk.git ../telink_zigbee_sdk
cmake -S . -B build -G Ninja -DTELINK_SDK="$PWD/../telink_zigbee_sdk/tl_zigbee_sdk"
cmake --build build
```

生成 `build/b91-ezsp.bin`、ELF 和 MAP。SDK 来自独立的 Telink Zigbee SDK 3.7.2.0。工程固定检查协调器安全对象的摘要，仅在构建目录重定向三个密钥请求及验证调用，保留 SDK 的验证、空口传输和随机数实现。升级 SDK 时需要重新审查这些调用。

## 已实现与验证范围

| 测试入口 | 已通过的主机模型用例 |
| --- | --- |
| 原版 zigbee-herdsman 11.2.0 的 ember | 协调器首次启动、端点 1/242、开放及关闭入网、完成模拟 SNZB-01P 访谈、收到 On/Off Toggle。读取网络备份，模型重启后以 resumed 恢复同一网络。 |
| 原版 bellows 1.3.0 与 zigpy 2.5.2 | EZSP v13 协商、端点 1/2/242、自动选信道建网、模拟设备访谈和 Toggle、读取网络信息。验证启动计数的保留与清零，模型重启后恢复原 PAN 和网络密钥。build 4 另测两个不同 IEEE 的备份连续恢复、帧计数递增、离网、断电和清除地址 token。 |
| build 6 面板与 USB | 模拟参考板 GPIO 与 Flash UID，覆盖消抖、上电按住、组合键、夜间查灯、计时回绕、Identify 续期与长时长，以及序列号和回退描述符。 |
| ASH 与安全状态 | CRC 错误、NAK、重复帧、重发、超时和重置。交叉校验按 IEEE 地址派生的设备密钥、同一已验证密钥的接收计数保留、根密钥重新加载和临时密钥过期。 |

固件将网络参数、Trust Center 安全状态、能量扫描、协调器本机 ZDO、远端 APS 收发及发送确认接到 Telink 栈。模型运行工程的串口协议、协调器适配层和 SDK 端点代码，模拟 MAC、射频、节点与非易失存储。模型中的重启会清空网络及安全运行态，再从模拟存储装载。

build 2 已在 Windows 上通过 Z2M 建网和原网恢复，实板 SNZB-01P 的访谈曾在 Node Descriptor 超时。build 3 已收到 B91 实板搭配 Zigbee2MQTT 与 SNZB-01P 可用的反馈。build 4 修复 IEEE 地址恢复后，已收到 ZHA 实板可用反馈。两次不同 IEEE 备份恢复和断电后地址保留已在主机模型验证，完整设备网络的实板迁移、逐项按键事件及拔电恢复仍待验证。build 6 的 LED 电平和丝印、实体按键、升级后的 USB 重新枚举、两支实板并用仍待实测。build 7 的主机模型与实板验收范围见上表。实现范围以本项目命令处理和测试用例为准。

## 本地回归

Linux 上先配置 CMake，准备主机 C 编译器、OpenSSL 开发头文件、Node.js 和 Python 虚拟环境。测试可复用已有的同版本驱动安装。在虚拟环境中安装 `bellows==1.3.0`、`zigpy==2.5.2`，使 Node 能解析 `zigbee-herdsman@11.2.0`。如果驱动安装在工程外，可设置 `NODE_PATH` 指向相应的 `node_modules` 目录。

```sh
python tests/ash_serial_test.py
python tests/host/run.py --build build
```

集成测试使用临时目录及 Linux 伪串口，运行两套原版驱动、独立的迁移目标、USB 升级工具和模拟 OTA 终端。测试产生的网络密钥与备份随临时目录一起移除。

参考资料见 [Silicon Labs ASH](https://docs.silabs.com/zigbee/latest/uart-gateway-protocol-reference/)、[bellows](https://github.com/zigpy/bellows) 和 [zigbee-herdsman](https://github.com/Koenkk/zigbee-herdsman)。

## 维护约定与许可

项目维护的 C 代码使用 clang-format 18、四空格缩进和独占一行的大括号。公共头文件用 Doxygen 记录参数、返回值、缓冲区所有权和回调生命周期。实现注释说明协议时序和 SDK 限制。Telink 派生文件保留上游布局，回调、链接器钩子和已有接口保留原符号名。

本仓库源码使用 Apache-2.0 许可证。Telink 派生文件和上游归属列在 [NOTICE](NOTICE) 中。构建所需 SDK 及预编译库单独获取，各组件许可见 [Telink V3.7.2.0 许可清单](https://github.com/telink-semi/telink_zigbee_sdk/blob/V3.7.2.0/license_list.txt)。[项目许可证](LICENSE)
