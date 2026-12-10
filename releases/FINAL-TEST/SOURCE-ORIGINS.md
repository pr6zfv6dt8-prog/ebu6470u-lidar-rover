# FINAL-TEST 代码来源与变更清单

本次发布保留团队仓库完整 Git 历史。对照基线为历史发布标签 `final` 指向的 `f9f390c7feb21f2eaf7e0dd3f43acf23de35cce2`，车上已烧录的统一功能版本为 `57ed7291081f3ed65baea763f8250157f28adf53`。仓库原始来源为 `deepspace1111/ebu6470u-lidar-rover`，迁移前的历史保存在 `docs/migration-history.bundle`。第三方 HAL、CMSIS 和 RTOS 的声明与许可证随原目录保留。 [原项目](https://github.com/deepspace1111/ebu6470u-lidar-rover) · [旧版基线](https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover/tree/final) · [统一功能提交](https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover/commit/57ed729)

## 固件

以下路径相对于 `final-amr/firmware/`。

| 文件或模块 | 沿用的旧版部分 | FINAL-TEST 引入或改写的部分 |
| --- | --- | --- |
| `App/Src/mission.c`、`astar.c`、`ogm.c`、`icp.c`、`dwa.c` 及其头文件 | 直接沿用 `final` 的探索、建图、扫描匹配、路径规划与返程算法 | 通过 `amr_main.c` 在电机输出前增加演示调速和安全停车 |
| `App/Src/amr_board.c`、`amr_lidar.c`、`amr_i2c.c`、`amr_oled.c` | 直接沿用 PWM、编码器、雷达串口与启停命令、IMU 总线和 OLED 驱动 | 新逻辑复用 `amr_motor_hold`、`amr_motor_raw`、`amr_lidar_stop`、`amr_lidar_start` |
| `App/Src/amr_knob.c`、`App/Inc/amr_knob.h` | `final` 已有 PA0/ADC1 的读取、约 20 ms 采样、滤波和死区。原理沿用 `block2-motor-control/Bsp/Src/adc_knob.c` 的 PA0 取样和 `block2-motor-control/App/Src/control_core.c` 的 ADC 到占空比映射 | 增强零输出与采样异常处理，`amr_main.c` 复用滤波值实现导航速度比例，并使用 ADC 样本状态和原始值检查架空模式的启动条件 |
| `App/Src/amr_bt.c`、`App/Inc/amr_bt.h` | 沿用 USART2/USART3、接收队列与 `S/E/G/X/K` 解析框架 | 增加优先处理的 `!`、雷达恢复 `J`、架空命令 `Y0/Y1/Y2`；统一版为满足 32 KiB 链接限制省略旧的 `Q*` 队列标定命令 |
| `App/Src/amr_safety.c`、`App/Inc/amr_safety.h` | 沿用 B1、PA1 锁存、IWDG 与故障位框架 | 增加雷达急停锁存与来源记录，等待有效雷达帧后方可清除锁存 |
| `App/Src/amr_main.c` | 沿用设备初始化、导航调度、里程计、蓝牙命令分派与 `AMR`、`L` 遥测框架 | 新增架空电机输出、零位检查、1.2 秒心跳和导航互锁；加入有效整圈扫描超时与模拟断连；扩展 `knob`、`bs`、`lf` 遥测；`V` 使用最近一圈数据输出 `VIEW2` |
| `MDK-ARM/EBU6470U_AMR.uvprojx` | 沿用 STM32F446RE 目标、Keil 配置、启动文件和外部依赖 | 统一版包含 ADC、急停与空转相关源码。链接仍使用仓库原有 ARM Compiler 5 工具链 |
| `block2-motor-control/`、`block3-sensor-telemetry/`、`block4-rtos-navigation/`、`block5-maze-navigation/` | 阶段工程原样随仓库保留。Keil 工程引用既有启动、HAL、CMSIS、雷达解析和 IMU 航向文件 | 不涉及对阶段工程源码的改动 |

## 控制面板与测试

| 文件 | 来源与具体改动 |
| --- | --- |
| `dashboard/web/src/components/ProductShowcasePanel.tsx` | 四项验收展示布局最初来自 `94f7eff`。统一版在第 3 项接入断连与恢复、最近的 36 束 `L` 帧、字节计数、故障和轮速，第 4 项加入 `K`、架空确认、空转按钮和续期心跳 |
| `dashboard/web/src/store/roverStore.ts` | 沿用 `final` 的状态与地图框架、轮速样本和回放。增加 `lidar_cut`、`bench_duty`、最后一帧雷达数据及架空故障时序。轨迹插值与平滑跟随复用了团队提交 `fb3fd2f` |
| `LidarArena2D.tsx`、`LidarArena3D.tsx`、`TelemetryCharts.tsx` | 沿用 `final` 的地图、姿态和图表组件，并集成 `fb3fd2f` 的实时轨迹插值绘制、跟随与图表重绘优化。相关文件在 `dashboard/web/src/components/` |
| `dashboard/web/src/App.tsx`、`components/ControlSidebar.tsx`、`components/EngineeringDrawer.tsx` | 沿用模式选择、导航发射、串口与工程面板布局；接入展示页入口与架空模式下禁止导航的控制状态 |
| `dashboard/server/app.py` | 沿用 FastAPI、串口/RFCOMM、`L` 帧解析、上位机建图、导航握手和回放；新增断连控制转发、空转续期转发与同步遥测 |
| `dashboard/sim_bridge/sim_stream.c` | 沿用既有 C 仿真及固件算法链接。加入仿真旋钮比例和雷达断连/恢复锁存 |
| `dashboard/server/mock_rover.py`、`dashboard/server/test_e2e.py` | 沿用旧模拟串口和端到端测试框架，增加电位器、心跳超时、架空时断连、停转锁定、雷达帧显示与恢复验证 |
| `dashboard/web/dist/` | 由该版本的 TypeScript/React 源码通过 Vite 构建。重新生成入口与应用包。原有未变更的 Three.js 供应商包随构建输出保留 |

功能提交顺序可由 Git 历史复核。旋钮比例来自 `446a8d0`，雷达失联急停来自 `3eec202`，架空互锁和心跳来自 `77d3c31`，统一固件、双模式联动及最后帧展示来自 `57ed729`。 [四项展示](https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover/commit/94f7eff) · [实时建图改进](https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover/commit/fb3fd2f) · [旋钮调速](https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover/commit/446a8d0) · [蓝牙急停](https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover/commit/3eec202) · [架空演示](https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover/commit/77d3c31)

## 文档、制品及逐文件比对

- 交接报告及两份周记沿用团队历史中的 `f824ebf`、`4568ace`、`a81596e`、`c7accae`。
- 根目录及 Dashboard README 更新了本次发布入口。`final-amr/README.md` 和 `final-amr/docs/platform.txt` 在旧版说明上增补演示接线、遥测与互锁行为。
- 发布手册、来源说明、变更清单、固件校验文件和 `dashboard/server/requirements.txt` 随 FINAL-TEST 新增。发布目录的 HEX 是统一功能提交用 Keil 产生并已下载到实车的构建产物。`.gitattributes` 为该 HEX 禁用换行转换，使克隆后的文件字节与烧录版一致。
- [FILES.tsv](FILES.tsv) 列出 `final` 到本发布的全部 Git 文件变更。`A` 表示新增，`M` 表示修改，`D` 表示移除，`R` 表示重命名。Git 树中未出现在清单里的文件沿用基线内容。本地虚拟环境、临时编译中间文件和实车会话日志由各自的构建或运行流程产生。

```powershell
git diff --name-status --find-renames final FINAL-TEST
git diff final FINAL-TEST -- final-amr/firmware dashboard
git log --ancestry-path --oneline final..FINAL-TEST
```
