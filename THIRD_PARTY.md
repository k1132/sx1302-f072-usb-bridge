# 第三方组件与许可

本仓库包含或派生了下列第三方代码。分发时请一并保留各自的版权声明。

| 组件 | 位置 | 许可 | 来源 |
| --- | --- | --- | --- |
| SX1302 USB-SPI 桥接协议（参考设计） | `firmware/Application/bridge_proto.*`、`bridge_spi.*`、`bridge_gpio.*`、`usbd_cdc_if.*` | BSD-3-Clause | [Lora-net/sx1302_spi_usb_bridge](https://github.com/Lora-net/sx1302_spi_usb_bridge) |
| STM32F0 HAL 驱动 | `firmware/STM32F0xx_HAL_Driver/` | SLA0044（ST 许可，允许随目标程序分发） | STMicroelectronics |
| ST USB Device Library + CDC 类 | `firmware/STM32_USB_Device_Library/` | SLA0044 | STMicroelectronics |
| 工程骨架（HAL + USB CDC + HSI48/CRS 裸机工程） | `firmware/Project/`、`firmware/CORE/`、`firmware/Application/system.*`、`usb_device.*`、`usbd_conf.*`、`usbd_desc.*` | MIT | [CANable](https://github.com/canable-dev/CANable) 的 `slcan_prj`（原作 CANable / candleLight 项目） |
| CMSIS Core | `firmware/CORE/` | Apache-2.0 | ARM Limited |

## 说明

- 本工程**不是**对官方桥接固件的直接复刻。协议帧格式、命令编号、引脚语义与官方一致（这是为了让主机侧
  `sx1302_hal` / ChirpStack `concentratord` 一行不改就能用），但内部实现是重写的：
  去掉了 FreeRTOS，SPI 收发改成逐字节轮询，缓冲从 4×4200 减到 2×4200。
- 官方参考设计里每个源文件头部都带 Semtech 的 BSD-3 声明；本工程改写后的文件保留了相同的许可条款，
  具体差异见 `README.md` 的「与官方实现的差异」一节。
- ST 的 HAL 与 USB 库按原样分发，未做修改（`stm32f0xx_hal_conf.h` 中打开了 SPI 模块，
  这一处属于工程配置而非库代码）。

## Semtech 商标

LoRa® 是 Semtech Corporation 的注册商标。本项目与 Semtech 无隶属或背书关系。