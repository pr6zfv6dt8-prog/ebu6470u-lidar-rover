# 产品视频（8.2）与技术报告交接稿 · Submission 版

本文档对照课程要求文档 *EBU6470U Team Project Briefing*（Section 8.2 Product Video ≤ 10 min、Transcript.pdf 与 Technical Report）编写，专门说明在最终交付版 **Submission** 中，如何把以下三项改造与口径规范**用可观测画面与清晰数据**呈现出来：

1. **FreeRTOS V10.4.6 多任务实时架构**
2. **Scan-to-Map ICP 定位融合闭环**
3. **ADC 按钮口径修正（保留物理 GPIO + ADC1 电位器，规范视频与报告表述）**

> [!IMPORTANT]
> **视频录制铁律（对应 Briefing 8.2）**：评审只认可**视频中实际看到的功能与指标可视化**——只在口播或报告里声称“使用了 FreeRTOS / ICP”而没有屏幕实证画面，会被视为未实现。片头或字幕务必附上团队全员姓名与 BUPT 学号。

---

## 0. 录屏前准备清单

1. **先烧录新版固件**：使用 STM32CubeProgrammer 将 [`EBU6470U-AMR-Submission.hex`](EBU6470U-AMR-Submission.hex) 烧录到 NUCLEO-F446RE 并完成 `Verify OK` + 复位（如遇任何异常可随时刷回 `FINAL-TEST` 的 HEX）。
2. **确认上位机收到新字段**：连接小车蓝牙（`BT-RFCOMM` / 出站串口 `9600`）后，在上位机**串口协议流 / 调试指令区**：
   - 确认周期遥测行末尾出现 `icpa=0/0 heap=...`；
   - 发送单字符指令 `I`，确认固件立刻回传：
     `RTOS heap=<数字> min=<数字> jit=<数字> estop_us=<数字> hwm=<5个数> icp=<acc>/<att>/<rej>`。
3. **准备主机验证终端画面**（可选作为画中画或 5 秒技术插片）：提前准备好运行 `test_core.exe`、`test_rtos_preempt.exe` 与 `run_sim.exe icpcmp` 的终端截图或录屏。

---

## 1. FreeRTOS 多任务架构如何在视频中展现（对应 8.2b Real-Time System Architecture）

### 要展示的核心论点
“系统不再依赖单线程主循环顺序轮询，而是运行在 **FreeRTOS V10.4.6** 抢占式内核上，拆分为 5 个不同优先级任务；最高优先级的安全控制任务和串口急停中断能够在导航建图与遥测传输高负载期间立即抢占 CPU。”

### 建议分镜与必拍画面（约 60 秒）

| 镜头序号 | 画面内容 | 观众应看到的铁证 |
| --- | --- | --- |
| **Shot 1-1**（10 s） | **任务架构图卡片**（PPT/Figma 静态页） | 清晰标出 5 个任务优先级与通信机制：<br>• `SafetyCtrlTask (Prio 5, 384w)` ← 急停/控制闭环<br>• `SensorTask (Prio 4, 384w)` ← 雷达/IMU/ADC 采集<br>• `CommTask (Prio 3, 512w)` ← 蓝牙解析与遥测<br>• `NavTask (Prio 2, 768w)` ← OGM 建图、ICP、A*、DWA<br>• `DisplayTask (Prio 1, 256w)` ← OLED 刷新<br>+ 队列 `xCmdQueue` / `xNavCmdQueue` / `xScanQueue`、互斥锁 `xI2cMutex` 等 |
| **Shot 1-2**（20 s） | **实车真机在线诊断 `I` 指令录屏** | 蓝牙连上实车后在面板发送 `I`，放大串口输出框中的 **`RTOS heap=... min=... jit=... estop_us=... hwm=...`** 以及 `AMR` 遥测里的 `heap=`，证明 MCU 板上真正在运行 FreeRTOS、存在 `20 KB` `heap_4` 堆余量与各任务栈高水位监控（`configCHECK_FOR_STACK_OVERFLOW=2`） |
| **Shot 1-3**（20 s） | **任务运行中的实时急停抢占** | 在小车自主寻路或架空转动且 3D 建图与遥测刷屏进行时，点击 **急停 X / 模拟雷达断连**（触发 `'!'` ISR Hook 唤醒最高优先级 `SafetyCtrlTask`），同屏展示车轮瞬间抱死停转 + 低 `estop_us` |
| **Shot 1-4**（10 s） | **抢占与互斥锁压测证据插片** | 展示主机 RTOS 仿真测试 `test_rtos_preempt.exe` 结果：`ctrl_ticks=242, max_dt=16ms, estop_lat=0.12ms, nav_bursts=3, comm_dumps=241, i2c_viol=0`，证明重负载 `Nav` / `Comm` 下 0 次 I2C 总线冲突且急停毫秒内响应 |

### 屏幕角标建议
- `FreeRTOS V10.4.6 Preemptive Kernel | 5 Tasks | 3 Queues | 4 Mutexes`
- `SafetyCtrlTask (Prio 5) > Sensor (P4) > Comm (P3) > Nav (P2) > Display (P1)`

### 英文口播稿（可直接用于配音 & `Transcript.pdf`）

> *"To guarantee deterministic real-time safety under heavy mapping and telemetry loads, our final STM32F446RE firmware runs on **FreeRTOS V10.4.6** rather than a single super-loop. We decompose the system into five preemptive tasks: `SafetyCtrlTask` at Priority 5 handles motor control and emergency-stop arbitration; `SensorTask` at Priority 4 acquires IMU, ADC potentiometer, and LiDAR sweep snapshots; `CommTask` at Priority 3 manages Bluetooth commands and telemetry; `NavTask` at Priority 2 runs occupancy-grid mapping, ICP alignment, and A-star path planning; and `DisplayTask` at Priority 1 refreshes the OLED. Shared resources such as the I2C bus and scan buffers are protected by mutexes, while task queues and direct ISR notifications wake the safety task immediately on an emergency stop. Querying the rover with command `I` displays live RTOS telemetry—free `heap_4` memory, minimum heap watermark, per-task stack high-water marks, control jitter, and emergency-stop latency—and our preemption stress test verifies zero I2C mutex violations and sub-millisecond E-stop preemption even during heavy navigation and communication bursts."*

---

## 2. Scan-to-Map ICP 定位融合如何在视频中展现（对应 8.2b Think）

### 要展示的核心论点
“里程计与陀螺仪存在累积漂移，尤其在航向转弯与打滑后；因此我们在 `NavTask` 中启用了真实雷达点云 **Scan-to-Map ICP** 闭环融合，并通过多重质量门限与退化保护避免错误匹配拉偏位姿，实现更低终点误差与零碰撞通过率。”

### 建议分镜与必拍画面（约 65 秒）

| 镜头序号 | 画面内容 | 观众应看到的铁证 |
| --- | --- | --- |
| **Shot 2-1**（25 s） | **实车跑图与上位机同步双屏** | 实车跑一段带转弯的路线（如 L 型或往返），上位机 **2D+3D 双视 + 串口协议流** 同框：清晰框出 telemetry 里的 **`icpa=<acc>/<att>` 数字实时递增**（再也不是之前的 `0/0`），以及 2D/3D 墙壁点云与占据栅格边界保持清晰重合、不出现重影或斜墙 |
| **Shot 2-2**（15 s） | **ICP 质量门限与安全护栏动画/代码对照** | 简短展示 4 条护栏逻辑（配 `test_core.exe 61/61 PASS`）：<br>1. **时效与运动门限**：剔除 `>250 ms` 陈旧帧或急转畸变帧<br>2. **退化保护**：目标协方差 `min_eig < 0.045`（单向长直走廊缺约束）直接拒绝<br>3. **RMSE 严格变优**：仅当 `rmse < 0.055 m` 且相比初值明显下降时采纳<br>4. **单步限幅 & 航向融合**：同时修正 XY（`≤0.025 m/步`）与航向角 θ（`≤0.025 rad/步`） |
| **Shot 2-3**（25 s） | **启用 ICP 前后量化对比图表（必放！）** | 同屏对比组内实测的 `run_sim.exe icpcmp` 控制变量数据（10 组漂移路线）与 1,800 组压力测试结果：<br>• 完成率：`9/10` → **`10/10`**<br>• 终点位置误差：`0.1960 m` → **`0.1476 m`（-24.7%）**<br>• 终点航向误差：`8.83°` → **`3.91°`（-55.7%）**<br>• 多迷宫 1,800 组双程：`1,796/1,800 (99.78%)`，**`0/3,600` 碰撞** |

> [!TIP]
> **强烈建议加拍的“同路线实车对比”（加分项）**：如果时间允许，可在烧录 `Submission` 前先用现车上的 `FINAL-TEST`（`ICP=0`）跑一条固定的 L 型或往返标定路线并卷尺量一次终点偏差；刷入 `Submission`（`ICP=1`）后用完全相同的起点、终点和初始朝向再跑一次、量一次终点偏差，把两次卷尺画面放进视频里，这会是全队最具说服力的实体证据。

### 英文口播稿（可直接用于配音 & `Transcript.pdf`）

> *"While wheel encoders and the IMU provide smooth short-term dead reckoning, wheel slip and heading drift inevitably accumulate over turns and return trips. To bound this drift, we integrated real-time **Scan-to-Map ICP** localization fusion into `NavTask`, feeding double-buffered 360-degree LiDAR sweep snapshots directly into `amr_mission_apply_icp()`. Rather than blindly trusting every scan match, our pipeline enforces strict rejection gates: stale scans older than 250 milliseconds or sweeps captured during excessive motion are discarded; a 2-by-2 covariance eigenvalue check (`min_eig >= 0.045`) rejects geometrically degenerate corridors where longitudinal alignment is unobservable; and an update is fused—with damped position and heading steps—only when alignment RMSE improves and jump bounds hold. Live telemetry shows accepted ICP updates (`icpa`) incrementing during navigation while keeping occupancy-grid walls crisp. Under identical drift-injected test routes, enabling ICP increases completion from 9/10 to 10/10, cuts final position error by 24.7% (from 19.6 cm to 14.8 cm), and reduces final heading error by 55.7% (from 8.83° to 3.91°), achieving 99.78% completion with zero collisions across 1,800 multi-maze runs."*

---

## 3. ADC 按钮口径修正如何在视频与报告中展现（对应 8.2b User Interface & Report）

### 严禁踩坑红线
- **禁止**在视频或报告中声称“我们通过 ADC 分压电阻网络读取了多个 ADC 按钮”。
- **禁止**声称“Rotation X3 旋钮就是课程要求的 ADC 按钮”（评委一看电路和源码就会判定混淆概念）。

### 正确、诚实且专业加分的工程口径
明确区分 **ADC 模拟通道用途** 与 **安全按钮接口选型原因**：
1. **ADC1 (`PA0`) 实际职责**：专用于 **Rotation X3 模拟电位器**（12-bit 采样 + 硬件软件滤波），实现直行限速比例调节 `K` 与架空轮速连续测试，在上位机面板第 4 项实时显示 `knob` 原始 ADC 值（0–4095）与 `Permille` 比例。
2. **物理按钮实际职责**：板载 `PC13` (B1) 与 `PA1` 按键特意采用 **数字 GPIO + 中断/软件去抖锁存**，原因是从工程安全角度考虑，**硬急停触发不应依赖可能受供电波动或接触电阻漂移影响的模拟 ADC 阈值窗口**，数字开关能提供确定性的即时锁存停车；而模式切换、起点/终点设定与返程触发等非安全类交互则通过无线蓝牙控制台与 `ADC1` 旋钮分工完成。

### 视频 UI 段落可展示画面（15–20 秒）
- 拧动主板上的 Rotation X3 电位器，特写面板第 4 项 `knob` 读数随旋钮从 `0 → 4095` 平滑变化并限制轮速；同时展示在控制台发起/停止任务，并按一下小车硬急停按钮展示即时锁存。

### 英文口播稿（可直接用于配音 & `Transcript.pdf`）

> *"For the onboard user interface, `ADC1` channel `PA0` is dedicated to the Rotation X3 analog potentiometer, providing 12-bit speed scaling and safe bench-test wheel control with real-time readout on the dashboard. Rather than multiplexing push-buttons through a resistive ADC divider, we deliberately wired the physical emergency-stop inputs (`PC13` and `PA1`) as digital GPIO latches so safety cutoffs remain deterministic and immune to analog voltage drift, while mission start, goal selection, and return triggers are cleanly handled through our wireless Bluetooth console."*

### 技术报告直接可用的英文段落（适用于 Design Decisions / Limitations & Reflection 章节）

> **Analog-to-Digital Input Allocation & Button Trade-off**: In our final hardware revision, the STM32F446RE `ADC1_IN0` (`PA0`) channel samples the Rotation X3 potentiometer at 12-bit resolution with 20 ms temporal filtering to provide continuous velocity scaling (`K` mode) and raised-wheel bench duty control. Although the original briefing suggested multi-button sensing via an ADC resistor ladder, we retained digital GPIO inputs (`PC13` and `PA1`) for the physical stop switches. Using discrete digital GPIO rather than voltage-window thresholds avoids false triggers caused by contact resistance or battery rail sag on safety-critical E-stop latches, while non-safety mission controls (mode selection, start/goal coordinates, and return-to-base commands) are offloaded to the bidirectional Bluetooth console. Future revisions could allocate an additional ADC channel with a precision resistor ladder if standalone untethered mode cycling without the PC dashboard is required.

---

## 4. 建议产品视频结构时间轴参考（控制在 8–9 分钟内，留足安全余量）

1. **0:00 – 0:30**：片头（项目名 + **全体成员姓名与 BUPT 学号** + 小车整体硬件外观标注）
2. **0:30 – 2:30**：自主探索 + 建图 + 返程实车全流程演示（Think & Act 主秀）
3. **2:30 – 3:30**：**【本交接重点 1】FreeRTOS V10.4.6 多任务实时架构**（5 任务图 + `I` 指令实时数值 + 抢占急停 + 压测指标）
4. **3:30 – 4:40**：**【本交接重点 2】Scan-to-Map ICP 定位融合**（实车 `icpa` 递增 + 2D/3D 地图对齐 + 门限说明 + `icpcmp` 前后误差对比柱状图）
5. **4:40 – 5:45**：**【本交接重点 3】安全与用户交互**（Rotation X3 `ADC1` 旋钮限速 + GPIO 硬急停口径说明 + 架空模拟雷达断连急停 `fs=0x05`）
6. **5:45 – 7:00**：上位机工程工作台与仿真/测试闭环总结（1,800 组迷宫零碰撞 + 设计反思）
