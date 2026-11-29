# AGENTS.md

本文件为本仓库（`High_voltage_divider`）中 AI 编程助手与开发者的统一协作入口。所有修改必须严格遵循上位设计文档 `../开发文档/STM32开发计划.docx` 与本仓库约束。

---

## 1. 工程定位与入口文档

- **目标平台**：`STM32F103C8T6`（LQFP48，72 MHz Cortex-M3，64 KB Flash，20 KB SRAM，无硬件 FPU）。
- **核心工程**：`divider/divider.ioc`、`divider/MDK-ARM/divider.uvprojx`（使用 Arm Compiler 6 `ARMCLANG V6.22`）。
- **状态追踪**：开始或结束任何开发任务前，请先阅读并同步更新 `progress.md`。
- **详细规则与流程**：见 `.agent/rules/stm32f1-adc-safety.md` 与 `.agent/workflows/`。

---

## 2. 不可违背的工程与安全不变量

1. **禁止混淆芯片型号**：仅使用 `STM32F103xB` / `STM32F1xx_HAL_Driver`；严禁引入上位目录中 `F030`/`F051` 例程或标准库外设初始化代码。
2. **ADC 时钟硬约束**：`ADCCLK` 必须 $\le 14\text{ MHz}$（当前 `APB2 = 72 MHz`，`RCC_ADCPCLK2_DIV6` = **12 MHz**）。
3. **DMA 与 ADC 初始化/启动顺序**：
   - `MX_DMA_Init()` 必须在 `MX_ADC1_Init()` 之前调用。
   - 采集启动顺序固定为：`HAL_ADCEx_Calibration_Start(&hadc1)` → 短延时 → `HAL_ADC_Start_DMA(..., 800)` → `HAL_TIM_Base_Start(&htim3)`。
   - 停止顺序固定为：先 `HAL_TIM_Base_Stop(&htim3)` → 再 `HAL_ADC_Stop_DMA(&hadc1)`。
4. **中断与主循环分离**：
   - DMA 半/全传输回调与 UART RX 中断内禁止浮点运算、禁止 `printf`/阻塞发送，仅置标志、翻转 `PB12` 或入队字节。
   - 400 点 RMS 平方和必须使用 `uint64_t` 累加（$400 \times 4095^2 \approx 6.71 \times 10^9 > 2^{32}-1$）。
5. **双串口分工隔离**：
   - `USART1`（`PA9/PA10`，9600 bps，重定向 `printf`）专用于淘晶驰串口屏。
   - `USART2`（`PA2/PA3`，115200 bps）专用于 PC 调试日志与 CSV 导出，不得与 `USART1` 混用。
6. **数据一致性与安全限制**：
   - 禁止在未核准继电器控制表和 3.3 V 接口兼容性前使能 `PB0`/`PB1` 输出。
   - 发生削顶、DMA 覆盖、切档瞬态（`settling`）或 `epoch` 不匹配时，必须置 `valid = 0`，不得输出伪造数值或 `0 kV`。
   - 严禁在文档或 `progress.md` 中预填未实际硬件测试的结果。

---

## 3. 构建与验证门禁

每次修改 C/H 源码或 `.uvprojx` 后，必须执行 Keil CLI 构建并确认 **`0 Error(s), 0 Warning(s)`**：

```powershell
$log = "D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\uv4_build.log"
$p = Start-Process -FilePath "C:\MCU_Program\Keil_v5\UV4\UV4.exe" -ArgumentList '-b', '"D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\divider.uvprojx"', '-j0', '-o', "`"$log`"" -Wait -PassThru
Get-Content $log; Remove-Item $log -Force
```

提交 Git 前请确保 `git status` 无编译日志或临时文件残留。
