# supercap-backup Rev 2026-11-21C 制造说明

- 日期：2026-11-21
- 负责人：Hardware Engineering
- 板厂：JLCPCB（profile：嘉立创标准（1–32 层））
- 性能规范：IPC-6012F Class 2
- 设计依据：IPC-2221C、IPC-7351B、IPC-2152、IPC-2141A
- 安规依据：-

> 本说明由 pcb-layout-engineering 从 pcb_layout.yaml 生成；下单前请按板厂当期能力页与工程评审意见复核。

## 1. 板材与叠层

- 板材：FR-4，Tg：TG150
- 层数：4 层
- 板厚：1.6 mm ±0.1
- 外层铜厚：1 oz（成品下限约 35.0 µm）
- 内层铜厚：0.5 oz（成品下限约 17.5 µm）
- 表面处理：ENIG
- 阻焊/丝印：green / white

### 叠层表

| 层 | 类型 | 厚度 | 铜厚 | εr | 说明 |
|---|---|---|---|---|---|
| F.Cu | copper | 0.035 mm | 1 oz | - |  |
| Prepreg 7628 | dielectric | 0.21 mm | - | 4.5 |  |
| In1.Cu | copper | 0.015 mm | 0.5 oz | - |  |
| Core | dielectric | 1.065 mm | - | 4.5 |  |
| In2.Cu | copper | 0.015 mm | 0.5 oz | - |  |
| Prepreg 7628 | dielectric | 0.21 mm | - | 4.5 |  |
| B.Cu | copper | 0.035 mm | 1 oz | - |  |

## 2. 布线/电气

- 最小线宽/线距：0.2 mm / 0.15 mm
- 最小孔径：0.3 mm；厚径比 ≤8:1
- 过孔环宽：≥0.1 mm（板厂下限 ≥0.05 mm）；PTH 焊盘环宽：≥0.18 mm（板厂下限 ≥0.15 mm）；孔到孔 ≥0.3 mm
- 板边铜避让：≥0.5 mm（V-CUT 另按 ≥0.4 mm）
- 阻焊开窗：单边 0.05 mm；阻焊桥 ≥0.1 mm

### Netclass

| Netclass | 间距 | 线宽 | 过孔直径/孔径 |
|---|---|---|---|
| Default | 0.15 mm | 0.22 mm | 0.6 mm / 0.3 mm |
| Power | 0.25 mm | 1 mm | 0.8 mm / 0.4 mm |
| Storage | 0.25 mm | 1.2 mm | 0.8 mm / 0.4 mm |
| Switch_Node | 0.25 mm | 1 mm | 0.8 mm / 0.4 mm |
| eFuse_Output | 0.25 mm | 1 mm | 0.8 mm / 0.4 mm |
| Ground | 0.22 mm | 0.4 mm | 0.6 mm / 0.3 mm |
| Aux_Power_3V3 | 0.2 mm | 0.35 mm | 0.6 mm / 0.3 mm |
| Analog_Sense | 0.22 mm | 0.22 mm | 0.6 mm / 0.3 mm |
| eFuse_ILM | 0.22 mm | 0.25 mm | 0.6 mm / 0.3 mm |
| USB_DIFF | 0.2 mm | 0.27 mm | 0.6 mm / 0.3 mm |

### 载流

| 网络 | 电流 | 允许温升 | 层 |
|---|---|---|---|
| /VIN_F | 3.0 A | 10 ℃ | outer |
| /VIN_CH | 2.5 A | 10 ℃ | outer |
| /VBUS_RAW | 4.0 A | 10 ℃ | outer |
| /VBUS | 4.0 A | 10 ℃ | outer |
| /TAP1 | 4.0 A | 10 ℃ | outer |
| /TAP2 | 4.0 A | 10 ℃ | outer |
| /TAP3 | 4.0 A | 10 ℃ | outer |
| /SW_BST | 4.5 A | 10 ℃ | outer |
| /SW_CHG | 2.5 A | 10 ℃ | outer |
| /VBOOST | 3.0 A | 10 ℃ | outer |
| /VOUT | 3.0 A | 10 ℃ | outer |
| /VOUT_LOAD | 3.0 A | 10 ℃ | outer |
| /V3V3 | 0.5 A | 10 ℃ | outer |

### 电压/安规

| 网络 | 电压 | AC RMS | 污染等级 | 材料组 | 绝缘 |
|---|---|---|---|---|---|
| /VIN_F | 18 V | 否 | 2 | II | functional |
| /VBUS_RAW | 12 V | 否 | 2 | II | functional |
| /VBUS | 12 V | 否 | 2 | II | functional |
| /VBOOST | 15 V | 否 | 2 | II | functional |
| /VOUT | 18 V | 否 | 2 | II | functional |

### 阻抗

| 名称 | 类型 | 目标 | 公差 | 网络 | 参考层 |
|---|---|---|---|---|---|
| USB_DIFF | differential | 90 Ω | ±10.0% | Net-(U9-UD+), Net-(U9-UD-) | In1.Cu |

## 3. 过孔与特殊工艺

- 通孔/盲埋孔/微孔：按叠层与钻孔文件；盲埋孔层别见钻孔表。
- 塞孔/填平：BGA 下方与散热焊盘下按需树脂塞孔 + 电镀填平。
- 背钻：如启用，按图纸标注背钻层、允许残端、背钻孔径。
- 其他：金手指/半孔/压接/盲槽/厚铜/铝基按项目图纸。

## 4. 拼板与装配

- 拼板方式：none
- 工艺边：5 mm（SMT 建议 5 mm）
- 全局 Mark：3 个；局部 Mark 按 QFP/BGA 增设
- 定位孔：4 个，孔径 2 mm
- V-CUT 角度：25°；拼板间距 2 mm

## 5. 检验与验收

- 验收：IPC-6012F Class 2 + IPC-A-600M
- 孔铜：Class 2 按 IPC-6012F（Class 2 平均 20 µm / Class 3 平均 25 µm）
- 环宽/破环：Class 3 外层 ≥0.05 mm、内层 ≥0.025 mm，不允许破环/相切；以板厂能力与规范较严者为准
- 切片/阻抗：按批次抽检；阻抗附连板 TDR；可焊性/离子污染按项目要求
- 包装/存储：IPC-1601 防潮包装；注意表面处理可焊性有效期

## 6. 文件清单

- Gerber X2 & 钻孔：`manufacturing/jlcpcb/gerbers/`
- 嘉立创一键打板打包：`manufacturing/jlcpcb/01_JLCPCB_Gerber_4L_20261121C.zip`
- BOM：`manufacturing/bom/BOM-supercap-backup.csv`（另有降本 SMT 方案 A/B 与纯手焊清单）
- CPL：`manufacturing/bom/CPL-supercap-backup.csv`
- 整板 3D STEP 与装配视图：`manufacturing/3d_and_assembly/`

## 7. 订单备注（可直接粘贴）

```text
产品：supercap-backup Rev 2026-11-21C
性能规范：IPC-6012F Class 2
板材：FR-4，Tg TG150
层数/板厚：4 层，1.6 mm
铜厚：外层 1 oz，内层 0.5 oz
最小线宽/线距：0.2 mm / 0.15 mm
最小孔径：0.3 mm
表面处理：ENIG
阻焊/丝印：green / white
阻抗：按配置表，公差 ±10%
拼板：none，工艺边 5 mm
验收：IPC-6012F + IPC-A-600M
```
