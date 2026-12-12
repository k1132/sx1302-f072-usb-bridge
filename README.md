# SX1302 USB↔SPI 桥固件（STM32F072 版）

把 SPI 接口的 SX1302 LoRa 网关模块通过 **USB** 接到树莓派 / 工控机，
让网关摆脱 40pin 排针堆叠、能装回金属外壳。

主机侧**零改动**：Semtech `sx1302_hal`、ChirpStack `concentratord` 原生支持 USB
（`com_type: USB`），本固件只是把 6 条 MCU 命令翻译成 SPI 时序。

- MCU：**STM32F072C8T6**（Cortex-M0 / 48 MHz / 16 KB SRAM / 64 KB Flash）
- IDE：**Keil MDK5**（ARM Compiler 6），工程 `firmware/Project/Test.uvprojx`
- 运行方式：**裸机 super-loop**，不跑 RTOS
- 固件版本串：`V01.00.00`（与主机 `mcu_version_string` 匹配，不触发 WARNING）
- 射频模块：EBYTE **M302L-470P**（SX1302 + 2×SX1250，CN470），已实测

> **English TL;DR** — A port of Semtech's `sx1302_spi_usb_bridge` from
> STM32L412 + FreeRTOS + CubeIDE to the cheap **STM32F072C8T6 blue pill** +
> bare-metal + Keil. Protocol-compatible with the stock host stack, so
> `sx1302_hal` / ChirpStack Gateway OS work unmodified.
> Verified end-to-end on a Raspberry Pi 4B with ChirpStack Gateway OS 4.12
> (uplink → MQTT, downlink → RF TX). BSD-3-Clause.

---

## 为什么要有这个

Semtech 的参考实现是 STM32L412 + CubeIDE managed build，从 2019 年至今
**没有任何公开的 F0/F4 移植版**（社区 fork 全是死副本）。而 L412 核心板不好买、贵，
CubeIDE 在国内也不好装。

F072 蓝色核心板十几块钱，16 KB SRAM 刚好够——前提是把官方那套 FreeRTOS + 4×4200 缓冲
换成「中断收字节 + 主循环执行」。

## 特性

| 项 | 说明 |
| --- | --- |
| 协议兼容 | 帧格式、命令编号、ACK 结构与官方 100% 一致 |
| 无 RTOS | 中断只入队，命令在主循环执行（SPI 慢，不能进 ISR） |
| 内存 | 2×4200 缓冲，实测 `Code=15282 RO-data=270 RW-data=352 ZI-data=12952` |
| SPI | 6 MHz（48 MHz / 8），逐字节轮询，可改到 12 MHz |
| USB | CDC-ACM，VID `0x0483` / PID `0x5740`，产品串 "SX1302 USB Bridge" |
| 时钟 | HSI48 + CRS，**不需要外部晶振**（板上 8 MHz 晶振空着） |
| 复位 | 适配 EBYTE CoreCell 载板的**高有效** RESET（见下方坑 1） |
| 状态灯 | 板载 PC13：快闪＝USB 未配置，一下＝射频静默，两下＝收到上行，三下＝发过下行 |

## 目录结构

```
sx1302-f072-usb-bridge/
├── firmware/
│   ├── Application/     桥实现：bridge_config / gpio / spi / proto / main / 中断 / CDC
│   ├── CORE/            CMSIS + startup（栈已改 2 KB）
│   ├── STM32F0xx_HAL_Driver/
│   ├── STM32_USB_Device_Library/
│   └── Project/Test.uvprojx
├── tools/               Windows 侧自测与烧写脚本
│   ├── test_bridge.ps1 / probe*.ps1
│   ├── flash_jlink.jlink / reset.jlink
│   └── pi/              网关侧脚本（命名、看门狗、模式切换）
└── docs/
    ├── wiring.md        接线表（含电源警告）
    └── protocol.md      USB 帧格式与命令速查
```

## 快速开始

### 1. 编译

需要 **Keil MDK5** + **Keil.STM32F0xx_DFP** 设备包（Pack Installer 里装，或官网下 `.pack`）。

打开 `firmware/Project/Test.uvprojx`，确认 Device = `STM32F072C8Tx`，F7 编译。
产物 `firmware/Project/Objects/Test.hex`。

命令行编译：

```bat
"C:\Keil_v5\UV4\UV4.exe" -r firmware\Project\Test.uvprojx -j0 -o build.log
```

> 有 warning 时返回码非 0 属正常，实际结果看 `Project/Objects/Test.build_log.htm`。

### 2. 烧写

SWD（PA13/PA14）用 ST-Link 或 J-Link。J-Link 命令行：

```bat
"C:\Program Files\SEGGER\JLink\JLink.exe" -CommanderScript tools\flash_jlink.jlink
```

烧完若 Windows 串口打不开（`error 31`），重新枚举一次设备：

```powershell
pnputil /restart-device "USB\VID_0483&PID_5740\<你的序列号>"
```

### 3. 验证（Windows，不用上真网关）

```powershell
.\tools\test_bridge.ps1 -Port COM27    # PING / GET_STATUS / WRITE_GPIO / 读 0x5606 / 突发读
.\tools\probe5.ps1                     # 加严：RMW、100 次连读、64 字节突发、复位脉冲
```

判据：读寄存器 `0x5606` 得 `0x10`（SX1302 芯片版本）。
读到全 `0x00` → 芯片被按在复位态，见下方坑 1。

### 4. 接到网关

树莓派上跑 ChirpStack Gateway OS 时改 UCI：

```bash
uci set chirpstack-concentratord.@sx1302[0].usb='1'
uci set chirpstack-concentratord.@sx1302[0].com_dev_path='/dev/ttySX1302'
uci set chirpstack-concentratord.@sx1302[0].sx1302_reset_chip=''
uci set chirpstack-concentratord.@sx1302[0].sx1302_reset_pin=''
uci commit chirpstack-concentratord && /etc/init.d/chirpstack-concentratord restart
```

成功日志：

```
Setting board configuration, ..., com_type: Usb, com_path: /dev/ttySX1302
Gateway ID retrieved, gateway_id: "0016c0xxxxxxxxxx"
Frame received, ..., freq: 470900000, dr: SF9
```

> **不要写 `/dev/ttyACM0`。** 设备名会随 USB 重枚举漂移（`ttyACM0` ↔ `ttyACM1`），
> 而 concentratord 握着失效句柄时会"假在线"——进程活着、日志停住。
> `tools/pi/` 里有一套按**序列号**固定命名的脚本，见下一节。

## 网关侧（树莓派）脚本

`tools/pi/` 是针对 **ChirpStack Gateway OS 4.12**（无 udev、无 mdev、无 `stty`）的配套脚本。
它们解决两个问题：设备名漂移、以及"假在线"。

| 文件 | 部署到 | 作用 |
| --- | --- | --- |
| `sx1302-bridge-lib.sh` | `/usr/bin/` | 公共函数：扫 sysfs 找桥、按序列号建软链 |
| `sx1302-bridge` | `/etc/init.d/` | `START=98`，开机等最长 10 s 建软链，抢在 concentratord（99）之前 |
| `sx1302-bridge-watchdog` | `/usr/bin/` | 每 3 s 巡检：掉线恢复、节点改名、**进程 fd 仍指向旧节点** |
| `sx1302-bridge-watchdog.init` | `/etc/init.d/sx1302-bridge-watchdog` | procd 托管上面的循环 |
| `sx1302-bridges.conf` | `/etc/` | 命名表：`<名字> <序列号>` |
| `sx1302-mode.sh` | `/usr/bin/sx1302-mode` | USB / 40pin SPI 双向切换 + `status` 自检 |

命名规则（v2，按序列号而不是"抓第一台"）：

```
# /etc/sx1302-bridges.conf
main 0029004A5448510E20393831
```

| 条目 | 生成 |
| --- | --- |
| 每一条 | `/dev/ttySX1302-<名字>` |
| 第一条 | 额外占用兼容别名 `/dev/ttySX1302` |

序列号是芯片 UID（`/sys/class/tty/ttyACMx/device/../serial`），同一型号多块桥靠它区分；
表里没登记的桥不会生成短名，只在日志里报 `发现未登记的桥 ... 序列号=xxxx`，
抄进表里重启即可，不用改脚本。

部署：

```bash
# 从 PC 推（Pi 上 dropbear 无 sftp-server、busybox 无 base64，只能走 stdin）
scp tools/pi/sx1302-bridge-lib.sh root@<pi>:/usr/bin/
# 或者手工 cat > 目标 后 chmod 755
/etc/init.d/sx1302-bridge enable && /etc/init.d/sx1302-bridge start
/etc/init.d/sx1302-bridge-watchdog enable && /etc/init.d/sx1302-bridge-watchdog start
```

自检：

```bash
sx1302-mode status     # 接入方式、UCI 三项、在线桥与序列号、映射表、当前软链
logread | grep sx1302-bridge | tail
```

> 坑：命名表**最后一行必须带换行**，否则 `while read` 返回非零、整行被丢，
> 症状是"文件存在、内容正确、就是不生效"。脚本已用
> `while read ... || [ -n "$name" ]` 兜住，并对 CRLF 做了 `tr -d '\r'`。

## 接线

完整接线表与电源警告见 [`docs/wiring.md`](docs/wiring.md)。核心是 6 根信号线：

| 功能 | 橙板 | F072 |
| --- | --- | --- |
| SCK | SCK | PA5 |
| MOSI | MOSI | PA7 |
| MISO | MISO | PA6 |
| CS | CS | PA4 |
| RESET | RESET | PA2 |
| GND | GND | GND |

外加 5V。**5V 千万别从 USB 端口取**——原因见坑 2。

## 踩过的三个坑

### 坑 1：RESET 是高电平有效，官方代码照抄会把芯片按死

EBYTE CoreCell 载板的 `RESET` 直通 SX1302，没有反相：

| PA2 | SX1302 | 读 `0x5606` |
| --- | --- | --- |
| 高 | 被按在复位态 | `00 00 00 00 00` |
| 低 | 正常运行 | `00 00 00 00 10` |

官方 L412 板这个脚叫 `SX1302_RESET_MCU`，初值给**高**；但主机 `lgw_usb_connect()`
的序列是 PA2 `1→0`，**最终停在低电平**。所以固件上电初值必须给**低**。

现象极具误导性：复位拉高时连 SCK 都被钳在低电平，只有 MOSI 正常，
很容易误判成"电源没起来"或"MISO 断线"。

### 坑 2：5V 不要走 USB 端口

Corecell 官方手册给的 5V 电流：8 路接收全开 49 mA，**27 dBm 发射 421 mA**，
加本桥自身约 30 mA，整机峰值约 **450 mA**——贴着 USB 2.0 单口 500 mA 的规范线，
发射瞬间的尖峰必然越界。

实测表现：Pi 的 `dmesg` 报 `over-current change`（**四个口同时报，空着的口也报
= 全局限流器跳闸**），紧接着桥断开重枚举。

两个注意点：

- **换 USB 口（2.0 ↔ 3.0）无效**：四个口共用同一颗 VL805、同一条 VBUS 支路。
- **`vcgencmd get_throttled` 为 `0x0` 不能排除**：那个寄存器只覆盖欠压，不覆盖 USB 过流。

正解：橙板 5V 从 **Pi 40pin 的 5V 引脚**取（GND 共地），USB 线只走数据。

### 坑 3：Cortex-M0 的 HAL SPI 会 HardFault

这版 STM32F0 HAL 即使在 8 位模式也按半字搬运（`LDRH`），**要求 2 字节对齐**。
而本协议的 `MULTIPLE_SPI` 数据起点天生是奇数（`payload+5`），Cortex-M0 非对齐半字访问
直接 HardFault（`IPSR=3`，栈帧里 `R1` 是奇数地址）。

官方跑在 L412/M4 上硬件容忍非对齐访问，从没暴露过。

正解：`bridge_spi.c` 丢掉 HAL，自写逐字节 `spi_transfer`（TXE/RXNE 轮询 + 20 ms 超时
+ 结束时等 BSY 清零再抬 CS）。

## 与官方实现的差异

| 项 | 官方 L412 | 本工程 | 原因 |
| --- | --- | --- | --- |
| RTOS | FreeRTOS + 4 任务 | 无，主循环轮询 | 省 3.6 KB 栈，F072 只有 16 KB |
| 缓冲 | 4×4200（消息 + 流） | 2×4200 | 中断直接写帧缓冲，无流缓冲 |
| USB 发送 | 拷贝到 CDC 缓冲 | 原地发送 | 省一次 4 KB 拷贝 |
| SPI 速率 | 10 MHz | 6 MHz | F072 主频只有 48 MHz |
| SPI 收发 | `HAL_SPI_TransmitReceive` | 逐字节轮询 | 见坑 3 |
| RESET 初值 | 高 | 低 | 见坑 1 |
| 温度上报 | 内部传感器 | 恒返回 `0xFFFF` | 载板无 STTS751，主机认可该值 |

## 已知限制

- **无 SX1261**：CN470 载板没有 LBT 子模块，所以没有先听后发 / 频谱扫描。
- **温度恒 `0xFFFF`**：见上表，日志里的温度告警可忽略。
- **忙时丢帧**：一个 USB 包里塞多帧时是丢弃而非逐帧解码；主机是严格请求-应答，不会触发。
  自己写测试脚本时注意：**一帧必须收完 ACK 再发下一条**，多发/少读会留下游离字节被当下一帧头，
  后续命令全部无应答。
- **DFU 未上板验证**：`BRIDGE_ENABLE_DFU=1` 的跳转路径没实测，不用就置 0。

## 实测环境

| 项 | 值 |
| --- | --- |
| 主机 | Raspberry Pi 4B，ChirpStack Gateway OS 4.12.0，kernel 6.6 armv7l |
| 网关服务 | `chirpstack-concentratord-sx1302` 4.7.1 |
| 射频模块 | EBYTE M302L-470P（SX1302 + 2×SX1250，470 MHz） |
| 信道 | CN470 `cn470_0`，470.3–471.7 MHz 八信道 |
| 结果 | 上行 → MQTT `event/up` 正常；服务端下行 → 射频发射 ACK `OK` |

## 许可

BSD-3-Clause，见 [LICENSE](LICENSE)。第三方组件与归属见 [THIRD_PARTY.md](THIRD_PARTY.md)。

协议逻辑派生自 Semtech 官方参考设计（BSD-3-Clause），工程骨架来自 CANable 的 `slcan_prj`（MIT）。
LoRa® 是 Semtech Corporation 的注册商标。