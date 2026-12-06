# 12V Supercapacitor Backup Power System (`supercap-backup-12v`)

高效、低纹波 **12 V / 1 A** 超级电容不间断备电供电系统完整开源工程（**KiCad 10 四层沉金 PCB + 嘉立创可直打 Gerber/BOM/CPL + STM32G031/G030K6 在线 BMS 固件 + 样机实板验收指南与完整报告**）。

> **硬件定版**：`PCB REV 2026-11-21C`（4 层板 `150 × 110 mm`，`JLC04161H-7628` 沉金，`0 ERC / 0 DRC`，100% 工程本地库与 3D 模型自包含，克隆即开）  
> **实板验证**：SIGLENT 示波器台架实测 — 满载放电纹波 **`17.21 mVpp`**（20 MHz 带宽）、12 V 掉电无缝切换最低压 **`11.7500 V`**（`0.000%` 过激，与仿真偏差仅 `1.7 mV`）、满载备电时长 **`> 2.5 s`**

<p align="center">
  <img src="docs/images/fig1_architecture_loss_benchmark.png" alt="系统六分区架构与损耗分解" width="96%">
</p>

---

## 核心指标（多保真仿真 vs 样机实测）

| 指标项 | 基本指标 / 发挥目标 | 10 F 闭环仿真 | 最坏 EOL (6.3 F / 68 mΩ) | 样机实板实测 |
| :--- | :--- | :---: | :---: | :---: |
| **12 V / 1 A 备电时长** | ≥ 1.0 s / **> 2.0 s** | 1.000 s *(设定窗)* | 1.000 s | **> 2.5 s** *(示波器 > 1.6 s 平直)* |
| **掉电无缝切换最低压 $V_{\min}$** | ≥ 11.0 V / **≥ 11.5 V** | 11.7417–11.7517 V | 11.7417 V | **11.7500 V** *(0.000% 过激)* |
| **1 A 满载输出纹波 $V_{\text{out,pp}}$** | ≤ 100 mVpp / **≤ 50 mVpp** | 28.99 mVpp | 28.99 mVpp | **17.21 mVpp** *(20 MHz 带宽)* |
| **备电放电效率 $\eta_{\text{dis}}$** | ≥ 80% / **> 90%** | **92.26%** *(外供 BMS 92.74%)* | 89.72% | **92.3% ~ 92.7%** |
| **端到端往返效率 $\eta_{\text{rt}}$** | ≥ 80% / **~85%** | **85.55%** *(外供 BMS 86.33%)* | **81.52%** | **85.6% ~ 86.3%** |
| **单节过充与硬件保护** | < 2.70 V *(硬限 2.60 V)* | 2.5511 V *(20/20 全通)* | 2.5511 V | **~2.08 V/节** *(实焊 22k/3k 均压)* |
| **输入过压 & 输出短路锁存** | 14 V 切断恢复 / 硬短路锁死 | 14.09 V / 1.85 ms 锁存 | 通过 | **13.8–14.1 V / ~1.85 ms 锁存复位** |

### 样机 SIGLENT 示波器实测波形

| 满载放电输出纹波（`17.21 mVpp`，20 MHz） | 12 V 掉电无缝切换与备电维持（`12.01 V -> 11.75 V`，0% 过激） |
| :---: | :---: |
| <img src="docs/images/fig11_meas_ripple_clean.png" alt="满载输出纹波实测" width="100%"> | <img src="docs/images/fig12_meas_switchover_clean.png" alt="掉电无缝切换实测" width="100%"> |

---

## 系统架构亮点（S1–S6 六分区）

- **S1 主输入与 OR-ing 检流**：`SMBJ15A` TVS + `U1 (TPS259474LRPWR)` 28 mΩ 电子保险丝（UVLO/OVLO + 短路锁存）+ `492 µF` 低阻保持电容 + 四线开尔文 `10 mΩ (RS1)` / `INA180A2` 检流。
- **S2 主动防倒灌与同步充电**：`U11 (LM74700-Q1)` + `Q9 (DMT6016LPS-13)` 主动理想二极管（相对肖特基降低 95.8% 阻断损耗）+ `U4 (PL8322)` 同步 CC/CV 降压充电器 + `4S1P 10 F / 2.7 V` 超级电容组。
- **S3 同步升压与备电开关**：`U3 (TPS61088RHLR)` 同步升压（预稳压 `11.80–11.85 V`，`PB9` 控 `MODE_BST` 兼顾 FPWM 低纹波与安全窗 PFM）+ `U2 (TPS259474LRPWR)` 备路锁存 eFuse。
- **S4 高效辅源与独立 2.6 V 逐节硬件锁存**：`U8 (TPS62177DQCR)` 3.3 V 同步降压（相对 LDO 降耗 78.4%）+ 独立于 MCU 的 `TLV1704 + REF35250 + TPS3808×2 + SN74LVC1G74/17` 四节逐节 2.6 V 硬件过压锁存子页。
- **S5 / S6 在线 BMS 主控与双域零倒灌调试**：`U5 (STM32G031K8T6 / STM32G030K6T6)` 9 路 ADC + 双路 NTC 监测 + `U9 (CH340N)` Type-C 零倒灌隔离串口。

---

## 仓库目录结构

```text
supercap-backup-12v/
├── hardware/
│   ├── kicad/                                   # KiCad 10 完整可移植工程（原理图+子页+PCB+DRU+全部本地符号/封装/3D模型）
│   └── drawings/                                # 焊接与装配对照高清 PDF（原理图、焊点装配图、4层板全视图）
├── manufacturing/
│   ├── jlcpcb/
│   │   ├── 01_JLCPCB_Gerber_4L_20261121C.zip    # 可直接上传嘉立创打板的 4 层 Gerber + 钻孔包
│   │   ├── gerbers/                             # 展开的 Gerber X2 / 钻孔文件（13 个文件）
│   │   ├── README_嘉立创打板下单指南.md           # 嘉立创 4 层叠层、阻抗、沉金与贴片核对清单
│   │   └── fab_notes.md                         # 完整 IPC-6012F Class 2 制造规范与叠层说明
│   ├── bom/                                     # 完整 BOM / CPL（原设计版 + 嘉立创降本 SMT 方案 A/B + 纯打板全手焊分渠道清单）
│   └── 3d_and_assembly/                         # 整板 3D STEP 模型、Top/Bottom 装配矢量图、钻孔图 PDF
├── firmware/
│   ├── src/ include/ linker/ config/ vendor/    # STM32G031K8T6 / STM32G030K6T6 完整 C11 固件与 CMSIS 源码
│   ├── tests/ sil/                              # 主机端控制与测量 SIL 单元测试（28/28 PASS）
│   ├── tools/                                   # 跨平台可复现构建脚本（build.py / build_g030k6_actual.py / bootstrap-toolchain.ps1）
│   ├── prebuilt/                                # 预编译可直接烧录的 HEX / BIN（G031K8 标准版 & G030K6 实焊 E24 阻值版）
│   └── docs/                                    # 控制策略、校准流程、引脚审计与工具链文档
└── docs/
    ├── 超级电容备电系统方案设计仿真与实测报告.pdf  # 完整方案设计、多保真仿真与实板测试终版报告
    ├── 实板验收测试指南.md & .png                 # T0–T9 全指标台架验收测试操作手册与速查图
    └── images/                                  # 架构图与示波器实测高清图
```

---

## 快速复用指南（下载即用）

### 1. 打开与二次开发硬件工程（KiCad 10）
1. 克隆本仓库或点击 GitHub **Code → Download ZIP** 解压。
2. 使用 **KiCad 10.0+** 打开 [`hardware/kicad/supercap-backup.kicad_pro`](hardware/kicad/supercap-backup.kicad_pro)。
3. 所有自定义符号、封装及 3D 模型均通过 `${KIPRJMOD}/libs/...` 相对路径自包含，**无需额外安装第三方库**；打开 PCB 编辑器后按 **`Alt+3`** 即可预览整板 3D 装配。

### 2. 直接打板与选配 BOM（嘉立创 JLCPCB）
1. **PCB 打板**：将 [`manufacturing/jlcpcb/01_JLCPCB_Gerber_4L_20261121C.zip`](manufacturing/jlcpcb/01_JLCPCB_Gerber_4L_20261121C.zip) 直接上传嘉立创计价页，按 [`README_嘉立创打板下单指南.md`](manufacturing/jlcpcb/README_嘉立创打板下单指南.md) 勾选 **4 层 / 1.6 mm / `JLC04161H-7628` / 90 Ω 阻抗控制 / 沉金（ENIG）/ 外 1 oz 内 0.5 oz**。
2. **BOM 与贴片方案（3 选 1）**：
   - **纯打板 + 全手焊（实板已验证最省钱）**：见 [`manufacturing/bom/全板元器件清单_纯打板全手焊_20261122.md`](manufacturing/bom/全板元器件清单_纯打板全手焊_20261122.md) 与立创/淘宝分渠道 CSV（建议顺手开顶层单面钢网）。
   - **嘉立创 SMT 降本方案 A / B**：见 [`manufacturing/bom/BOM降本替换说明与手焊清单_20261122.md`](manufacturing/bom/BOM降本替换说明与手焊清单_20261122.md)（方案 A 全贴片 / 方案 B 纯基础库 0 换料费）。
   - **原设计标准 BOM / CPL**：`manufacturing/bom/BOM-supercap-backup.csv` 与 `CPL-supercap-backup.csv`（已剔除全部 11 颗 DNP 预留件）。
   - ⚠️ **`U13` 焊接关键避坑**：原设计型号为 `REF35250QDBVRQ1`；若采用立创现货平替 `REF3425IDBVR (C187836)`（严禁 `T` 版），焊接后请短接相邻 `Pin 5–Pin 6`。

### 3. 固件烧录或从源码重新编译
- **直接烧录（SWD `J4`，基址 `0x08000000`）**：
  - 按原理图原阻值焊 `STM32G031K8T6` → 烧录 [`firmware/prebuilt/stm32g031k8/supercap_g031.hex`](firmware/prebuilt/stm32g031k8/supercap_g031.hex)
  - 按实焊 E24 降本清单焊 `STM32G030K6T6` → 烧录 [`firmware/prebuilt/stm32g030k6_actual/supercap_g030k6_actual.hex`](firmware/prebuilt/stm32g030k6_actual/supercap_g030k6_actual.hex)
- **从源码编译与运行宿主 SIL 单元测试**：
  ```bash
  # Windows 可先运行 powershell -NoProfile -File .\firmware\tools\bootstrap-toolchain.ps1
  # 或直接确保系统 PATH 中有 arm-none-eabi-gcc 与 gcc/clang
  python firmware/tools/build.py --test
  python firmware/tools/build_g030k6_actual.py
  ```
  详细构建、校准与串口命令见 [`firmware/README.md`](firmware/README.md)。

### 4. 上电调试与全指标验收
- 完整安全红线、`RV2` 预校准与 `T0–T9`（备电时长、无缝切换、20 MHz 纹波、放电/往返效率、OVLO、短路锁存与温升）测试步骤见 [`docs/实板验收测试指南.md`](docs/实板验收测试指南.md)。
- 完整设计推导、多保真仿真与实板测试数据见 [`docs/超级电容备电系统方案设计仿真与实测报告.pdf`](docs/超级电容备电系统方案设计仿真与实测报告.pdf)。

---

## License

本项目采用 [MIT License](LICENSE) 开源（部分第三方厂商/社区封装 3D 模型与 CMSIS/STM32 头文件保留各自原始开源许可证，详见 `hardware/kicad/libs/3dmodels/` 与 `firmware/vendor/`）。
