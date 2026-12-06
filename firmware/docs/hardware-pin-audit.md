# STM32G031K8T6 固件引脚核对

核对日期：2026-11-09。目标为现有原理图 U5 裸芯片方案 B（LQFP32，7×7 mm）。本审计不修改嘉立创工程，不执行烧录或板上测试。

已逐项核对 `drawing-config.json`、`design-spec.json` 与导出的 `supercap-backup.net`：U5 的全部32个物理引脚一致；当前交付目录这三份文件也与仿真输入快照一致。网络大小写以网表 `BUS_OV_N` 为准。未发现引脚、ADC通道、串口或SWD复用冲突。文件SHA-256与机器可读结果见 [pinmap.json](../config/pinmap.json)。

## 实际连接

| 物理引脚 | ST引脚名 | 网表网络 | 功能 |
|---|---|---|---|
| 1 | PB9 | NC | unused_analog |
| 2 | PC14-OSC32IN | NC | unused_analog |
| 3 | PC15-OSC32OUT | NC | unused_analog |
| 4 | VDD/VDDA | V3V3 | power |
| 5 | VSS/VSSA | GND | ground |
| 6 | PF2-NRST | NRST | external_reset |
| 7 | PA0 | ADC_C1 | PA0 ADC1_IN0 |
| 8 | PA1 | ADC_C2 | PA1 ADC1_IN1 |
| 9 | PA2 | ADC_C3 | PA2 ADC1_IN2 |
| 10 | PA3 | ADC_C4 | PA3 ADC1_IN3 |
| 11 | PA4 | ADC_VIN | PA4 ADC1_IN4 |
| 12 | PA5 | ADC_VOUT | PA5 ADC1_IN5 |
| 13 | PA6 | ADC_IOUT | PA6 ADC1_IN6 |
| 14 | PA7 | ADC_NTC1 | PA7 ADC1_IN7 |
| 15 | PB0 | ADC_NTC2 | PB0 ADC1_IN8 |
| 16 | PB1 | VIN_OK | PB1 GPIO input |
| 17 | PB2 | BUS_OV_N | PB2 GPIO input |
| 18 | PA8 | PG_MAIN | PA8 GPIO input |
| 19 | PA9 | UART_TX | PA9 USART1_TX AF1 |
| 20 | PC6 | NC | unused_analog |
| 21 | PA10 | UART_RX | PA10 USART1_RX AF1 |
| 22 | PA11[PA9] | NC | unused_analog |
| 23 | PA12[PA10] | NC | unused_analog |
| 24 | PA13 | SWDIO | PA13 SYS_SWDIO AF0 |
| 25 | PA14-BOOT0 | SWCLK | PA14-BOOT0 SYS_SWCLK AF0 |
| 26 | PA15 | NC | unused_analog |
| 27 | PB3 | CHG_DIS | PB3 GPIO output |
| 28 | PB4 | EFUSE1_RST | PB4 GPIO output |
| 29 | PB5 | EFUSE2_RST | PB5 GPIO output |
| 30 | PB6 | BOOST_DIS | PB6 GPIO output |
| 31 | PB7 | LED_BKP | PB7 GPIO output |
| 32 | PB8 | LED_FLT | PB8 GPIO output |

ADC_C1–C4是串联电容组的累计抽头，不是四节各自相对地电压。先分别按R5/R6、R7/R8、R9/R10、R11/R12还原 TAP1/TAP2/TAP3/VBUS_RAW，再做相邻差分得到单体电压。第1节等于TAP1，其余为相邻抽头之差。各路分压公差、ADC误差及不同RC延迟都会进入相减误差预算。

## MCU、时钟与调试

目标 x8 器件有64 KiB Flash、8 KiB SRAM；链接区分别从0x08000000与0x20000000开始。原理图没有外部晶振，适合使用HSI16，固件应明确设置时钟树。不要使能PA9/PA10到PA11/PA12的重映射；USART1使用实际19/21脚，AF1。PA13/PA14保留给SWD；PA14与BOOT0共脚，图中R64下拉接在同一个SWCLK网络。启动选项字节需在实物读回，编译不代表已设置。

J4为SWD：1=3.3V参考，2=SWDIO，3=SWCLK，4=NRST，5=GND。J5为3.3V电平串口：1=TX，2=RX，3=GND。U5方案B和J3外接最小系统板方案A不得同时装配；此固件引脚目标不自动适配任意外接板。

## 控制电平与上电边界

PB3/CHG_DIS、PB4/EFUSE1_RST、PB5/EFUSE2_RST、PB6/BOOST_DIS均为高电平有效：GPIO输出高使2N7002导通，把对应CHG_EN、EN1、EN2、EN_BST拉低。eFuse复位为先保持EN低、再释放，不是单纯输出一个高电平宣告复位完成。PB7/PB8高电平点亮备电/故障LED。VIN_OK、BUS_OV_N、PG_MAIN均以高电平为健康状态；BUS_OV_N低表示总压比较器过压动作。

R54–R57在MCU复位或未上电时将控制MOS栅极拉低，所以该期间MOS释放对应使能网络，不能靠固件保证MCU启动前逐节过压停充。固件应先预置输出锁存位再切换GPIO输出模式，尽早断言必要关断，并在采样有效后决定释放；这仍不取代独立硬件保护。

## ADC依据

VREFINT在STM32G0映射到 **ADC_IN13**，不可照搬其他STM32系列的IN17。工厂12位校准数从地址 **0x1FFF75AA** 读取16位值，标定参考为3000 mV；供电估算为 `VDDA_mV=3000×VREFINT_CAL/VREFINT_ADC`。应对0、擦除值、范围异常及采样超时判无效，避免除零或把损坏数据当有效电压。

采样时间最长160.5 ADC周期；HSI16下ADC同步PCLK/2时为8 MHz，采样窗约20.06 µs，12位转换另加12.5周期。内部基准启用后至少等待12 µs，ADC内部调节器启动至少20 µs，再完成硬件校准和ADRDY检查。ADC采样时间不能消除外部滤波器的建立延时；此前模型的99%建立约69.6–328.6 ms，软件还要考虑轮询/数字滤波/停充执行延迟。

电容抽头分压源阻远高于数据表35 MHz条件、最长采样所列50 kΩ最大RAIN；100 nF局部储能电容和较低ADC时钟有帮助，但并未形成板上精度保证。应测试跨通道残留、供电、输入漏电、分压公差与保护阈值裕量。ADC_IOUT来自INA180A2（增益50）与10 mΩ采样电阻，名义500 mV/A。NTC为10 kΩ上拉、R25=10 kΩ、B=3950，应优先做供电比率换算与开短路诊断。

10 ms周期扫描可采用固定升序通道模式（CHSELRMOD=0、SCANDIR=0），选择0–8及13，通道掩码0x21FF，共10次转换；此模式的序列长度由置位通道数决定，不受全可配置模式最多8个rank的限制。更新序列后需等待CCRDY，并对EOC、EOS及转换完成设置超时。auto-wait可用于轮询读取，避免CPU读取较慢造成数据覆盖。

数据表tIDLE给出不重整时允许的转换间隔最大100 µs。10 ms间歇触发应在ADC禁用时配置 **CFGR2.LFTRIG=1**（低频触发），由硬件在启动前插入2个ADC时钟重整；不需要靠每帧ADDIS/ADEN替代该功能。auto-wait模式仅首个转换启动插入该重整。此机制见官方ADC LL的`LL_ADC_SetTriggerFrequencyMode`说明。

## 与驱动相关的勘误

已查ES0487 Rev6。配置ADC_CFGR1前应禁用ADC，否则RES字段会复位为12位；扫描读取需防EOC读取与下一次转换相遇的漏报OVR情形。单通道按次转换比依赖高速轮询扫描更容易限定读取时序。

Rev Z（DBGMCU REV_ID=0x1001）在参考电压低于3V且CALFACT为端点时可能出现额外偏移；Rev Y（0x1003）没有该项。正常3.3V系统满足该条的>3V规避条件；供电低于阈值时不能继续沿用正常ADC误差保证。不要仅凭芯片型号推断实际硅版本或选项字节状态。

## 官方依据

- [ST DS12992 Rev4，2025年6月，图7/第33页及ADC表格](https://www.st.com/resource/en/datasheet/stm32g031k8.pdf)
- [ST RM0444 ADC章节](https://www.st.com/resource/en/reference_manual/rm0444-stm32g0x1-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)
- [ST官方LQFP32引脚数据库](https://github.com/STMicroelectronics/STM32_open_pin_data/blob/master/mcu/STM32G031K(4-6-8)Tx.xml)
- [ST官方ADC LL头：校准地址、内部通道、采样与稳定时间](https://github.com/STMicroelectronics/stm32g0xx-hal-driver/blob/master/Inc/stm32g0xx_ll_adc.h)
- [ST官方G031 CMSIS寄存器头](https://github.com/STMicroelectronics/cmsis-device-g0/blob/master/Include/stm32g031xx.h)
- [ST ES0487 Rev6器件勘误](https://www.st.com/resource/en/errata_sheet/es0487-stm32g031x4x6x8-device-errata-stmicroelectronics.pdf)

本结果只确认固件目标与已画原理图连接一致，不宣告PCB布线、芯片时序、ADC绝对精度或实板保护已通过。
