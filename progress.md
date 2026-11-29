# 开发进度记录 (`progress.md`)

> 对应上位计划：`../开发文档/STM32开发计划.docx`（目标平台：`STM32F103C8T6`）  
> 记录原则：严格区分**软件/配置就绪**与**硬件台架实测通过**，未上板实测项不得标注已验收。

---

## 1. 里程碑总览（M0 ~ M7）

| 阶段 | 内容摘要 | 软件/配置状态 | 硬件实测状态 | 备注 |
| :--- | :--- | :--- | :--- | :--- |
| **M0** | 资料核对与接线确认 | 资料已审阅 | **待实物签核** | 需核对核心板稳压/排针、继电器路数与3.3 V兼容 |
| **M1** | 最小系统、时钟与 `USART2` 日志 | **已完成** | **待上板验证** | `SYSCLK=72 MHz`、`PC13` 心跳、`USART2` 115200 日志已就绪 |
| **M2** | `PA0` 直流 ADC + `TIM3` DMA 采集 | **已完成** | **待台架实测** | `ADC1` (12 MHz, 71.5 cyc) + `TIM3_TRGO` (2 kS/s) + `DMA1_Ch1` 循环 |
| **M3** | 400 点 RMS 算法、`SIM` 注入与诊断 | **已完成** | **待信号源实测** | 64 位整型方差 RMS、削顶/偏置/覆盖检测、`PB12` 节拍脚、`USART2` CSV |
| **M4** | 淘晶驰串口屏双向通信 (`USART1`) | 仅保留基础发送函数 | **待开发** | 需实现 256 B 环形缓冲、`65` 触摸弹起帧解析、限频非阻塞刷新 |
| **M5** | 继电器低压独立验证与控制表 | `PB0/PB1` 未使能 | **待实物验证** | 控制真值表及 3.3 V 接口兼容确认前保持禁用 |
| **M6** | 低压台架整合联调（30 min 跑机） | 未开始 | 未开始 | 依赖 M2~M5；需 `range_epoch` 与 `SETTLING` 丢块联动 |
| **M7** | 模拟前端验证、分档标定与归档 | 未开始 | 未开始 | 另行批准后方可进入高压验证 |

---

## 2. 已完成事项流水日志

### 2026-11-29
1. **Git 仓库初始化与基线存档（`ef3ac4c`）**
   - 在 `High_voltage_divider` 建立 Git 仓库并添加 `.gitignore`，提交原始 `Chuankou0` 工程基线。
2. **`STM32开发计划.docx` 审查与工程改造（`bbbf46c`）**
   - 修复原工程 `RCC.ADCFreqValue=36000000` 超出 F103 `14 MHz` 上限的隐患，改为 `RCC_ADCPCLK2_DIV6`（`12 MHz`）。
   - 修复原 Keil 工程选用本机未安装的 AC5 (`ARMCC`) 导致构建中止的问题，切换为 `ARMCLANG V6.22` (`uAC6=1`)。
   - 提取并补全匹配的 `STM32F1xx_HAL_Driver`（`hal_adc`, `hal_adc_ex`, `hal_tim`, `hal_tim_ex`）。
   - 更新 `.ioc` 并完成 `dma.c`、`adc.c`、`tim.c`、`usart.c`（新增 `USART2` 115200）、`gpio.c`（`PC13`, `PB12`）、`stm32f1xx_it.c`。
   - 新增模块化驱动与算法：
     - `bsp_adc.h/.c`：800 点双半缓冲循环 DMA、`PB12` 200 ms 节拍翻转、无撕裂 `BSP_ADC_PollBlock`、`VREFINT` 自检估算 $V_{DDA}$。
     - `measurement.h/.c`：64 位整型单遍 RMS、削顶/偏置/覆盖/epoch 检查、`SIM` 波形注入。
     - `adc_debug.h/.c`：`USART2` 轻量调试控制台（支持 `h/m/d/s/b/v/p/r` 指令与 400 点 CSV 导出）。
   - Keil `ARMCLANG V6.22` 构建结果：`0 Error(s), 0 Warning(s)`，`Code=24292 RO-data=1344 RW-data=20 ZI-data=4708`。
3. **工程重命名与 Harness 框架建立**
   - 将工程目录、`.ioc`、`.uvprojx`、`.uvoptx`、`DebugConfig`、`RTE` 等统一重命名为 **`divider`**，清除旧 `Chuankou0` 构建产物。
   - 建立 `README.md`、`AGENTS.md`、`.agent/rules/`、`.agent/workflows/` 与 `progress.md`。

---

## 3. 下一步待办（硬件台架实测 & 后续开发）

### A. 硬件台架验证（按 `.agent/workflows/adc-bench-bringup.md` 执行）
- [ ] **M1**：ST-LINK 烧录 `divider/MDK-ARM/divider/divider.hex`，验证 `PC13` 心跳灯及 `USART2`（115200 8N1）开机横幅与 `'s'` 指令 `SIM` 自检。
- [ ] **M2a**：示波器/逻辑分析仪测量 **`PB12`** 方波脉宽，确认严格为 `200.0 ms`（`2.000 kS/s`）。
- [ ] **M2b**：`10 kΩ` 电位器输入 `0.50 V / 1.65 V / 2.80 V` 直流三点实测，记录万用表值、ADC 均值码与误差（目标 $\le \max(20\text{ mV}, 2\%)$）。
- [ ] **M3b**：函数发生器（High-Z, 50 Hz, +1.65 V 偏置）输入 `0.5 / 1.0 / 2.0 Vpp` 正弦波，使用 `'d'` 导出 CSV 对比参考仪器（目标 $\le 2\%$）；补充 `49 / 51 Hz` 频偏测试。

### B. 下一阶段软件任务（M4 / M5）
- [ ] 将 `main.c` 中阻塞式 `HAL_UART_Transmit(..., HAL_MAX_DELAY)` 替换为非阻塞/限频 `hmi` 模块。
- [ ] 按 `tjcwiki` 核对 `TJC4827T143.HMI` 控件 ID，实现 `USART1` 256 B 环形缓冲与 `65 page_id comp_id 00 FF FF FF` 弹起事件解析。
- [ ] 完成继电器模块低压通断与 3.3 V 接口实测后，编写 `range_control` 状态机与 `range_table`。

---

## 4. 实测数据记录表（待上板填写）

| 日期 | 阶段 | 实测 `VDDA` (mV) | 输入条件与参考仪器 | MCU 输出 (`Vdc` / `Vac`) | 误差 | 结论 / CSV 文件 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| *待测* | M2b / M3b | — | — | — | — | — |
