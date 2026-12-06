# STM32G031底层驱动独立审查

复核快照：2026-11-09T12:28:39.486492+00:00。只读检查C源码、链接脚本、校准配置与生成流程，并参考原厂启动文件和ST资料。本审查只更新本文，不修改源码、不执行烧录或板上测试。后续仅启动banner/遥测命令的改动不自动继承本文哈希；最终交付版本以最终构建清单为准。

本次所列P1/P2问题均已在当前代码中修复并经静态复核关闭。关闭表示代码路径已修正，不表示实板精度、保护时序或工程放行通过。

## 发现关闭记录

| 编号 | 原问题 | 当前复核与状态 |
|---|---|---|
| P1-01 | 未校准分压仍可进入自动充电 | **关闭**。main加载`sc_board_calibration`；默认`calibrated=false`立即锁定MEASUREMENT故障，再应用输出。控制入口必须满足`valid && calibrated && 新鲜`，日志中有效的名义遥测不能自动变成控制许可。 |
| P1-02 | 仅等到下一个毫秒tick，不能保证ADC调节器20µs稳定 | **关闭**。ADVREGEN与VREFEN均先置位，再等待至少两个tick差值，保证至少约1ms稳定。校准结束后的NOP等待覆盖启用间隔。 |
| P1-03 | main调用`__WFI()`却未包含CMSIS声明 | **关闭**。main调用已声明的`board_idle()`，CMSIS操作封装在包含芯片头的板级驱动中。 |
| P2-01 | IWDG配置未等待跨时钟域更新完成 | **关闭**。先CCCC启动，再5555解锁、设置PR/RLR，带20ms超时等待SR相关更新位清零后AAAA重载。超时进入安全输出且停止喂狗，复位后另有RESET故障锁定。 |
| P2-02 | UART错误字符仍进入命令缓冲 | **关闭**。ISR读出并丢弃错误字节、设置`rx_corrupt`；消费端清空队列并发0x18通知解析器，整行作废至下一个换行。日志改为peek快照且分时输出，读日志不清除RAM事件记录。 |

### 校准门控的必要性

独立计算一个合法1%电阻角点：实际四节为[2.30,2.30,2.30,2.70]V，R9取−1%、R10取+1%，R11取+1%、R12取−1%，前两路名义。第三/第四累计抽头的名义还原比例分别1.01227566与0.98579132；名义解码约[2.300,2.300,2.3847,2.4789]V，整组9.4636V。所有估算单节低于常规2.5V停充线，真实第4节却已到2.7V。尚未加入ADC误差和RC滞后。

此例作为关闭P1-01的设计依据保留。当前默认构建仍可显示名义ADC换算，但**不允许由这些未校准结果启用功率输出**。`build.py`仅在配置声明已校准且同时具有非UNASSIGNED板ID、日期、实际存在的测量证据文件时生成已校准配置，并记录SHA-256。文件存在性与哈希用于来源追溯；校准数据的物理正确性仍须由真实测量与校准审查确认。

## 新增防重试路径

main在调用`sc_init()`后、第一次`board_apply()`前检查复位原因。G031 CMSIS确认位28/29/30分别为SFTRSTF/IWDGRSTF/WWDGRSTF；这些原因锁定`SC_FAULT_RESET`，不会因看门狗或软件复位自动重新接通功率路径。手动clear仍须通过控制器的有效测量、温度、电压等守卫，不直接写GPIO。

`sc_force_fault()`进入既有fault_latch路径，使充电、升压与两路eFuse均受抑制。默认校准未完成时，`sc_measurements_control_ready()`持续为false，不能通过clear解除测量守卫。正常名义数据的`valid=true`在此只表示解码自洽，`calibrated`和新鲜度单独决定控制许可。

## 逐项静态检查

| 项目 | 本次核对结果 |
|---|---|
| GPIO映射/极性 | ADC PA0–PA7/PB0，数字输入PB1/PB2/PA8，控制PB3–PB6、LED PB7/PB8符合实际U5网表。高控制电平使Q1–Q4拉低使能。BSRR在MODER之前预置，避免初始化时先短暂放开功率路径。 |
| SWD/UART | 保留PA13/PA14；PA9/PA10为AF1，AFR偏移4/8正确。USART1 IRQn=27，与官方启动向量符号一致。BRR=139对应名义16MHz/115200，8N1配置一致。 |
| SysTick/超时 | SysTick 1ms，优先级1，USART优先级2；board_init在ADC初始化前开中断，wait_register可依赖tick。模32位时间差处理适合短超时。 |
| ADC时钟 | CKMODE_0对应PCLK/2=8MHz，LFTRIG已置位，满足10ms间歇触发的重整要求。 |
| ADC序列 | CHSELR=0x21FF，CHSELRMOD=0、SCANDIR=0，顺序IN0…8、IN13，与10通道帧和解码索引一致。配置后等待CCRDY。 |
| ADC采样 | SMP1=160.5周期，SMPSEL均0使所有通道使用SMP1。WAIT阻止覆盖尚未读出的DR；EOC轮询后立即读DR，最后确认EOS，未发现明确错序路径。 |
| ADC异常 | 初始化、EOC/EOS等待带超时；失败帧不置conversion_ok，控制入口报告测量无效。ADC失败后不自动重试，需复位，属于保守策略。 |
| 换算与校准 | VREFINT_IN13为索引9、工厂参考3000mV；抽头倍率1.178/1.732/2.580/3.490、VIN/VOUT倍率5.020及电流500mV/A与图一致。按通道增益/偏置在累计抽头差分前修正。 |
| NTC | 核对接口与比率换算；全温插值精度由root的host公式测试验证。本文不替代该测试。 |
| 看门狗 | 采样/控制循环后喂狗；初始化配置状态已等待，异常重启保持故障。超时值仍受LSI公差影响，不称精确2秒实测。 |
| 事件/串口 | 错误行拒绝；RX队列含发布/读取屏障；事件peek快照保留环形记录，20ms分时输出，覆盖计数可见。 |
| 链接/启动 | Flash64KiB、RAM8KiB与G031K8匹配；栈顶0x20002000，预留1536字节及溢出ASSERT。官方启动文件复制.data、清.bss，初始化后调用main，SysTick/USART1弱向量由C处理函数覆盖。 |

ADC最后DR读取后EOS独立清除，下一帧前还会检查ADSTART已清。静态检查未发现由此造成的错序；最终仍应在实板核对完整10通道帧、采样周期及GPIO关断响应。

## 仍然保留的硬件与验证边界

- 电容抽头使用高阻分压且各通道RC不同，先校准每路累计抽头，再评估相邻差分误差；99%建立约69.6–328.6ms的物理延时不会因软件采样快而消失。过充保护必须验证该综合延迟。
- 校准正确不代表具备容量/ESR寿命标定；电量及储能估算仍为模型值。
- MCU复位/失电时PB3–PB6外部10k下拉使Q1–Q4关闭、释放使能；固件初始化后才断言关断，不能据此宣告复位期间一直存在逐节独立硬件保护。
- ADC参考低于3V时Rev Z偏移勘误边界、VREFINT/输入误差、GPIO电平、真实eFuse复位低脉宽、PL8322停充响应及整机切换都需实板核对。
- 编译、host/SIL和实板结论分别记录。本文没有执行板级测试，也没有签署人工G_F/G2。

## 本次审查文件哈希

- `firmware/src/board_stm32g031.c` — SHA-256 `e240a0eaca9e8feb267eeb6a1a04ab0d68e4101cc7f777cde9dfe9d6e32b031d`
- `firmware/src/main.c` — SHA-256 `187f3d3069498f1faf02a25e4f50c6f9be852f412a7173997fa6f29a9622d7b2`
- `firmware/src/sc_measurements.c` — SHA-256 `455007efe7efee872dc61dceb9c7b9e57b387c95b829cc5ef9538d81a5b557b8`
- `firmware/linker/stm32g031k8.ld` — SHA-256 `ede0e50df17791d0a9b54e1cd1f4867726ed2f26d9f31feff044e6401b0928a4`
- `firmware/config/calibration.json` — SHA-256 `6a980b5308627c6cb1426b718de106ffd8d3b9ad56c549a3266d63e41cc4f91c`
- `firmware/tools/build.py` — SHA-256 `d09c3c42deb2fb6bb71e9bad3e60be81f2876c27f89ea970994635ae06430581`

## 原厂依据

- [ST STM32G031 DS12992](https://www.st.com/resource/en/datasheet/stm32g031k8.pdf)
- [ST ADC LL：启动延时、LFTRIG、CCRDY、WAIT](https://github.com/STMicroelectronics/stm32g0xx-hal-driver/blob/master/Inc/stm32g0xx_ll_adc.h)
- [ST IWDG HAL：初始化与状态等待](https://github.com/STMicroelectronics/stm32g0xx-hal-driver/blob/master/Src/stm32g0xx_hal_iwdg.c)
- [ST ES0487 Rev6器件勘误](https://www.st.com/resource/en/errata_sheet/es0487-stm32g031x4x6x8-device-errata-stmicroelectronics.pdf)
