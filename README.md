# High-Voltage RC Divider Controller (`divider`)

20 kV 多档位交流阻容复合分压器 STM32F103C8T6 采集、控制与显示固件工程。

> **安全边界**：当前固件处于独立低压台架开发与调试阶段（M2/M3）。未完成模拟前端线性验证、继电器实物真值表核准及分档标定前，**禁止接入高压主回路**，亦不得将测试换算值作为实测高压结论。

---

## 目录结构

```text
High_voltage_divider/
├── README.md                 # 本项目说明与快速上手指南
├── AGENTS.md                 # AI Agent / 开发者工程约束与关键不变量
├── progress.md               # M0~M7 开发进度、编译状态与台架测试记录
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
    │   └── Src/              # 外设初始化、ADC/DMA驱动、RMS算法、USART2调试控制台
    ├── Drivers/              # CMSIS & STM32F1xx_HAL_Driver
    └── MDK-ARM/
        └── divider.uvprojx   # Keil uVision 工程 (Arm Compiler 6 / ARMCLANG V6.22)
```

配套设计规划文档位于上级目录：`../开发文档/STM32开发计划.docx`。

---

## 硬件引脚与外设规划

| 功能 | MCU 引脚 | 外设与关键参数 | 说明 |
| :--- | :--- | :--- | :--- |
| 模拟电压采样 | `PA0` (`ADC1_IN0`) | 12 位右对齐，`ADCCLK = 12 MHz`，`71.5` 周期 | 由 `TIM3_TRGO` 硬件触发 |
| 采样节拍定时 | 内部 | `TIM3`，`PSC = 71`，`ARR = 499`，`TRGO = Update` | 精确 **2.000 kS/s**（0.5 ms/点） |
| 采样搬运 | 内部 | `DMA1_Channel1`，Circular，HalfWord，800 点缓冲 | 半/满各 400 点（0.2 s/块，50 Hz 10 周期） |
| 串口屏通信 | `PA9 (TX)` / `PA10 (RX)` | `USART1`，9600 bps，8N1，3.3 V CMOS/TTL | 预留接 TJC4827T143 串口屏 |
| PC 调试日志 | `PA2 (TX)` / `PA3 (RX)` | `USART2`，115200 bps，8N1 | M2/M3 交互调试与 CSV 导出 |
| 节拍测试点 | `PB12` (`DBG_TIMING`) | 推挽输出 | 每次 DMA 半/全完成翻转（脉宽 200.0 ms） |
| 状态指示灯 | `PC13` (`LED_STATUS`) | 推挽输出 | 正常 500 ms 慢闪，故障 100 ms 快闪 |
| 继电器预留 | `PB0` / `PB1` | 当前未使能 | 需核准触点真值表及电平兼容后启用 |

---

## 编译与烧录

### 命令行编译（Keil uVision + ARMCLANG V6.22）
```powershell
Start-Process -FilePath "C:\MCU_Program\Keil_v5\UV4\UV4.exe" `
  -ArgumentList '-b', '"D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\divider.uvprojx"', '-j0', '-o', '"D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\uv4_build.log"' `
  -Wait -PassThru
```
全量重建将 `-b` 替换为 `-r`。生成镜像位于 `divider/MDK-ARM/divider/divider.hex`（以及 `.axf`）。

### CubeMX 重新生成说明
打开 `divider/divider.ioc` 重新生成代码时，请确认：
1. `ProjectManager.functionlistsort` 中 `MX_DMA_Init` 排在 `MX_ADC1_Init` 之前；
2. 保留 `Core/Src/main.c`、`usart.c` 等文件中的 `/* USER CODE BEGIN ... */` 代码段；
3. Keil 工程需继续包含 `bsp_adc.c`、`measurement.c`、`adc_debug.c`（位于 `Application/User/Core` 组）。

---

## `USART2` 轻量调试控制台

通过 USB 转 TTL 连接 `PA2`/`PA3` 与板地（波特率 **115200 8N1**），上电后支持以下命令：

| 按键 | 功能 |
| :--- | :--- |
| `h` / `?` | 打印帮助菜单与当前标定参数 |
| `m` | 切换周期日志输出频率（`1 Hz` → `0.2 s` 实时 → 静音） |
| `d` | 导出下一块 400 点原始采样 CSV（`idx,code,mv`） |
| `s` | 运行 `SIM` 软件注入自检（50 Hz 2 Vpp 正弦 + 削顶告警测试） |
| `b` | 开关 `1.65 V` 直流偏置漂移检查（直流电位器测 M2 关闭，交流前端测 M3 开启） |
| `v` | 采样内部 `VREFINT`（Ch17, 239.5 周期）估算当前 $V_{DDA}$ (mV) |
| `p` | 暂停 / 恢复 `TIM3 + ADC1 + DMA` 采集 |
| `r` | 清零 DMA 覆盖与错误计数器 |
