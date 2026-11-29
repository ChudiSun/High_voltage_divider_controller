# STM32F103 ADC & Safety Engineering Rules

1. **CubeMX 兼容性**：所有对 `Core/Src/main.c`、`adc.c`、`tim.c`、`dma.c`、`usart.c`、`gpio.c` 的手动扩展优先放在 `/* USER CODE BEGIN ... */` 与 `/* USER CODE END ... */` 之间；应用逻辑独立放在 `bsp_adc.*`、`measurement.*`、`adc_debug.*`（及后续 `hmi.*`、`range_control.*`）。
2. **编译器兼容**：工程在 Keil MDK 5.40 下使用 `ARMCLANG V6.22`（C99 + `-Wall` 级别警告检查），新增代码须做到 **0 warnings**，并避免使用 GNU 扩展或非标准宏（如 `M_PI`）。
3. **VREFINT 规则**：STM32F103 无出厂 OTP `VREFINT_CAL`，`ADC_CHANNEL_VREFINT` 采样时间必须设 `ADC_SAMPLETIME_239CYCLES_5`，且仅在暂停 DMA 采样时单次读取，测完必须完整恢复 `MX_ADC1_Init()` 的 `PA0 + T3_TRGO` 配置。
4. **缓冲与并发**：`BSP_ADC_PollBlock()` 通过拷贝至独立静态工作区 `s_work_buf[400]` 并校验 `block_seq` 与 `overrun_mask` 来保证主循环（含 CSV 导出）读取零撕裂，不得直接把 DMA 原始缓冲区指针暴露给耗时操作。
5. **实测诚实原则**：未经过示波器/万用表/信号源在实物板上验证的功能，在 `progress.md` 中一律标注为“待硬件实测”，不得标注“已验收”。
