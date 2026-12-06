# 固件编译工具链

本工程使用 VS Code 调用项目构建脚本；编译器为项目本地的 Arm GNU Toolchain，宿主软件在环测试使用 LLVM-MinGW。VS Code 本身不是编译器。工具链放在仓库根目录 `.tools/toolchains/`，不修改系统 PATH 或注册表，不安装驱动。

## 固定版本与来源

| 用途 | 包与版本 | 原始来源 | SHA-256 |
|---|---|---|---|
| STM32G031K8，Cortex-M0+ | Arm GNU Toolchain 14.3.rel1，Windows mingw-w64-i686 / arm-none-eabi | [Arm下载](https://developer.arm.com/-/media/Files/downloads/gnu/14.3.rel1/binrel/arm-gnu-toolchain-14.3.rel1-mingw-w64-i686-arm-none-eabi.zip) | `836ebe51fd71b6542dd7884c8fb2011192464b16c28e4b38fddc9350daba5ee8` |
| Windows宿主C测试 | LLVM-MinGW 20260908 UCRT x86_64，LLVM 23.1.1 | [项目正式发布](https://github.com/mstorsjo/llvm-mingw/releases/tag/20260908) | `1bcf74d06b724aeecaa6412ca85f5b26fb1da770e7cdcefa9263c9c5c3ad34b6` |

Arm归档哈希取自同一官方URL附加`.sha256asc`的64位十六进制校验文件；LLVM-MinGW取自GitHub release asset的SHA-256 digest。下载后验证完整归档的哈希才解压。归档保留在`.tools/toolchains/_archives/`。

这里选择固定可复现版本，不宣称它们是当前最新发行版。[Arm官方页面](https://developer.arm.com/Tools%20and%20Software/GNU%20Toolchain)说明发行地址已经迁往Arm GitLab；既有14.3.rel1官方归档仍可下载。

## 工具链发现优先级

构建脚本按以下顺序自动查找编译器（支持 Windows / Linux / macOS）：

1. 命令行显式传参：`--cc <arm-none-eabi-gcc>` 与 `--host-cc <clang|gcc>`；
2. 仓库本地便携工具链：`.tools/toolchains/`（Windows 下可运行 `bootstrap-toolchain.ps1` 一键下载固定版本）；
3. 系统环境变量 `PATH` 中的 `arm-none-eabi-gcc` 与 `clang`/`gcc`/`cc`。

## 恢复工具链

在仓库根目录执行：

```powershell
powershell -NoProfile -File .\firmware\tools\bootstrap-toolchain.ps1
```

脚本下载固定官方归档、校验SHA-256、解压并探测编译器版本。已有编译器则直接复用。不会自动烧录芯片。

实际固件构建和SIL入口以`firmware/README.md`及构建脚本为准。`.tools`内的工具链二进制不应提交Git；源码、脚本、哈希及测试结果可以独立保存。

## 本机编译探针与路径约束

已实际用Arm GCC完成`-mcpu=cortex-m0plus -mthumb`的编译、链接与Intel HEX导出；`objdump`确认ELF为`armv6s-m`，宿主Clang编译的C程序也已在Windows成功执行。探针保存在`.tools/toolchains/_smoke/`。这些是工具链可用性证据，不是目标固件已在板上运行的证据。

本机Arm链接器对含中文的绝对输出路径出现乱码并失败。固定构建工作目录，给源文件、`-I`、链接脚本和输出文件传相对路径后编译链接成功；编译器可执行文件本身仍可使用绝对路径。构建脚本须保留这一做法，无需移动中文工程目录。
