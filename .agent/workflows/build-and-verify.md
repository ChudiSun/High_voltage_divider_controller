---
description: Build divider Keil MDK-ARM project via CLI and verify zero errors/warnings
---

1. Check `git status --short` in `D:\study\my_work\高电压项目设计\High_voltage_divider` to ensure all `.c`/`.h` changes are intentional and `.uvprojx` lists every source file.
2. Run incremental or full rebuild with Keil `UV4.exe`:
   ```powershell
   $log = "D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\uv4_build.log"
   $p = Start-Process -FilePath "C:\MCU_Program\Keil_v5\UV4\UV4.exe" -ArgumentList '-r', '"D:\study\my_work\高电压项目设计\High_voltage_divider\divider\MDK-ARM\divider.uvprojx"', '-j0', '-o', "`"$log`"" -Wait -PassThru
   Write-Host "ExitCode:" $p.ExitCode
   Get-Content $log
   Remove-Item $log -Force
   ```
3. Verify output contains `"divider\divider.axf" - 0 Error(s), 0 Warning(s).` and `ExitCode: 0`.
4. Check `Program Size` against STM32F103C8T6 limits (`Code + RO + RW <= 65536` bytes, `RW + ZI <= 20480` bytes).
5. Update `progress.md` if a milestone or build baseline changed.
