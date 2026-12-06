# 超级电容备电系统固件（STM32G031K8T6 / STM32G030K6T6）

本目录提供与硬件 `PCB REV 2026-11-21C`（位号 `U5`）完全配套的 C11 裸机监控与控制固件、CMSIS/STM32G0 官方驱动源码、宿主软件在环（SIL）单元测试、跨平台构建脚本及预编译可直接烧录的 HEX/BIN 固件。

## 两个目标版本说明

| 目标构建 | 适用 MCU | ADC 分压电阻配置 | 预编译可直接烧录文件 | 构建命令（仓库根目录执行） |
| :--- | :--- | :--- | :--- | :--- |
| **原理图标准版** | `STM32G031K8T6` (64 KiB Flash, NVM @ `0x0800F800`) | 原理图原始 E96 阻值 (`178k/732k/1.58M/2.49M/402k`) | `prebuilt/stm32g031k8/supercap_g031.hex` & `.bin` | `python firmware/tools/build.py --test` |
| **实焊降本 E24 版** | `STM32G030K6T6` (32 KiB Flash, NVM @ `0x08007800`) | 嘉立创基础库实焊 E24 阻值 (`180k/750k/1.5M/3.3M/430k`) | `prebuilt/stm32g030k6_actual/supercap_g030k6_actual.hex` & `.bin` | `python firmware/tools/build_g030k6_actual.py` |

> **安全说明**：默认 `config/calibration.json` 中 `calibrated = false`，未写入实板校准参数前固件自动保持充电、升压及两路 eFuse 禁用，仅保留 9 路 ADC/NTC 采样与串口遥测（`115200 8N1`）。实板标定流程见 [校准说明](docs/calibration.md)。

## 快速编译与宿主测试

### 1. 准备工具链（任选一种）
- **方式 A（推荐，全平台通用）**：系统 `PATH` 中安装 `arm-none-eabi-gcc`（Arm GNU Toolchain）以及主机 `clang` 或 `gcc`；构建脚本会自动发现。
- **方式 B（Windows 一键本地便携安装，不改系统 PATH）**：
  ```powershell
  powershell -NoProfile -File .\firmware\tools\bootstrap-toolchain.ps1
  ```
- **方式 C（手动指定路径）**：向构建脚本传入 `--cc <arm-none-eabi-gcc路径>` 与 `--host-cc <clang或gcc路径>`。

### 2. 编译与运行宿主 SIL 测试

```powershell
# 编译 STM32G031K8T6 标准版 + 运行全部控制与测量宿主单元测试
python firmware/tools/build.py --test

# 编译 STM32G030K6T6 实焊 E24 阻值版 + 校验 E24 分压系数与 32 KiB Flash/NVM 地址
python firmware/tools/build_g030k6_actual.py
```

也可双击 `firmware/supercap-firmware.code-workspace` 在 VS Code 中按 `Ctrl+Shift+B` 直接构建。无需 CMake。

## 核心功能一览

- **时钟与调度**：HSI 16 MHz、1 ms SysTick、10 ms 采样与控制主循环、独立看门狗（IWDG），保留 `PA13/PA14` SWD。
- **9 路 ADC 扫描与解算**：`PA0–PA7 / PB0` 9 路模拟量 + 内部 `VREFINT (IN13)` 电源电压实时修正，12-bit、160.5 周期采样；累计抽头差分重建 4 节单体电压、`INA180A2` 高侧电流换算、B3950 NTC 整数查表（`-20 ~ 125 °C`）。
- **状态机与多层保护**：`BOOT_WAIT / CHARGING / STANDBY / BACKUP / DEPLETED / FAULT`；单体 `2.60 V`、总压 `10.4 V`、电容 `55 °C`、输入 `14 V`、输出 `3 A` 软件锁存；常态提前至单体 `2.50 V` / 总压 `10.0 V` 停充；控制 `PB9 -> MODE_BST` 在 FPWM 与安全窗 Auto-PFM 间切换。
- **串口调试接口（`J5` 或 Type-C `CH340N`，`115200 8N1`）**：支持 `status`、`adc`、`log`、`clear`、`help` 命令，无绕过保护的强制开启指令。

## 相关技术文档

- [控制策略与阈值依据](docs/control-policy.md)
- [实板 ADC 校准流程](docs/calibration.md)
- [硬件引脚审计表](docs/hardware-pin-audit.md)（机器可读映射见 [config/pinmap.json](config/pinmap.json)）
- [驱动独立审查记录](docs/driver-review.md)
- [工具链说明](docs/toolchain-setup.md)
