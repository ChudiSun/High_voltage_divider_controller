# High-Voltage RC Divider Controller (`divider`)

20 kV 多档位交流阻容复合分压器 STM32F103C8T6 采集、控制与显示固件工程。

> **安全边界**：当前固件处于独立低压台架调试阶段（M1~M3 及继电器离线验证）。未完成模拟前端线性验证、继电器实物真值表核准及分档标定前，**禁止接入高压主回路**，亦不得将测试换算值作为实测高压结论；**当前 V3 主分压器串联拓扑严禁带高压热切档**；信号发生器直接测试 `PA0` 时必须工作在 **High-Z（高阻）输出** 且叠加正偏置，确保全程电压严格落在 `0 ~ VDDA` 内。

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

## 二、硬件连接说明

### 1. STM32F103C8T6 核心板（已核对源地工作室 `vcc-gnd.com` 版）
* 芯片丝印确认：`STM32F103C8T6`（SW-DP IDCODE `0x1BA01477`）；板载 `VDDA` 直连 `VCC3V3`，`VSSA` 直连 `GND`，排针丝印 `G` 即为 `GND`。

| 接口 / 功能 | MCU 引脚 | 核心板排针丝印 | 外部连接与电气条件 |
| :--- | :--- | :--- | :--- |
| **SWD 烧录调试** | `PA13/PA14` | `P2`（方焊盘为 1 脚） | `1=3.3V`, `2=SWDIO`, `3=SWDCLK`, `4=GND` → ST-LINK（Keil 用 `ST-Link Debugger`, `Reset and Run`；本机需装 Keil `USBDriver\dpinst_amd64.exe`） |
| **BOOT 跳线** | `BOOT0/1` | `P1`（`3×2` 排针） | 默认 `BOOT0=0, BOOT1=0`；仅在旧固件锁死 SWD 时临时拨 `BOOT0=1` |
| **板载 Micro-USB** | `PA11/PA12` | 板尾 USB 口 | 当前固件**未开启 USB CDC**，插电脑会报 `Code 43` 设备描述符请求失败；仅可作 5 V 供电口（且勿与 ST-LINK / 外部电源并接） |
| **ADC 模拟采样** | `PA0` (`ADC1_IN0`) | `P3-5`（**`A0`**） | 信号发生器正极 → `A0`，负极 → **`G`**；必须设 **`High-Z`**，叠加 **`+1.65 V`** 偏置（严禁负压或超 `3.3 V`） |
| **PC 调试串口（可选）** | `PA2/PA3` (`USART2`) | `P3-7`(**`A2`**) / `P3-8`(**`A3`**) | 接**独立 USB 转 TTL 模块**（3.3 V）：`A2→RXD`、`A3←TXD`、`G↔GND`（115200 8N1） |
| **淘晶驰串口屏（待联调）** | `PA9/PA10` (`USART1`) | `P4-15`(**`A9`**) / `P4-14`(**`A10`**) | 接屏 3.3 V CMOS/TTL（`PA9→屏RX`，`屏TX→PA10`）；屏供电另接独立稳压 5 V |
| **采样节拍测试点** | `PB12` (`DBG_TIMING`) | `P4-20`（**`B12`**） | 每 400 点（`0.2 s`）翻转一次，示波器测得半周期应为 `200.0 ms` |
| **状态指示灯** | `PC13` (`LED_STATUS`) | 板载 `D2`（低电平点亮）及 `P3-2`(**`C13`**) | 正常 `500 ms` 慢闪，故障或无数据时 `100 ms` 快闪 |

### 2. 继电器模块（已核对实物：`SRD-03VDC-SL-C` 3.3 V 版本）
* **关键确认**：实物蓝色继电器型号为 **`SRD-03VDC-SL-C`**（3 V 线圈，非 5 V `05VDC`），已离线验证高/低电平触发均可在 `3.3 V` 下可靠动作。
* **供电与触发规则**：
  * **`DC+` / `DC-`**：固定接 **外部独立 `3.3 V` 稳压电源**（**严禁接 5 V**，会过压损坏线圈；也不要从核心板 `3.3V` 脚取电以免大电流拉垮 `VDDA`），只将 `DC-` 与核心板 **`G (GND)`** 共地。
  * **触发跳线**：推荐固定插 **`COM — H`（高电平触发）**，`IN = 0 V` 释放（`COM–NC` 导通），`IN = 3.3 V` 吸合（`COM–NO` 导通）。
  * **MCU 控制脚（预留）**：因模块本身工作在 `3.3 V` 无 5 V 倒灌风险，沿用原计划预留脚 **`PB0`（丝印 `B0`）与 `PB1`（丝印 `B1`）**；在软件 `range_control` 编写及真值表核准前暂不连线。
  * **三档 Fail-Safe 触点规划（2×SPDT 级联）**：`K1.COM` 接 `V_DIV`，`K1.NC → L20 (20 kV)`、`K1.NO → K2.COM`；`K2.NC → L10 (10 kV)`、`K2.NO → L5 (5 kV)`。线圈全释放（掉电/复位）时默认回落至最安全的 `20 kV` 档。

---

## 三、软件功能与核心模块

### 1. 硬件定时采集与防覆盖（`adc.c`、`tim.c`、`dma.c`、`bsp_adc.c`）—— **已实现**
* **时钟配置**：`SYSCLK = 72 MHz`，`APB1 = 36 MHz`（`TIM3` 时钟 `72 MHz`），`APB2 = 72 MHz`，`ADCPRE = /6`（**`ADCCLK = 12 MHz`**）。
* **精确节拍采样**：`TIM3`（`PSC=71, ARR=499`）产生 `2.000 kHz` `TRGO_UPDATE` 事件触发 `ADC1`（`PA0`、`71.5` 周期采样时间、`12` 位右对齐）。
* **循环双半缓冲**：`DMA1_Channel1` 循环搬运 `uint16_t s_dma_buf[800]`（半/满各 `400` 点 = `0.2 s`），通过 `BSP_ADC_PollBlock()` 无撕裂拷出至独立工作区，自带 `overrun` 覆盖计数与 `BSP_ADC_SetRangeContext()` / `BSP_ADC_FlushPending()` 切档同步接口。
* **内部基准自测**：`BSP_ADC_MeasureVrefintMv()` 暂停连续采样后以 `239.5` 周期读取 `ADC_CHANNEL_VREFINT`（按 F103 典型值 `1.20 V` 估算 `VDDA` mV），测完自动恢复 `PA0 + TIM3_TRGO` 配置。

### 2. 测量、测频与故障诊断算法（`measurement.c`）—— **已实现**
* **低开销 64 位整型 RMS**：循环内以 `uint32_t sum_d` 和 `uint64_t sum_d2` 累加，计算直流偏置 `mean_adc_v` 与交流有效值 `rms_adc_ac_v`。
* **软件测频与整周期对齐**：`estimate_frequency_and_window()` 采用 **峰峰值 10% 滞回 + 过均值线线性插值** 计算 `freq_hz`，并在 `clip_cnt < 2` 且存在 $\ge 3$ 个上升沿过零点时自动以首尾过零点整周期区间重算均值与 RMS，消除非 `50.0 Hz` 频偏截断误差。
* **故障掩码（`fault_flags`）**：含 `FAULT_CLIPPING`（`code <= 10` 或 `>= 4085` 达 2 点）、`FAULT_BIAS_DRIFT`（可选开启 `1.65 V ± 0.35 V` 检查）、`FAULT_DMA_OVERRUN`、`FAULT_EPOCH_MISMATCH`、`FAULT_NO_DATA`。存在故障时强制 `valid = 0`、`rms_hv_v = 0.0f`。
* **软件注入（`SIM`）**：内置 `50 Hz 2 Vpp` 正弦波与削顶波形生成器。

### 3. 当前有效测量范围（`2 kS/s`，`400` 点/块，`VDDA = 3.30 V` 参考）
* **输入瞬时电压**：`0.008 V ~ 3.292 V`（安全建议 `0.05 ~ 3.25 V`）
* **交流有效值**：约 `5 mV ~ 1.16 V_rms`（`+1.65 V` 偏置下最大不削顶正弦约 `3.28 Vpp`）
* **交流频率**：摆幅 `>= 30` 码（约 `24 mVpp`）时激活测频；最低约 **`10 Hz`**，高精度段 **`15 Hz ~ 150 Hz`**，可用上限约 **`250 Hz`**（奈奎斯特极限 `1000 Hz`）

### 4. 双通道调试机制（`adc_debug.c`）—— **已实现**
1. **Keil `Watch 1` 在线调试（无需串口模块即可用）**：
   * 进入 Debug 运行后勾选 **`View -> Periodic Window Update`**，右键取消勾选 `Hexadecimal Display`。
   * **观测变量**：`g_dbg_last_meas`（实时结果含 `freq_hz`）、`g_dbg_adc_stats`（DMA 统计与 `vdda_vrefint_mv`）、`g_dbg_cycle_preview[40]`（1 个 50 Hz 周期码值）、`g_dbg_sim_sine`、`g_dbg_sim_clipped`、`g_dbg_live_tick_ms`。
   * **交互控制**：`g_dbg_cal`（可实时改 `vref_v` 实测值或开关 `check_bias_drift`）、`g_dbg_cmd_vrefint`、`g_dbg_cmd_sim`、`g_dbg_cmd_pause`、`g_dbg_cmd_reset_stats`（写 `1` 触发）。
2. **`USART2` 串口控制台（`115200 8N1`，需 USB 转 TTL）**：
   * 支持单字符指令：`h`/`?` 帮助、`m` 切换输出速率（1 Hz / 0.2 s / 静音）、`d` 导出 400 点原始 CSV（`idx,code,mv`）、`s` 运行 `SIM` 自检、`b` 开关偏置检查、`v` 测 `VREFINT`、`p` 暂停/恢复、`r` 清零计数。

### 5. 待接入模块（已定案、待编码/联调）
* **`range_control` 继电器档位状态机（M5）**：表驱动 + `dry_run` 干跑 + 非阻塞状态机（`INIT → READY → SWITCHING → SETTLING → MEASURING → FAULT`），上电先写不动作电平再配置 `PB0`/`PB1`，切档期间通过 `BSP_ADC_SetRangeContext()` 与 `BSP_ADC_FlushPending()` 丢弃过渡块。待确认继电器通道数与 `COM-H` 悬空释放测试后实现。
* **`hmi` 串口屏通信模块（M4）**：基于 `USART1`（9600/115200）的 256 B 环形缓冲、淘晶驰 `65` 触摸弹起事件解析与限频非阻塞刷新。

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
* 全量重建将 `-b` 替换为 `-r`；输出镜像为 `divider/MDK-ARM/divider/divider.hex`（`divider.axf`）。
* 要求编译门禁：**`0 Error(s), 0 Warning(s)`**。

### CubeMX 重新生成注意
打开 `divider/divider.ioc` 重新生成代码时（需 CubeMX `>= 6.16.1` 与 `STM32Cube FW_F1 V1.8.7`），请确认：
1. `MX_DMA_Init()` 排在 `MX_ADC1_Init()` 之前；
2. 保留 `/* USER CODE BEGIN ... */` 代码段；
3. Keil 工程继续包含 `bsp_adc.c`、`measurement.c`、`adc_debug.c`。
