# B91 USB Zigbee 协调器

适用硬件为 Telink 参考板 `BOARD_B91_DONGLE`，使用原生 USB CDC，无外置 PA。B91 运行 Telink Zigbee 3.7.2.0 协调器协议栈，通过 ASH v2 和 EZSP v13 与电脑通信。同一镜像可供 ZHA 或 Zigbee2MQTT 单独使用。

## 连接

参考板可直接下载 [build 4 烧录固件（BIN）](https://github.com/Oniums/b91-ezsp-dongle/releases/download/v0.2.0-build.4/b91-ezsp-v13-build4.bin)。[发布页](https://github.com/Oniums/b91-ezsp-dongle/releases/tag/v0.2.0-build.4) 提供 SHA-256 校验文件。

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

## ZHA 恢复网络与协调器 IEEE 地址

0.2.0 build 4 增加了 bellows 迁移时使用的可重写地址 token。build 3 在目标 IEEE 与板子当前地址不同时会触发 “Please upgrade your adapter firmware”。普通建网和使用本板原地址的测试不会触发这项检查。

从 build 3 升级时先停用占用串口的主机程序，将应用写入偏移 `0x000000`，保留网络 NV 和板上出厂地址。ZHA 选择 **EZSP**，确认显示 `0.2.0.0 build 4` 后重试原操作。普通重启和离网保留恢复的 IEEE，显式工厂复位或清除地址 token 会恢复板上原地址。ZHA 执行备份恢复会重建目标网络；迁移时请让原协调器保持断开。

## 从 build 2 升级

0.2.0 build 3 修复了普通设备加入时收到全零网络密钥的问题。B91 在建网时采用主机指定的网络密钥，建网完成后切换为向新设备加密下发活动网络密钥。恢复本固件已有网络时也会修正 build 2 留下的预配置标志，保留 PAN、密钥、序号与帧计数。

停止 Z2M，只更新偏移 0 的应用镜像，保留板上网络 NV 和 Z2M 数据目录。重新启动后检查版本为相应的新 build，已有网络应显示 `started (resumed)`。对曾访谈失败的 SNZB-01P 重新开放入网并让按钮进入配对，实板验收看设备访谈成功和实际按键事件。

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
| ASH 与安全状态 | CRC 错误、NAK、重复帧、重发、超时和重置。交叉校验按 IEEE 地址派生的设备密钥、同一已验证密钥的接收计数保留、根密钥重新加载和临时密钥过期。 |

固件将网络参数、Trust Center 安全状态、能量扫描、协调器本机 ZDO、远端 APS 收发及发送确认接到 Telink 栈。模型运行工程的串口协议、协调器适配层和 SDK 端点代码，模拟 MAC、射频、节点与非易失存储。模型中的重启会清空网络及安全运行态，再从模拟存储装载。

build 2 已在 Windows 上通过 Z2M 建网和原网恢复，实板 SNZB-01P 的访谈曾在 Node Descriptor 超时。build 3 已收到 B91 实板搭配 Zigbee2MQTT 与 SNZB-01P 可用的反馈。build 4 修复 IEEE 地址恢复后，已收到 ZHA 实板可用反馈。两次不同 IEEE 备份恢复和断电后地址保留已在主机模型验证，完整设备网络的实板迁移、逐项按键事件及拔电恢复仍待验证。长时间运行、繁忙网络、Green Power 和 Touchlink 均未验证。实现范围以本项目命令处理和测试用例为准。

## 本地回归

Linux 上先配置 CMake，准备主机 C 编译器、OpenSSL 开发头文件、Node.js 和 Python 虚拟环境。测试可复用已有的同版本驱动安装。在虚拟环境中安装 `bellows==1.3.0`、`zigpy==2.5.2`，使 Node 能解析 `zigbee-herdsman@11.2.0`。如果驱动安装在工程外，可设置 `NODE_PATH` 指向相应的 `node_modules` 目录。

```sh
python tests/ash_serial_test.py
python tests/host/run.py --build build
```

集成测试使用临时目录和两组独立的 Linux 伪串口，分别运行两套原版驱动。测试产生的网络密钥与备份随临时目录一起移除。

参考资料见 [Silicon Labs ASH](https://docs.silabs.com/zigbee/latest/uart-gateway-protocol-reference/)、[bellows](https://github.com/zigpy/bellows) 和 [zigbee-herdsman](https://github.com/Koenkk/zigbee-herdsman)。

## 维护约定与许可

项目维护的 C 代码使用 clang-format 18、四空格缩进和独占一行的大括号。公共头文件用 Doxygen 记录参数、返回值、缓冲区所有权和回调生命周期。实现注释说明协议时序和 SDK 限制。Telink 派生文件保留上游布局，回调、链接器钩子和已有接口保留原符号名。

本仓库源码使用 Apache-2.0 许可证。Telink 派生文件和上游归属列在 [NOTICE](NOTICE) 中。构建所需 SDK 及预编译库单独获取，各组件许可见 [Telink V3.7.2.0 许可清单](https://github.com/telink-semi/telink_zigbee_sdk/blob/V3.7.2.0/license_list.txt)。[项目许可证](LICENSE)
