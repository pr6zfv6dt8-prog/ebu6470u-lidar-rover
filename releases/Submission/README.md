# Submission

发布日期：2026-12-11。适用小车主板：`NUCLEO-F446RE`。

本版本在已通过实车联调的稳定基线 [**FINAL-TEST**](../FINAL-TEST/README.md)（`4d45d1c3`）基础上，完整集成并交付两项关键课程验收修复，同时保留全部既有控制面板、安全机制与实车交互能力：

1. **FreeRTOS V10.4.6 多任务实时控制架构**：将原主循环顺序轮询重构为 5 个优先级抢占任务 + 3 条队列 + 4 把互斥锁 + 中断直驱唤醒，高优先级的电机闭环控制与急停可抢占耗时的激光建图/规划与串口遥测输出。
2. **Scan-to-Map ICP 定位融合闭环**：开启 `AMR_ENABLE_ICP=1`，通过双缓冲整圈扫描快照将实测激光点输入 `nav_process_icp()` 与 `amr_mission_apply_icp()`，加入陈旧帧过滤、扫帧运动门限、2×2 协方差退化检测（防单墙走廊漂移）、RMSE 改善门限及异常跳变拒绝，并修正原版丢弃航向角修正的缺陷。
3. **ADC 按钮口径说明**：硬件延续既有接线（`PA0 / ADC1_IN0` 专用于 Rotation X3 电位器，`PC13` B1 与 `PA1` 保留数字 GPIO 硬件急停锁存），并在视频与报告交接稿中明确说明设计权衡，不改动按钮硬件。

> 如需一键回滚到改造前已验证的实车版本，Git 仓库仍完整保留 **`FINAL-TEST`** 标签与 [`releases/FINAL-TEST/`](../FINAL-TEST/) 发布包。

## 发布物清单

| 内容 | 位置 |
| --- | --- |
| 可直接烧录的 STM32 Submission HEX（含 FreeRTOS + ICP） | [EBU6470U-AMR-Submission.hex](EBU6470U-AMR-Submission.hex) · [SHA-256](SHA256SUMS.txt) |
| 产品视频（8.2）与报告交接稿 | [VIDEO_AND_REPORT_HANDOVER.md](VIDEO_AND_REPORT_HANDOVER.md) |
| ARM-GCC 一键构建脚本与链接脚本（无 32 KiB 限制） | [build_gcc.ps1](../../final-amr/firmware/gcc/build_gcc.ps1) · [链接脚本](../../final-amr/firmware/gcc/STM32F446RETX_FLASH.ld) |
| 完整固件源码与 Keil 工程 | [final-amr/firmware/](../../final-amr/firmware/) · [EBU6470U_AMR.uvprojx](../../final-amr/firmware/MDK-ARM/EBU6470U_AMR.uvprojx) |
| 主机单元测试与 RTOS/ICP 验证程序 | [test_core.c](../../final-amr/host/tests/test_core.c) · [test_rtos_preempt.c](../../final-amr/host/tests/test_rtos_preempt.c) · [run_sim.c](../../final-amr/host/sim/run_sim.c) |
| 控制面板与预构建前端 | [dashboard/](../../dashboard/) · [预构建前端](../../dashboard/web/dist/) |
| 基线发布包（回滚参照） | [FINAL-TEST README](../FINAL-TEST/README.md) · [代码来源清单](../FINAL-TEST/SOURCE-ORIGINS.md) |

---

## 相比 FINAL-TEST 的核心架构与算法升级

### 1. FreeRTOS V10.4.6 多任务架构（`final-amr/firmware/App/`）

- **配置与内存**：[`FreeRTOSConfig.h`](../../final-amr/firmware/App/Inc/FreeRTOSConfig.h) 配置抢占式调度、`configTICK_RATE_HZ=1000`、`heap_4` 堆 `20,480 B`（`configTOTAL_HEAP_SIZE`）、`configCHECK_FOR_STACK_OVERFLOW=2` 与 `configUSE_MALLOC_FAILED_HOOK=1`；STM32Cube HAL `SysTick` 由 `TIM6` 独立提供，`SVC_Handler` / `PendSV_Handler` / `SysTick_Handler` 由 FreeRTOS 内核接管。
- **5 个任务与栈深**（定义于 [`amr_rtos.h`](../../final-amr/firmware/App/Inc/amr_rtos.h) 与 [`amr_main.c`](../../final-amr/firmware/App/Src/amr_main.c)）：
  - `SafetyCtrlTask`（优先级 `5`，栈 `384 words`）：50 Hz 确定性运动/急停仲裁，监听 `'!'` ISR 急停钩子与故障锁存，确保最及时停车与编码器闭环控制。
  - `SensorTask`（优先级 `4`，栈 `384 words`）：读取 `PA0/ADC1` 电位器、I2C IMU、雷达帧超时看门狗及双缓冲整圈扫描快照发布。
  - `CommTask`（优先级 `3`，栈 `512 words`）：解析蓝牙指令入 `xCmdQueue`，周期发送 `AMR` / `L` / `MAP` / `VIEW2` 遥测并响应 `I` 诊断指令。
  - `NavTask`（优先级 `2`，栈 `768 words`）：执行 OGM 建图、Scan-to-Map ICP 匹配修正、A* 重规划与 DWA 速度指令下发。
  - `DisplayTask`（优先级 `1`，栈 `256 words`）：低优先级刷新 OLED 状态显示。
- **任务间通信与共享资源**：
  - 队列：`xCmdQueue`（8×`AmrBtMsg`）、`xNavCmdQueue`（1×`AmrNavSetpoint`）、`xScanQueue`（1×`AmrSweepNotice`）。
  - 互斥锁：`xI2cMutex`（IMU/OLED I2C 总线互斥）、`xStateMutex`（位姿/任务状态互斥）、`xVcpMutex`（蓝牙/VCP 发送互斥）、`xScanMutex`（激光扫描双缓冲互斥）。
  - 中断同步：UART 雷达/蓝牙接收通过 `vTaskNotifyGiveFromISR` 与 `amr_bt_set_estop_isr_hook()` 直接触发高优先级安全控制，不再等待低优先级规划或打印周期结束。
- **在线诊断与遥测增强**：
  - 发送单字符指令 `I` 返回：
    `RTOS heap=<当前剩余> min=<历史最低> jit=<控制最大抖动ms> estop_us=<急停延迟us> hwm=<5任务栈高水位words> icp=<成功/尝试/拒绝>`
  - `AMR` 遥测行新增 `icpa=<成功>/<尝试>` 与 `heap=<当前剩余字节>`。

### 2. Scan-to-Map ICP 定位融合闭环（[`icp.h`](../../final-amr/firmware/App/Inc/icp.h) / [`icp.c`](../../final-amr/firmware/App/Src/icp.c) / [`mission.c`](../../final-amr/firmware/App/Src/mission.c)）

- 在 [`amr_config.h`](../../final-amr/firmware/App/Inc/amr_config.h) 中默认启用 `#define AMR_ENABLE_ICP 1`，周期 `AMR_ICP_PERIOD_S = 0.25f`。
- 通过 `nav_process_icp()` 将真实激光整圈扫描点经 `amr_mission_apply_icp()` 与局部占用栅格地图（OGM）对齐：
  1. **数据时效与扫帧运动门限**：拒绝超过 `250 ms` 的陈旧扫描，以及单圈扫描期间平移超过 `0.14 m` 或旋转超过 `0.12 rad` 的高动态畸变帧。
  2. **几何可观性与质量门限**：计算 2×2 目标点协方差矩阵最小特征值，当 `min_eig < 0.045f`（例如长直单向走廊缺乏纵向约束）时拒绝更新，防止沿墙滑移；同时要求最终 `rmse < 0.055f` 且严格优于初始误差（`rmse <= init_rmse - 0.0005f`）。
  3. **异常跳变拒绝与阻尼融合**：拒绝单次原始跳变大于 `0.12 m` 或 `0.10 rad` 的匹配，并对合格结果施加阻尼融合（平移增益 `0.35`、单步上限 `0.025 m`；航向增益 `0.35`、单步上限 `0.025 rad`），修复原先航向修正量被 `theta_entry` 覆盖丢弃的问题。

### 3. 硬件按钮与 ADC 口径说明

- 主板 `PA0 / ADC1_IN0` 专用于 **Rotation X3 模拟电位器**（12-bit 采样 + 20 ms 滤波，用于直行调速 `K` 与架空空转测试 `Y1/Y2/Y0`）。
- 板载物理按键 `PC13`（B1）与 `PA1` 保留为 **数字 GPIO 硬件急停锁存输入**，模式切换、目标坐标与返程指令通过上位机蓝牙协议下发；该设计权衡已在 [`VIDEO_AND_REPORT_HANDOVER.md`](VIDEO_AND_REPORT_HANDOVER.md) 中给出完整视频与报告表述模板。

---

## 获取、烧录与运行

### 1. 克隆 Submission 版本并校验固件哈希

```powershell
git clone --branch Submission https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover.git
cd ebu6470u-lidar-rover
Get-FileHash .\releases\Submission\EBU6470U-AMR-Submission.hex -Algorithm SHA256
```

校验输出应与 [`SHA256SUMS.txt`](SHA256SUMS.txt) 完全一致：`12c125136616193b965c0c235f9b41569f04103825a0f7478c1becdd2b325130`。

### 2. 烧录 STM32 固件

1. 断开驱动板与雷达共用电池，固定车身并架空两轮；在整车断电时将 NUCLEO-F446RE 的 `JP5` 跳线切到 `U5V`，接上 ST-LINK USB。
2. 打开 **STM32CubeProgrammer**，连接 ST-LINK（SWD），选择 [`EBU6470U-AMR-Submission.hex`](EBU6470U-AMR-Submission.hex) 执行下载，勾选并确认 `Verify OK` 后复位。
3. 断电拔掉 ST-LINK USB，将 `JP5` 切回 `E5V` 后再通电进行蓝牙无线运行。

> **本地源码重建说明**：本固件开启 FreeRTOS 后 ARM-GCC 编译体积为 `61,804 B` Flash（超过 Keil MDK-ARM 免费版 `32 KiB` 链接上限）。如需从源码重新编译 `.hex`，请运行无代码大小限制的 ARM-GCC 构建脚本：
> ```powershell
> powershell -ExecutionPolicy Bypass -File .\final-amr\firmware\gcc\build_gcc.ps1
> ```
> 若持有完整版 Keil MDK-ARM 授权，亦可直接打开 `final-amr/firmware/MDK-ARM/EBU6470U_AMR.uvprojx` 构建。

### 3. 启动上位机控制面板（兼容 FINAL-TEST 全部功能）

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r dashboard\server\requirements.txt
.\.venv\Scripts\python.exe dashboard\server\app.py
```

随后访问 [http://127.0.0.1:8765](http://127.0.0.1:8765)（或双击已部署好的桌面快捷方式 `EBU6470U 雷达小车控制台`）。在工程串口协议框发送 `I` 即可查看实时 FreeRTOS 与 ICP 诊断指标。

---

## 已验证结果（代码、编译、仿真与端到端测试）

以下结果均基于本次推送的最终源码实测获得（在提交代码后、烧录到实车前完成）；**实车上电动态验证**需将 `EBU6470U-AMR-Submission.hex` 烧录到 NUCLEO-F446RE 后按 [`VIDEO_AND_REPORT_HANDOVER.md`](VIDEO_AND_REPORT_HANDOVER.md) 录制实测画面：

1. **ARM-GCC 13.3.1 固件构建（`STM32F446RE`）**：
   - `build_gcc.ps1` 构建通过，0 错误、应用层 `-Werror` 0 警告。
   - Flash：`61,804 / 524,288 B (11.8%)`，剩余 `462,484 B`；SRAM：`90,408 / 131,072 B (69.0%)`，剩余 `40,664 B`。
2. **核心算法与 ICP 单元测试（`test_core.c`）**：
   - `61/61` 项全部通过（含新增的 8 项 ICP 单元测试：正常配准收敛、航向修正保持、1D 走廊退化拒绝、异常大跳变拒绝、陈旧扫描与高速运动拒绝等）。
3. **FreeRTOS 抢占并发与安全测试（`test_rtos_preempt.c`）**：
   - `ALL PASS (0 failure(s))`：在重负载导航与连续遥测输出下，测得 `ctrl_ticks=242`, `max_dt=16ms`, `estop_lat=0.12ms`, `nav_bursts=3`, `comm_dumps=241`, `i2c_viol=0`。
4. **ICP 开启前后同路线对比基准（`run_sim.exe icpcmp`，5 个随机种子共 10 组带里程计漂移路线）**：
   - **未开 ICP（`AMR_ENABLE_ICP=0`）**：完成 `9/10`（Seed 4 故障），平均均值误差 `0.1177 m`、终点位置误差 `0.1960 m`、平均航向误差 `4.61°`、终点航向误差 `8.83°`。
   - **开启 ICP（`AMR_ENABLE_ICP=1`）**：完成 `10/10`、`0` 碰撞，累计接受 `295/1123` 次修正；平均均值误差降至 `0.0922 m`（**-21.7%**）、终点位置误差降至 `0.1476 m`（**-24.7%**）、平均航向误差降至 `3.46°`（**-24.9%**）、终点航向误差降至 `3.91°`（**-55.7%**）。
5. **多迷宫 1,800 组双程（3,600 航段）压力仿真**：
   - Seed 1 `600/600`（`COLL=0`）、Seed 2 `596/600`（`COLL=0`）、Seed 3 `600/600`（`COLL=0`），合计 **`1,796/1,800`（99.78%），全程 `0/3,600` 碰撞**。
6. **前后端 E2E 测试（`dashboard/server/test_e2e.py`）**：
   - `E2E_ALL_CHECKS_PASSED`。

---

## 第三方代码与开源许可声明

- **FreeRTOS Kernel V10.4.6**（MIT License）：内核源码复用 `block4-rtos-navigation/ThirdParty/FreeRTOS`，ARM-GCC `ARM_CM4F` 移植层取自官方 FreeRTOS Kernel V10.4.6 (`final-amr/firmware/gcc/portable/GCC/ARM_CM4F/`)。
- **STM32F4xx HAL / CMSIS**：保留 STMicroelectronics 原目录声明与 BSD-3-Clause / Apache-2.0 许可证。
- 其余 `final-amr/firmware/App/`、`final-amr/firmware/gcc/`、`final-amr/host/` 均由团队原创及在 `FINAL-TEST` 基线上修改。
