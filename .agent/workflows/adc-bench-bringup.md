---
description: Low-voltage bench bring-up and verification checklist for ADC1 + TIM3 + DMA (M2/M3)
---

1. **Pre-power Checks (M0/M1)**:
   - Verify 3.3 V rail and `VDDA` on the STM32F103C8T6 board; do NOT connect USB 5 V and external 5 V simultaneously without confirming the regulator path.
   - Connect ST-LINK (`SWDIO`, `SWCLK`, `GND`, `VTref`) and flash `divider/MDK-ARM/divider/divider.hex`.
   - Connect USB-to-TTL (`115200 8N1`) to `PA2 (TX)` / `PA3 (RX)` and `GND`.
2. **Pacing & SIM Self-Test (M2a / M3a)**:
   - Probe `PB12` (`DBG_TIMING`) with an oscilloscope or logic analyzer; confirm square wave half-period is `200.0 ms` (`2.000 kS/s`).
   - Send `'s'` on `USART2`; confirm `SIM1` (`50 Hz 2 Vpp`) reports `Vac ≈ 0.7071V, flt=0x0000, ok=1` and `SIM2` (Clipped) reports `flt=0x0002, ok=0`.
   - Send `'v'` on `USART2` and record estimated `VDDA (mV)`.
3. **3-Point DC Potentiometer Check (M2b)**:
   - Connect a 10 kΩ potentiometer between 3.3 V and GND, wiper to `PA0` (keep `PB0`/`PB1` disconnected).
   - Measure `0.50 V`, `1.65 V`, `2.80 V` with a multimeter before reading `Vdc` on `USART2`; verify codes near `620 / 2048 / 3475` and error `<= max(20 mV, 2%)`.
4. **50 Hz AC Signal Generator Check (M3b)**:
   - Set signal generator to **High-Z** load, `50 Hz` sine, `+1.65 V` DC offset, amplitudes `0.5 / 1.0 / 2.0 Vpp`.
   - Send `'b'` to enable bias-drift check, record `Vac` vs reference meter (target `<= 2%`), and send `'d'` to capture and archive a 400-point raw CSV.
   - Test `49 Hz` and `51 Hz` frequency offset error to decide if zero-crossing window alignment is needed.
5. **Log Results**:
   - Record instrument models, measured `VDDA`, error numbers, and CSV paths in `progress.md`.
