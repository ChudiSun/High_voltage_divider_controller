# High-Voltage RC Divider Controller (`divider`)

20 kV 多档位交流阻容复合分压器 STM32F103C8T6 采集、控制与显示固件工程。

> **安全边界**：当前固件处于独立低压台架调试阶段（M1~M3）。未完成模拟前端线性验证、继电器实物真值表核准及分档标定前，**禁止接入高压主回路**，亦不得将测试换算值作为实测高压结论；信号发生器直接测试 `PA0` 时必须工作在 **High-Z（高阻）输出** 且叠加正偏置，确保全程电压严格落在 `0 ~ VDDA` 内。

---

## 一、仓库与目录结构

```text
High_voltage_divider/
├── README.md                 # 本项目说明、硬件接线与软件功能指南
├── AGENTS.md                 # AI Agent / 开发者工程约束与关键不变量
├── progress.md               # M0~M7 开发进度、编译状态与台架实测记录
├── .agent/                   # Agent Harness 规则与标准工作流
│   ├── rules/
│   │   └── stm32f1-adc-safety.md
│   └── workflows/
│       ├── build-and-verify.md
│       └── adc-bench-bringup.md
└── divider/                  # STM32CubeMX + Keil MDK-ARM 固件工程
    ├── divider.ioc           # CubeMX 配置文件 (STM32F103C8Tx)
    ├── Core/
    │   ├── Inc/              # main.h, adc.h, tim.h, dma.h, usart.h, bsp_adc.h, measurement.h, adc_debug.h
    │   └── Src/              # 外设初始化、ADC/DMA驱动、RMS/测频算法、Watch/USART2调试模块
    ├── Drivers/              # CMSIS & STM32F1xx_HAL_Driver
    └── MDK-ARM/
        └── divider.uvprojx   # Keil uVision 工程 (Arm Compiler 6 / ARMCLANG V6.22)
```

配套设计规划与当日调试日志位于上级目录：`../开发文档/STM32开发计划.docx`、`../开发文档/开发日志/`。

---

## 二、硬件连接说明（已核对源地工作室 STM32F103C8T6 核心板）

核心板对应实物为 **源地工作室（`vcc-gnd.com`）STM32F103C8T6 最小系统板**（SW-DP IDCODE `0x1BA01477`），板载 `VDDA` 直连 `VCC3V3`、`VSSA` 直连 `GND`，排针丝印 `G` 即为 `GND`。

### 1. 烧录与供电接口
| 接口 | 核心板位置 / 丝印 | 外部连接 | 注意事项 |
| :--- | :--- | :--- | :--- |
| **SWD 烧录口** | `P2` 4 针（方焊盘为 1 脚） | `1=3.3V`, `2=SWDIO (PA13)`, `3=SWDCLK (PA14)`, `4=GND` → ST-LINK | Keil `Debug` 选用 **`ST-Link Debugger`**（`SW` 模式，`Reset and Run`）；本机需安装 Keil 自带 WinUSB 驱动（`C:\MCU_Program\Keil_v5\ARM\STLink\USBDriver\dpinst_amd64.exe`） |
| **BOOT 跳线** | `P1`（`3×2` 排针） | 默认 `BOOT0=0, BOOT1=0` | 仅在旧固件锁死 SWD 时临时拨 `BOOT0=1` 救砖，烧完拨回 `0` |
| **板载 Micro-USB** | 板尾 USB 口 | 仅作 5 V 电源（接充电头）或**不插电脑** | F103 板将 `PA11/PA12` 接至此口，当前固件未开启 USB CDC，插电脑会报 `Code 43` 设备描述符请求失败；**勿与外部 5 V / ST-LINK 电源并接冲突** |

### 2. 测量、调试与预留外设引脚
| 功能 | MCU 引脚 | 核心板排针丝印 | 外部连接与电气条件 |
| :--- | :--- | :--- | :--- |
| **ADC 模拟采样输入** | `PA0` (`ADC1_IN0`) | `P3-5`（丝印 **`A0`**） | 信号发生器正极 → `A0`，负极 → **`G`**；必须设为 **`High-Z`**，叠加 **`+1.65 V`** 直流偏置（绝对禁止负压或超 `3.3 V`） |
| **PC 调试串口（可选）** | `PA2 (TX)` / `PA3 (RX)` | `P3-7` (**`A2`**) / `P3-8` (**`A3`**) | 需外接**独立 USB 转 TTL 模块**（CH340/CP2102，3.3 V 电平）：`A2 → RXD`、`A3 ← TXD`、`G ↔ GND`（115200 8N1） |
| **淘晶驰串口屏（待联调）** | `PA9 (TX)` / `PA10 (RX)` | `P4-15` (**`A9`**) / `P4-14` (**`A10`**) | 接屏 3.3 V CMOS/TTL（`PA9→屏RX`，`屏TX→PA10`）；屏供电另接独立稳压 5 V |
| **采样节拍测试点** | `PB12` (`DBG_TIMING`) | `P4-20`（丝印 **`B12`**） | 每 400 点（`0.2 s`）翻转一次，示波器应测得半周期 `200.0 ms` 方波 |
| **板载状态指示灯** | `PC13` (`LED_STATUS`) | 板载 `D2`（低电平点亮）及 `P3-2` (**`C13`**) | 正常 `500 ms` 慢闪，发生故障或无数据时 `100 ms` 快闪 |
| **继电器控制预留** | `PB0` / `PB1` | `P3-13` (**`B0`**) / `P3-14` (**`B1`**) | 当前软件禁止输出，触点真值表与 3.3 V 兼容核准前保持悬空 |

---

## 三、软件功能与核心模块

### 1. 硬件定时采集与防覆盖（`adc.c`、`tim.c`、`dma.c`、`bsp_adc.c`）
- **时钟配置**：`SYSCLK = 72 MHz`，`APB1 = 36 MHz`（`TIM3` 时钟 `72 MHz`），`APB2 = 72 MHz`，`ADCPRE = /6`（**`ADCCLK = 12 MHz`**）。
- **精确节拍采样**：`TIM3`（`PSC=71, ARR=499`）产生 `2.000 kHz` `TRGO_UPDATE` 事件触发 `ADC1`（`PA0`、`71.5` 周期采样时间、`12` 位右对齐）。
- **循环双半缓冲**：`DMA1_Channel1` 循环搬运 `uint16_t s_dma_buf[800]`（半传输/全传输各 `400` 点 = `0.2 s`），通过 `BSP_ADC_PollBlock()` 无撕裂拷出至独立工作区，自带 `overrun` 覆盖计数与 `range_epoch`/`settling` 锁定接口。
- **内部基准自测**：`BSP_ADC_MeasureVrefintMv()` 暂停连续采样后以 `239.5` 周期读取 `ADC_CHANNEL_VREFINT`（按 F103 典型值 `1.20 V` 估算 `VDDA` mV），测完自动恢复 `PA0 + TIM3_TRGO` 配置。

### 2. 测量、测频与故障诊断算法（`measurement.c`）
- **低开销 64 位整型 RMS**：循环内以 `uint32_t sum_d` 和 `uint64_t sum_d2` 累加（避免无 FPU 浮点循环与 32 位平方和溢出），计算直流偏置 `mean_adc_v` 与交流有效值 `rms_adc_ac_v`。
- **软件测频与整周期对齐**：`estimate_frequency_and_window()` 采用 **峰峰值 10% 滞回 + 过均值线线性插值** 计算 `freq_hz`，当存在 $\ge 3$ 个上升沿过零点且无削顶时自动对齐整周期窗口计算 RMS，抑制非 `50.0 Hz` 频偏造成的截断误差。
- **故障掩码（`fault_flags`）**：包含 `FAULT_CLIPPING`（`code <= 10` 或 `>= 4085` 达 2 点）、`FAULT_BIAS_DRIFT`（可选开启 `1.65 V ± 0.35 V` 偏置偏移检查）、`FAULT_DMA_OVERRUN`、`FAULT_EPOCH_MISMATCH`、`FAULT_NO_DATA`。存在任意故障时强制 `valid = 0` 且 `rms_hv_v = 0.0f`。
- **软件注入（`SIM`）**：内置 `50 Hz 2 Vpp` 正弦波与削顶波形生成器，不依赖外部硬件即可自检算法。

### 3. 当前有效测量范围（`2 kS/s`，`400` 点/块，`VDDA = 3.30 V` 参考）
- **输入瞬时电压**：`0.008 V ~ 3.292 V`（安全建议 `0.05 ~ 3.25 V`）
- **交流有效值**：约 `5 mV ~ 1.16 V_rms`（`+1.65 V` 偏置下最大不削顶正弦约 `3.28 Vpp`）
- **交流频率**：摆幅 `>= 30` 码（约 `24 mVpp`）时激活测频；最低约 **`10 Hz`**，高精度段 **`15 Hz ~ 150 Hz`**，可用上限约 **`250 Hz`**（奈奎斯特极限 `1000 Hz`）

### 4. 双通道调试机制（`adc_debug.c`）
1. **Keil `Watch 1` 在线调试（无需串口模块即可用）**：
   - 进入 Debug 运行后勾选 **`View -> Periodic Window Update`**，取消勾选右键 `Hexadecimal Display`。
   - **观测变量**：`g_dbg_last_meas`（实时结果含 `freq_hz`）、`g_dbg_adc_stats`（DMA 统计与 `vdda_vrefint_mv`）、`g_dbg_cycle_preview[40]`（1 个 50 Hz 周期波形码值）、`g_dbg_sim_sine`、`g_dbg_sim_clipped`、`g_dbg_live_tick_ms`。
   - **交互控制**：`g_dbg_cal`（可实时改 `vref_v` 实测值或开关 `check_bias_drift`）、`g_dbg_cmd_vrefint`、`g_dbg_cmd_sim`、`g_dbg_cmd_pause`、`g_dbg_cmd_reset_stats`（写 `1` 触发）。
2. **`USART2` 串口控制台（`115200 8N1`，需 USB 转 TTL）**：
   - 支持单字符指令：`h`/`?` 帮助、`m` 切换输出速率（1 Hz / 0.2 s / 静音）、`d` 导出 400 点原始 CSV（`idx,code,mv`）、`s` 运行 `SIM` 自检、`b` 开关偏置检查、`v` 测 `VREFINT`、`p` 暂停/恢复、`r` 清零计数。

---

## 四、编译与烧录

### Keil CLI 编译（`ARMCLANG V6.22`）
```powershell
$log = "D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\uv4_build.log"
Start-Process -FilePath "C:\MCU_Program\Keil_v5\UV4\UV4.exe" `
  -ArgumentList '-b', '"D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\divider.uvprojx"', '-j0', '-o', "`"$log`"" `
  -Wait -PassThru
Get-Content $log; Remove-Item $log -Force
```
- 全量重建将 `-b` 替换为 `-r`；输出镜像为 `divider/MDK-ARM/divider/divider.hex`（`divider.axf`）。
- 要求编译门禁：**`0 Error(s), 0 Warning(s)`**。

### CubeMX 重新生成注意
打开 `divider/divider.ioc` 重新生成代码时（需 CubeMX `>= 6.16.1` 与 `STM32Cube FW_F1 V1.8.7`），请确认：
1. `MX_DMA_Init()` 排在 `MX_ADC1_Init()` 之前；
2. 保留 `/* USER CODE BEGIN ... */` 代码段；
3. Keil 工程继续包含 `bsp_adc.c`、`measurement.c`、`adc_debug.c`。
