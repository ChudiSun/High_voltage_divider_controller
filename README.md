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
  * **`DC+` / `DC-`**：固定接 **外部独立 `3.3 V` 稳压电源**（**严禁接 5 V**，会过压损坏线圈；也不要从核心板 `3.3V` 脚取电以免大电流拉垮 `VDDA`）。**外部 `3.3 V` 电源 `GND`（`DC-`）必须与核心板 `G (GND)` 严格共地**——台架实测已证实若未共地，悬空漏电流会导致另两路红灯微亮且 `NO–COM` 误导通，共地后彻底消除。
  * **触发跳线**：固定插 **`COM — H`（高电平触发）**，已实测 `IN = 0 V` 或完全悬空时红灯灭、`COM–NC` 导通、`COM–NO` 断开；`IN = 3.3 V` 时红灯亮、`COM–NO` 导通。
  * **MCU 控制脚与对应档位**：3 路直接由 STM32 `3.3 V` 推挽输出驱动（`GPIO_SPEED_FREQ_LOW`，`MX_GPIO_Init()` 先预设低电平再配置输出，实测上电与 `RESET` 复位全程无误吸合毛刺）：
    * **`PB0`**（丝印 `B0`）→ **`K1 IN`**（**`20 kV`** 主通道）
    * **`PB1`**（丝印 `B1`）→ **`K2 IN`**（**`10 kV`** 通道）
    * **`PB15`**（丝印 `B15`）→ **`K3 IN`**（**`5 kV`** 通道）
    * 固件开机默认处于 **`dry_run = 1`**（虚拟仿真不输出电平），解锁 `allow_lv = 1`、`table_ok = 1` 且置 `dry_run = 0` 后方才驱动物理引脚。
  * **三路一档独立触点规划（当前默认 `RANGE_TOPO_3CH_ONEHOT_NO`, `topo = 1`）**：当前台架三路 **`COM` 并联接 `V_DIV`**、各自使用常开端——**`K1.NO → L20 (20 kV)`**、**`K2.NO → L10 (10 kV)`**、**`K3.NO → L5 (5 kV)`**；向 `g_dbg_rc_req_range` 依次输入 `1` (`5 kV`)、`2` (`10 kV`)、`3` (`20 kV`) 时，对应 **`K3 → K2 → K1`** 依次独亮且其余两路全灭，工作切档采用 **MBB 先通后断** 错峰 15 ms。*(安全注意：`topo = 1` 模式下断电/复位/故障全释放时三路 `NO` 会同时断开，仅供当前无高压台架调试；将来正式接入高压前须将 `K1` 改接 `NC` 并切回 `topo = 0` `RANGE_TOPO_3CH_FAILSAFE_MBB` 以保证掉电自动回落 `20 kV`。)*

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
   * **观测变量**：`g_dbg_last_meas`（实时结果含 `freq_hz`）、`g_dbg_adc_stats`（DMA 统计与 `vdda_vrefint_mv`）、`g_dbg_range_status`（继电器状态机、`epoch`、`dry_run`、`K1/K2/K3`、动作计数）、`g_dbg_cycle_preview[40]`（1 个 50 Hz 周期码值）、`g_dbg_sim_sine`、`g_dbg_sim_clipped`、`g_dbg_live_tick_ms`。
   * **ADC 交互控制**：`g_dbg_cal`（改 `vref_v` 或开关 `check_bias_drift`）、`g_dbg_cmd_vrefint`、`g_dbg_cmd_sim`、`g_dbg_cmd_pause`、`g_dbg_cmd_reset_stats`（写 `1` 触发）。
   * **继电器切换控制**：`g_dbg_rc_allow_lv`（写 `1` 解锁 `INIT→READY`）、`g_dbg_rc_table_ok`（写 `1` 签核真值表）、`g_dbg_rc_dry_run`（`1=干跑`，`0=物理驱动`）、`g_dbg_rc_req_range`（单次触发邮箱，写入后 `<1 ms` 自动被固件消费并清回 `0xFF`；建议直接写 **`0`=`LV` / `1`=`5kV` / `2`=`10kV` / `3`=`20kV`**，十进制与十六进制通用，若取消 `Hexadecimal Display` 也可写 `5/10/20`）、`g_dbg_rc_fault_test` / `g_dbg_rc_clear_fault`。*(注：Keil 进 `Ctrl+F5` 调试前需先按 `F8` Download 烧录，进调试后按 `F5` 运行。)*
2. **`USART2` 串口控制台（`115200 8N1`，需 USB 转 TTL）**：
   * **ADC 指令**：`h`/`?` 帮助、`m` 切换速率（1 Hz / 0.2 s / 静音）、`d` 导出 400 点 CSV、`s` `SIM` 自检、`b` 开关偏置检查、`v` 测 `VREFINT`、`p` 暂停/恢复、`r` 清零计数。
   * **切档指令**：`t` 解锁/锁定低压测试、`y` 切换 `DRY`/`REAL GPIO`、`0/1/2/3` 请求切 `LV/5kV/10kV/20kV`、`x` 注入故障回落 `20kV NC`、`c` 清除故障。

### 5. 继电器档位控制状态机（`range_control.c`）—— **已实现**
* **6 状态非阻塞状态机**：`INIT → READY → SWITCHING → SETTLING → MEASURING → FAULT`，不阻塞 `BSP_ADC_PollBlock()`。
* **双重安全门禁与防毛刺**：`gpio.c` 先预置 `PB0/PB1/PB15` 为低电平（`COM-H` 不动作）再配 `GPIO_SPEED_FREQ_LOW`；默认 `dry_run = 1` 且未签核 `table_verified` 时禁止驱动物理 GPIO；当前默认 `topo = 1`（3 路全 `NO` 独热 MBB，兼容 `topo = 0` `K1.NC` 兜底 MBB 与 `topo = 2` 2×SPDT 级联）；记录 `coil_ops[3]` 触点寿命计数。
* **DMA `epoch` 丢块联动**：切档时立即置 `settling = 1`（`valid = 0`），`SETTLING` 到期退出时调用 `BSP_ADC_FlushPending()` 并强制丢弃首块跨越边界的在途半缓冲。

### 6. 待接入模块（M4）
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
3. Keil 工程继续包含 `bsp_adc.c`、`measurement.c`、`range_control.c`、`adc_debug.c`。
