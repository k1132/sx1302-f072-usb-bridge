# USB 桥协议速查

与 Semtech 官方 `sx1302_spi_usb_bridge` 完全一致。实现自己的桥或写测试脚本时看这份就够。

## 1. 帧格式

```
+--------+--------+--------+--------+-------------------+
| cmd_id | size   | size   | order  | payload ...       |
| 1 B    | msb    | lsb    | 1 B    | size 字节          |
+--------+--------+--------+--------+-------------------+
```

- `size` 是 **payload 的字节数**，大端。
- **帧总长必须严格等于 4 + size**，ACK 同样。
- 链路是**严格同步**的：一条命令必须收完 ACK 才能发下一条。
  多发或少读都会留下游离字节，被固件当成下一帧帧头，之后所有命令无应答。

## 2. 命令与应答

| 命令 | REQ | ACK | 说明 |
| --- | --- | --- | --- |
| PING | `0x00` | `0x40` | 返回 MCU 版本串 + 芯片 UID |
| GET_STATUS | `0x01` | `0x41` | 返回 tick 计数等状态 |
| BOOTLOADER_MODE | `0x02` | `0x42` | 跳进系统 bootloader（DFU） |
| RESET | `0x03` | `0x43` | 复位 MCU |
| WRITE_GPIO | `0x04` | `0x44` | 控制 `POWER_EN` / `SX1302_RESET` |
| MULTIPLE_SPI | `0x05` | `0x45` | 一次下发多个 SPI 子帧 |
| 错误 | — | `0xFF` | `CMD_ERROR` |

## 3. MULTIPLE_SPI

### 请求

子帧格式：`[index][type][payload...]`

**type = 0x01（读写）**

```
[index][0x01][target 1B][size 2B BE][data...]
```

- `target`：`0x00` = SX1302，`0x01` = SX1261
- 读操作时 `data` 填哑元字节，长度决定读回多少

**type = 0x02（read-modify-write）**

```
[index][0x02][addr 2B BE][mask 1B][value 1B]
```

### 应答

**读写（type 0x01）**

```
[index][0x01][status][len_hi][len_lo][data...]
```

**RMW（type 0x02）** —— 注意是 5 字节，不是 7 字节

```
[index][0x02][status][before][after]
```

`status`：`0` OK / `1` FAIL / `2` WRONG_PARAM / `3` TIMEOUT

## 4. ACK data 的两个偏移陷阱

`MULTIPLE_SPI` 读操作的 ACK `data` 区：

- 前 **3 字节是 echo**（回显子帧头）
- 第 **4 字节是哑元**

所以：

- 读单个寄存器，值取 `data[len-1]`
- 突发读，寄存器 `0x5600+n` 的值在 `data[4+n]`

例：读 `0x5606`（SX1302 芯片版本），突发读到的 `data[10]` 应为 `0x10`。

## 5. SPI 线序

```
[mux/target][access|addr_hi][addr_lo][data...]
```

- `access`：写 = `0x80`，读 = `0x00`
- 主机 `lgw_usb_rb` 的 `size` 字段 = 请求数据字节数 + 4

## 6. 实测可用报文（读 0x5606）

| 用途 | 报文 |
| --- | --- |
| 单寄存器读 | `A8 00 0A 05 00 01 00 00 05 00 56 06 00 00`（14 B） |
| 突发读 4 字节 | `A9 00 0D 05 00 01 00 00 08 00 56 00 00 00 00 00 00`（17 B） |
| 突发读 64 字节 | 头 `72 00 45 05` + `00 01 00 00 40 00 56 00` + 61×`00`（共 73 B） |

## 7. WRITE_GPIO

payload：`[port][pin][state]`

- `port 0 / pin 2` = `SX1302_RESET`（**高 = 复位，低 = 释放**）
- `port 0 / pin 1` = `POWER_EN`
- `port 0 / pin 8` = `SX1261_RESET`（低有效）

主机复位序列是 `PA2=1 → PA2=0`，最终停在低电平。

## 8. 常用寄存器

| 地址 | 含义 | 期望值 |
| --- | --- | --- |
| `0x5606` | SX1302 芯片版本 | `0x10` |
| `0x5600`~`0x560F` | 版本 / 多芯信息区 | 突发读可一次取回 |