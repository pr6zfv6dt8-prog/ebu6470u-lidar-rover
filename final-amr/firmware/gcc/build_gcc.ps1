$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = Resolve-Path (Join-Path $ScriptDir "..\..\..")
$ArmGccBin = "C:\armgcc\gcc13\bin"
$Gcc = Join-Path $ArmGccBin "arm-none-eabi-gcc.exe"
$ObjCopy = Join-Path $ArmGccBin "arm-none-eabi-objcopy.exe"
$SizeTool = Join-Path $ArmGccBin "arm-none-eabi-size.exe"

if (-not (Test-Path $Gcc)) {
    throw "arm-none-eabi-gcc.exe not found at $Gcc"
}

$BuildDir = Join-Path $ScriptDir "build"
$ObjDir = Join-Path $BuildDir "obj"
New-Item -ItemType Directory -Force -Path $ObjDir | Out-Null

# Keep final-amr/firmware/App/Inc BEFORE block4-rtos-navigation/Part1 so our FreeRTOSConfig.h wins.
$Includes = @(
    "-Ifinal-amr/firmware/App/Inc",
    "-Ifinal-amr/firmware/gcc/portable/GCC/ARM_CM4F",
    "-Iblock4-rtos-navigation/ThirdParty/CMSIS-FreeRTOS-10.4.6/Source/include",
    "-Iblock2-motor-control/Drivers/CMSIS/Core/Include",
    "-Iblock2-motor-control/Drivers/CMSIS/Device/Include",
    "-Iblock2-motor-control/Drivers/STM32F4xx_HAL_Driver/Inc",
    "-Iblock3-sensor-telemetry",
    "-Iblock3-sensor-telemetry/Drivers/hal_config",
    "-Iblock4-rtos-navigation",
    "-Iblock4-rtos-navigation/Part2"
)

$Defines = @("-DSTM32F446xx", "-DUSE_HAL_DRIVER")
$CpuFlags = @("-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard")
$CommonFlags = $CpuFlags + $Defines + $Includes + @("-O2", "-ffunction-sections", "-fdata-sections")

$AppSources = @(
    "final-amr/firmware/App/Src/amr_board.c",
    "final-amr/firmware/App/Src/amr_bt.c",
    "final-amr/firmware/App/Src/amr_i2c.c",
    "final-amr/firmware/App/Src/amr_knob.c",
    "final-amr/firmware/App/Src/amr_lidar.c",
    "final-amr/firmware/App/Src/amr_main.c",
    "final-amr/firmware/App/Src/amr_oled.c",
    "final-amr/firmware/App/Src/amr_rtos.c",
    "final-amr/firmware/App/Src/amr_safety.c",
    "final-amr/firmware/App/Src/astar.c",
    "final-amr/firmware/App/Src/dwa.c",
    "final-amr/firmware/App/Src/icp.c",
    "final-amr/firmware/App/Src/mission.c",
    "final-amr/firmware/App/Src/ogm.c"
)

$VendorSources = @(
    "block2-motor-control/Core/Src/system_stm32f4xx.c",
    "block4-rtos-navigation/motor_startup.c",
    "block3-sensor-telemetry/lidar_scan.c",
    "block3-sensor-telemetry/imu_heading.c",
    "block2-motor-control/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c",
    "block2-motor-control/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c",
    "block2-motor-control/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c",
    "block2-motor-control/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c",
    "block2-motor-control/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c",
    "block2-motor-control/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma.c",
    "block3-sensor-telemetry/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_uart.c",
    "block4-rtos-navigation/ThirdParty/CMSIS-FreeRTOS-10.4.6/Source/list.c",
    "block4-rtos-navigation/ThirdParty/CMSIS-FreeRTOS-10.4.6/Source/queue.c",
    "block4-rtos-navigation/ThirdParty/CMSIS-FreeRTOS-10.4.6/Source/tasks.c",
    "block4-rtos-navigation/ThirdParty/CMSIS-FreeRTOS-10.4.6/Source/portable/MemMang/heap_4.c",
    "final-amr/firmware/gcc/portable/GCC/ARM_CM4F/port.c"
)

$AsmSource = "final-amr/firmware/gcc/startup_stm32f446xx_gcc.s"

Push-Location $RepoRoot
try {
    $Objs = @()

    $AsmObj = Join-Path $ObjDir "startup_stm32f446xx_gcc.o"
    & $Gcc @($CpuFlags + @("-x", "assembler-with-cpp", "-c", $AsmSource, "-o", $AsmObj))
    if ($LASTEXITCODE -ne 0) { throw "Failed assembling $AsmSource" }
    $Objs += $AsmObj

    foreach ($src in $AppSources) {
        $name = [IO.Path]::GetFileNameWithoutExtension($src)
        $obj = Join-Path $ObjDir "$name.o"
        & $Gcc @($CommonFlags + @("-std=c11", "-Wall", "-Wextra", "-Werror", "-c", $src, "-o", $obj))
        if ($LASTEXITCODE -ne 0) { throw "Failed compiling app source $src" }
        $Objs += $obj
    }

    foreach ($src in $VendorSources) {
        $name = [IO.Path]::GetFileNameWithoutExtension($src)
        $obj = Join-Path $ObjDir "$name.o"
        & $Gcc @($CommonFlags + @("-std=gnu11", "-w", "-c", $src, "-o", $obj))
        if ($LASTEXITCODE -ne 0) { throw "Failed compiling vendor source $src" }
        $Objs += $obj
    }

    $Elf = Join-Path $BuildDir "EBU6470U_AMR_RTOS.elf"
    $Hex = Join-Path $BuildDir "EBU6470U_AMR_RTOS.hex"
    $Bin = Join-Path $BuildDir "EBU6470U_AMR_RTOS.bin"
    $Map = Join-Path $BuildDir "EBU6470U_AMR_RTOS.map"
    $Ld  = "final-amr/firmware/gcc/STM32F446RETX_FLASH.ld"

    $LinkArgs = $CpuFlags + $Objs + @(
        "-T", $Ld,
        "--specs=nano.specs",
        "--specs=nosys.specs",
        "-Wl,--gc-sections",
        "-Wl,-Map=$Map",
        "-lm",
        "-o", $Elf
    )
    & $Gcc $LinkArgs
    if ($LASTEXITCODE -ne 0) { throw "Link failed" }

    & $ObjCopy -O ihex $Elf $Hex
    if ($LASTEXITCODE -ne 0) { throw "objcopy hex failed" }
    & $ObjCopy -O binary $Elf $Bin
    if ($LASTEXITCODE -ne 0) { throw "objcopy bin failed" }

    Write-Output "=== ARM-GCC MEMORY REPORT ==="
    $sizeOut = & $SizeTool -B $Elf
    $sizeOut | ForEach-Object { Write-Output $_ }
    $nums = ($sizeOut | Select-Object -Last 1).Trim() -split '\s+'
    $textB = [int]$nums[0]
    $dataB = [int]$nums[1]
    $bssB  = [int]$nums[2]
    $flashUsed = $textB + $dataB
    $sramUsed  = $dataB + $bssB
    $flashFree = 524288 - $flashUsed
    $sramFree  = 131072 - $sramUsed
    Write-Output ("FLASH_USED={0} / 524288 B ({1:N1}%), SPARE={2} B" -f $flashUsed, (100.0 * $flashUsed / 524288), $flashFree)
    Write-Output ("SRAM_USED={0} / 131072 B ({1:N1}%), SPARE={2} B" -f $sramUsed, (100.0 * $sramUsed / 131072), $sramFree)
    Write-Output ("HEX_FILE=" + $Hex)
} finally {
    Pop-Location
}
