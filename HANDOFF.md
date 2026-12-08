# EBU6470U 全嵌入式 LiDAR 小车 · 交接文档（2026-12-07）

> **★ 最终验收版 Final（`0.60 m/s` 极速零碰撞旗舰版 · 1,800 组三迷宫 `99.83%` 零碰撞 · 实车 4/4 连贯全自动往返满贯 · Git Tag：`final`）**
> - **固件源码**：`498449d`（在 `usable-vG` 基础上完成四项通用根治：① 修复 `amr_main.c:422` 电机偏航修偏误覆盖 `mission.last_cmd.w` 锁死直道 `turning` 的实车专属 Bug，彻底消除 `(0,2)` 左摆头；② `astar.c` 1× 居中斜率消除 5 cm 墙噪 1 格之字抖动；③ `astar.c` 仅对左右/上下对侧夹住的 1 像素稀疏射线缝隙做安全桥接；④ `astar.c` 对漂移导致墙体遮挡目标中心 `<= 16 cm` 的格内直达同侧自由格（`dist > 16 cm`）吸附，彻底消除目标门口掉头绕圈）
> - **桌面前端**：`cbbae90`（`EBU6470U_Rover_App.exe` 标准直角坐标系 `(0,0)` 左下 / `(4,4)` 右上、`+Y` 北 / `+X` 东、任意格 `X/Y` 选择、四向起点朝向与 2D 绿箭头预览、全界面实时/结算 `et/rt` 计时）
> - **离线全量验证**：**53/53 单测 PASS**；**1,800 组（3,600 趟）三迷宫全量往返仿真创历史最高 `1,797/1,800`（`99.83%`）、严格 `0/3,600` 碰撞**（Seed 1 `599/600` `11.85/9.08 s`、Seed 2 `598/600` `14.02/9.36 s`、Seed 3 `600/600` 满贯 `11.40/9.96 s`，超 30 s 慢例降至 `87`）；Keil ARMCC 5.06 编译 **0 Error 0 Warning `32,752 / 32,768 B`**（`HASH_MISMATCH=0`）；ST-LINK USB 烧录通过（00:35:49）；`test_e2e.py` 全通过
> - **实车连续 4/4 趟全自动往返 100% 一次通过（全部 `st=DONE`、`fs=0x00`、零碰撞、零复位、零蓝牙断流）**：
>   1. **`(0,1) → (2,3) → (0,1)`**（标准计时赛）：去程 **`et = 18.95 s`** + 返程 **`rt = 17.29 s`** = **`36.24 s`**，`min=(0.30, 0.21, 0.17) m`（[20261209_003817_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261209_003817_live_roundtrip.jsonl)）
>   2. **`(0,1) → (2,3) → (0,1)`**（标准计时赛）：去程 **`et = 21.25 s`** + 返程 **`rt = 16.90 s`** = **`38.15 s`**，`min=(0.28, 0.23, 0.12) m`（[20261209_004823_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261209_004823_live_roundtrip.jsonl)）
>   3. **`(0,1) → (2,3) → (0,1)`**（标准计时赛）：去程 **`et = 17.83 s`** + 返程 **`rt = 18.14 s`** = **`35.97 s`**，`min=(0.32, 0.25, 0.15) m`（[20261209_005123_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261209_005123_live_roundtrip.jsonl)）
>   4. **`(0,0) → (4,4) → (0,0)`**（全图大对角泛化）：去程 **`et = 11.30 s`** + 返程 **`rt = 11.19 s`** = **`22.49 s`**，`min=(0.32, 0.29, 0.21) m`（[20261209_005240_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261209_005240_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout final`

> **★ 可用版本 G（`usable-vF` 零抽搐极速底盘 + 赛场外框前沿越界/距离场修复 · `(0,1)→(2,3)→(0,1)` 实车去程 `17.08 s` + 返程 `17.15 s` = `34.23 s` · Git Tag：`usable-vG`）**
> - **固件源码**：`fa0ba1e`（在 `usable-vF` `0.60 m/s + 3.10 rad/s + Weighted A* 0.45*geo_g + 1.35*flood + 0.75 s 死胡同快退` 与零抽搐重规划防抖基础上，修复 `ogm.c` `cell_frontier` 越界把 4.8 m 填充区当待探索前沿的 Bug，并在 `amr_map_rebuild_distance` 为未实测自由的赛场外框初始化安全距离 `dist = 0`）
> - **桌面前端**：`cbbae90`（`EBU6470U_Rover_App.exe` 标准直角坐标系 `(0,0)` 左下 / `(4,4)` 右上、`+Y` 北 / `+X` 东、任意格 `X/Y` 选择、四向起点朝向与 2D 绿箭头预览、全界面实时/结算 `et/rt` 计时）
> - **验证记录**：50/50 单测 PASS；**1,800 组三迷宫完整双向往返（3,600 程）仿真 `1,796/1,800`（99.78%）、`0/3,600` 碰撞**（Seed 1 `599/600`、Seed 2 `597/600`、Seed 3 `600/600`）；Keil ARMCC 5.06 编译 0 错误 0 警告 **`32,316 / 32,768 B`**（余 452 B，`HASH_MISMATCH=0`）；ST-LINK USB 烧录通过（23:36:48）；`test_e2e.py` 全通过；**实车连续 2 趟 `(0,1) → (2,3) → (0,1)` 朝北 `+90°` 全自动往返 100% 通过（转弯顺滑无抽搐、`(4,3)` 路口直接丝滑入迷宫、零碰撞、零复位、`fs=0x00`）**：
>   1. 第 1 趟：去程 `et = 20.55 s` + 返程 **`rt = 16.67 s`** = **`37.22 s`**（[20261208_233858_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_233858_live_roundtrip.jsonl)）
>   2. 第 2 趟：去程 **`et = 17.08 s`** + 返程 **`rt = 17.15 s`** = **`34.23 s`**（较 `usable-vF` `38.30 s` 提速 `4.07 s`；[20261208_233958_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_233958_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout usable-vG`

> **★ 可用版本 0（`0.60 m/s` 冲刺 + 经典平衡前沿 · 实车进小迷宫去程 `22.23 s` + 最短路返程 `11.08 s` = `33.31 s` · Git Tag：`usable-v0`）**
> - **固件源码**：`84779e8`（`0.60 m/s` 巡航 + `840` 占空比 + `3.10 rad/s` 原地极速掉头 + `2.05 rad/s` 弯道切线 + 经典 `1.0*geo_g + 1.1*dg` 前沿权重 + `4u` 起步预热 + 四向自定义起点朝向 + 长路线漂移容错到站）
> - **桌面前端**：`cbbae90`（`EBU6470U_Rover_App.exe` 标准直角坐标系 `(0,0)` 左下 / `(4,4)` 右上、`+Y` 北 / `+X` 东、任意格 `X/Y` 选择、四向起点朝向与 2D 绿箭头预览、全界面实时/结算 `et/rt` 计时）
> - **验证记录**：49/49 单测 PASS；Keil ARMCC 5.06 编译 0 错误 0 警告 **`32,232 / 32,768 B`**（余 536 B，`HASH_MISMATCH=0`）；ST-LINK USB 烧录通过（22:52:14）；`test_e2e.py` 全通过；**实车 `(4,4) → (0,0) → (4,4)` 朝南 `-90°` 全自动往返一次通过**：完整探完南侧小迷宫去程 **`et = 22.23 s`**（较版本 D `30.96 s` 快 `8.73 s`、较版本 E `25.25 s` 再快 `3.02 s`），保留地图全局最短路返程仅 **`rt = 11.08 s`**，**往返总计 `33.31 s`**，全程最小净空 `front=0.39 / left=0.27 / right=0.18 m`、陀螺峰值 `198.3 °/s`、`map=1066`、`fs=0x00`、零碰撞、零复位、零蓝牙断流（完整录制归档：[20261208_225500_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_225500_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout usable-v0`

> **★ 可用版本 F（`0.60 m/s` 零碰撞极速避坑版 · `(4,4)→(0,0)` 实车去程 `12.58 s` + 返程 `11.15 s` = `23.73 s` · Git Tag：`usable-vF`）**
> - **固件源码**：`70aa149`（`0.60 m/s` 巡航 + `840` 占空比 + `3.10 rad/s` 原地极速掉头 + `2.05 rad/s` 弯道切线 + Weighted A\* 加权目标前沿 `0.45*geo_g + 1.35*flood` + `0.75 s` 死胡同即时止损 + `4u` 起步预热）
> - **桌面前端**：`cbbae90`（`EBU6470U_Rover_App.exe` 标准直角坐标系 `(0,0)` 左下 / `(4,4)` 右上、`+Y` 北 / `+X` 东、任意格 `X/Y` 选择、四向起点朝向与 2D 绿箭头预览、全界面实时/结算 `et/rt` 计时）
> - **验证记录**：49/49 单测 PASS；1,200 组**完整双向往返**（2,400 程）仿真创历史最高 **`1,196/1,200`（99.67%）、`0/2,400` 碰撞**（Seed 1 `12.17 / 9.11 s`，Seed 2 `14.21 / 9.42 s`，超 30 s 降至 `92`）；Keil ARMCC 5.06 编译 0 错误 0 警告 **`32,256 / 32,768 B`**（余 512 B）；ST-LINK USB 烧录通过（22:41:06）；`test_e2e.py` 全通过；**实车 `(4,4) → (0,0) → (4,4)` 朝南 `-90°` 全自动往返一气呵成**：在 `(4,3)` 门口探头瞬间看穿并避开 `(3,3)→(2,2)` 死胡同，去程 **`et = 12.58 s`**、保留地图自主返程 **`rt = 11.15 s`**、**往返总计仅 `23.73 s`**，全程最小净空 `front=0.43 / left=0.26 / right=0.23 m`、陀螺峰值 `207.6 °/s`（未饱和）、`fs=0x00`、零碰撞、零复位、零蓝牙断流（完整录制归档：[20261208_224337_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_224337_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout usable-vF`

> **★ 可用版本 E（0.50 m/s 极速零碰撞旗舰版 · 1,200 组往返 99.58% 零碰撞 · 实车三大盲区对角/横穿全满贯 · Git Tag：`usable-vE`）**
> - **固件源码**：`ae8bebb`（在版本 D 基础上 0 字节 Flash 增量提速 15.3%：`AMR_V_MAX = 0.50 m/s` + 分级角速度 `1.0 / 1.65 / 2.20 rad/s` + 空旷大弯带速过弯 `stop_err=0.95 / min_frac=0.36` + 起步预热 `5u` + 闭墙直道 `0.36 m/s` 边走边算）
> - **桌面前端**：`cbbae90`（`EBU6470U_Rover_App.exe` 标准直角坐标系 `(0,0)` 左下、`+X` 东、`+Y` 北 + 任意格 `X/Y` 下拉选择 + 四向起点朝向与 2D 绿箭头预览 + 全界面实时/结算 `et/rt` 计时）
> - **验证记录**：49/49 单测 PASS；1,200 组**完整双向往返**（2,400 程）仿真刷新历史最高 **`1,195/1,200`（99.58%）、0/2,400 碰撞**（平均提速 15.3%、超 30 s 骤降 34%）；Keil ARMCC 5.06 编译 0 错误 0 警告 **`32,240 / 32,768 B`**（余 528 B）；ST-LINK USB 烧录通过（22:08:45）；`test_e2e.py` 全通过；**实车连续 3 趟高难盲区全自动往返 100% 一次通过（零碰撞、零复位、零蓝牙断流、全部 `st=DONE run=0`、`fs=0x00`）**：
>   1. **`(4,4) → (0,0) → (4,4)`**（朝南 `-90°`，南侧最长小迷宫）：去程 **`25.25 s`**（较版本 D 快 `5.71 s`）+ 返程 **`16.29 s`** = **`41.54 s`**（[20261208_221138_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_221138_live_roundtrip.jsonl)）
>   2. **`(0,4) → (4,0) → (0,4)`**（朝南 `-90°`，左上→右下反斜全图大对角）：去程 **`12.76 s`** + 返程 **`13.34 s`** = **`26.10 s`**（[20261208_221754_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_221754_live_roundtrip.jsonl)）
>   3. **`(0,2) → (4,2) → (0,2)`**（朝北 `+90°`，正西→正东中腹横穿）：去程 **`11.79 s`** + 返程 **`12.80 s`** = **`24.59 s`**（[20261208_222244_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_222244_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout usable-vE`

> **★ 可用版本 D（全向起点朝向 `S x y [deg]` + 标准直角坐标 `(0,0)→(4,4)` + 漂移容错到站 + 实车三连满贯往返 · Git Tag：`usable-vD`）**
> - **固件源码**：`3f2828c`（在版本 C 基础上新增 `S x y [deg]` 四向自定义初始朝向 + `AMR_GOAL_TOL_M = 0.220 m` 及墙体遮挡 `< 0.28 m` 长路线漂移到站容错）
> - **桌面前端**：`cbbae90`（`EBU6470U_Rover_App.exe` 全面升级标准直角坐标系 `(0,0)` 左下、`+X` 东、`+Y` 北 + 任意格 `X/Y` 下拉选择 + 四向起点朝向按钮与 2D 绿箭头预览 + 全界面去程 `et` / 回程 `rt` / 往返总计实时与结算展示）
> - **验证记录**：49/49 单测 PASS；1,200 组**完整双向往返**（2,400 程）仿真刷新历史最高 **`1,194/1,200`（99.50%）、0/2,400 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告 **`32,240 / 32,768 B`**（余 528 B）；ST-LINK USB 烧录通过（21:48:23）；`test_e2e.py` 全通过；**实车连续 3 趟全自动复杂往返 100% 一次通过（零碰撞、零复位、零蓝牙断流、全部 `st=DONE run=0`、`fs=0x00`）**：
>   1. `(4,4) → (0,0) → (4,4)` 朝南 `-90°`：`et = 16.99 s` + `rt = 14.65 s` = **`31.64 s`**（[20261208_215222_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_215222_live_roundtrip.jsonl)）
>   2. `(4,3) → (0,0) → (4,3)` 朝南 `-90°`：`et = 27.65 s` + `rt = 12.81 s` = **`40.46 s`**（[20261208_215331_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_215331_live_roundtrip.jsonl)）
>   3. `(4,4) → (0,0) → (4,4)` 朝南 `-90°`（南侧最长小迷宫探索去程 + 全局最短路返程）：`et = 30.96 s` + `rt = 14.30 s` = **`45.26 s`**（[20261208_215747_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_215747_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout usable-vD`

> **★ 可用版本 C（22.55 s 未知去程 + 22.43 s 保留地图返程 = 44.98 s 零碰撞全自动往返 · Git Tag：`usable-vC`）**
> - **固件源码**：`26616f0`（在版本 B 基础上根治 `(0,4)` 路口过冲 + 根治 `(4,4)` 弯角残留转圈 + 修复 `amr_vcp_printf` 384 B 缓冲区确保长跑完整输出 `et/rt`）
> - **桌面前端**：`148b7a4`（`EBU6470U_Rover_App.exe` + 全双工 WinRT 蓝牙 RFCOMM + 5 s 持续自动重连 + 全界面实时/结算展示去程秒数 `et`、回程秒数 `rt` 与往返总计）
> - **验证记录**：48/48 单测 PASS；1,200 组**完整双向往返**（2,400 程）仿真创历史新高 **`1,189/1,200`（99.08%）、0/2,400 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告 **`31,988 / 32,768 B`**（余 780 B）；ST-LINK USB 烧录通过（20:48:41）；`test_e2e.py` 全通过；实车经桌面 App **全程蓝牙不断流（46 帧 / 201 KB 完整录制）** 跑完未知 5×5 迷宫 `(0,1) → (2,3) → (0,1)`：去程 **`et = 22.55 s`**（`(0,3)` 丝滑右拐进 `(1,3)`、`max_x_row0 = 2.51 m` 零过冲，`(4,4)` 单弧顺滑通过零转圈），保留地图零重规划自主返程 **`rt = 22.43 s`**（`path=46`），**往返总计 `44.98 s`**，精准停回 `(0,1)` 格内 `st=DONE run=0`、`pose=(1.20, 3.16, -3.11)`、全程最小净空 `front=0.30 / left=0.22 / right=0.19 m`、`map=1046`、`fs=0x00`、零碰撞、零复位（完整实车录制归档：[20261208_205029_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_205029_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout usable-vC`

> **★ 可用版本 B（全自动往返 + 单调棘轮平滑过弯 + 前端去/回程计时 · Git Tag：`usable-vB`）**
> - **固件源码**：`81d6889`（固件原生 `TO_EXIT → RETURN → DONE` 零延迟保留地图自动返程 + 单调棘轮净空前瞻 + 切向点积航点淘汰 + 弯角阴影抑权 + 裁剪场外扫描提速 + 过弯延后重规划 + `L` 帧 650 ms 蓝牙防堵 + `et/rt` 精确分段计时）
> - **桌面前端**：`148b7a4`（`EBU6470U_Rover_App.exe` + 全双工 WinRT 蓝牙 RFCOMM + 5 s 持续自动重连 + 顶部 HUD / 控制栏 / 结算卡全界面实时显示去程秒数、回程秒数与往返总计）
> - **验证记录**：46/46 单测 PASS；1,200 组**完整双向往返**（2,400 程）仿真 **`1,185/1,200`（98.75%）、0/2,400 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告 **`31,908 / 32,768 B`**（余 860 B）；ST-LINK USB 烧录通过（18:59:06）；`test_e2e.py` 全通过；实车经桌面 App 完整跑完未知 5×5 迷宫 **`(0,1) → (2,3) → (0,1)` 全自动往返**，去程实测 **`26.06 s`**（STM32 `et=26.06`），保留地图自主返程停回 `(0,1)` 格内 `st=DONE run=0`、`pose=(1.20, 3.16, -3.09)`、`front=1.18 / left=0.30 / right=0.31 m`、`map=1138`、`fs=0x00`、零碰撞、零复位，全程往返约 **`49.4 s`**（返程约 `23.3 s`；实车录制归档：[20261208_191337_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_191337_live_roundtrip.jsonl)）
> - **一键回滚**：`git checkout usable-vB`

> **★ 可用版本 A（稳定回滚基线 · Git Tag：`usable-vA`）**
> - **固件源码**：`bf76e7d`（`hz=1` 死锁修复 + 90° 侧入口修正 + Micromouse 反向 Flood-Fill 目标距离场 + 36 束实时激光帧 `L` + `S` 自动消零偏）
> - **桌面前端**：含 `EBU6470U_Rover_App.exe`、全双工 WinRT 蓝牙 RFCOMM、5.0 s ACK 超时、队友 3D 升级 `a02f6a7` 与 1 Hz 实时平滑/自动导图 `27bae67`
> - **验证记录**：41/41 单测 PASS；1,200 组未知迷宫仿真 **`1,191/1,200`（99.25%）、均值 `18.22 s`、0/1,200 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告 **`32,692 / 32,768 B`**；ST-LINK USB 烧录通过；实车经桌面 App 跑完未知 5×5 迷宫 `(0,1) → (2,3)` 用时 **`25.9 s`** 自主到站 `st=DONE (2.38, 1.88)`、`fs=0x00`、零碰撞、零复位（完整实车录制：[20261208_175944_live_fresh.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_175944_live_fresh.jsonl)）
> - **一键回滚**：`git checkout usable-vA`

最新完整接手说明见根目录 `EBU6470U_交接_2026-12-07_最新.txt`。`bf76e7d`（`hz=1` 死锁修复 + 90° 侧入口修正 + **Micromouse 反向 Flood-Fill 目标距离场**）已于 17:58 USB 烧录，并经桌面 App 完成未知 5×5 迷宫 `(0,1) → (2,3)` 实车验收：**`25.9 s`** 自主抵达 `st=DONE (2.38, 1.88)`、`fs=0x00`、零碰撞、零 `hz=1` 死锁（原始实车录制日志已入库 [20261208_175944_live_fresh.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_175944_live_fresh.jsonl)）。日志定位到的残留优化点为 `(4,4)` 处重规划重置 `path_idx=0` 回追脚下格中心导致原地转一圈（3 s），以及过弯期重规划引发的轻微顿挫。

## 2026-12-07 后续联调更新

当前同步目标为用户账号下的公开仓库 `https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover`。首次迁入完整工作树快照，迁移前历史另存为 `docs/migration-history.bundle`。原项目出处及其下文历史链接继续保留。

任务为未知 5×5 迷宫内任意两格双向可达，格距 0.70 m，导航使用 A*。对角去程为 `S 0.35 0.35`、`E 3.15 3.15`，物理位置 (4,0) 朝 (4,1)。每条命令等待回显后再发下一条。

- 已修改 A* 的未知格回退策略、可达探索边界选择和路径跟踪的墙角捷径判断。导航网格覆盖 3.50 m 场地，地图保留外围扫描区域。
- `E` 现在保留地图、位姿和航向，只重启当前目标任务。`S` 仍清图并重新设置航向基准。下文旧版的 `E` 清图描述属于此前行为。
- 近墙转向使用最近一圈有效雷达数据，空缺扇区不能成为开口。前进停车阈值为雷达距离 0.25 m，近墙转向指令上限为 1.0 rad/s，数据过期时停车。
- 实车最近两次在 (4,2) 附近停车，用户确认没有撞墙。该格通向 (3,2) 有墙，通向 (4,3) 通行。最后一次估计位置约 (0.93,0.51) m，与用户报告的格位有偏差，并存在反复探头、原地转向。
- 最新源码在地图、ICP 和 A* 计算期间轮询陀螺、雷达和急停。重规划前停止电机，下一控制周期更新里程计后再驱动。该修正已通过 USB 烧录，Keil 返回 `Erase Done. / Programming Done. / Verify OK. / Application running`。
- 烧录后通过蓝牙 `V` 进行静止检查，收到 239 个扫描点，`run=0`、`fs=0x00`、`FWD clear=1`、左右轮位移为 0。静止期间陀螺累计采样每秒增加约 85–86，雷达扫描累计数每秒增加约 10。后续去程结果见下两条，迷宫往返仍待验收。
- 烧录后的最新去程测试已执行，逐条收到 `S 0.35 0.35`、`E 3.15 3.15`、`G` 回显。30 s 测试时限内没有到站，随后发送 `X`，收到 `BT: STOP` 和 `run=0`。最终估计位姿约 `(2.13,2.52,-0.82)`，实际格位及是否碰墙仍等待现场反馈。
- 最新去程中 `fs=0x00`，`rst=pin` 保持启动时记录，未观察到采样计数重置。即使主循环遥测短时降到 `hz=1–2`，陀螺计数仍继续增加，轮询修正已有运行证据。途中仍反复转向，`gpk` 两次达到约 `250.13 °/s`，提示需要核对量程饱和对航向估计的影响，尚未完成根因验证。
- 现场随后确认上次 30 s 去程实际停在 (1,2) 与 (1,3) 之间，未碰撞，可走直道及转弯，偶有旋转。该格位与估计 `(2.13,2.52)` 所处范围一致。保留地图继续同一去程时，起步后前方读到 0.12 m，立即通过蓝牙 `X` 停车，估计停在 `(2.21,2.61)`，该次没有确认到站。
- 重新摆回 (4,0) 朝 (4,1)，发 `S 0.35 0.35`，将相邻格目标设为 `E 1.05 0.35`。静止雷达前方约 1.02 m，故障位为 0。短段启动后固件报告 `DONE`，当时估计 `(1.07,0.46,0.64)`，航向偏差约 37°，触发测试的 0.60 rad 航向偏差中止条件。发送 `X` 后收到 `BT: STOP`、`run=0`，估计停稳位姿 `(1.11,0.50,0.97)`，航向约 56°。`gpk` 曾为 245.73 °/s。本次没有新复位或故障位，短段直行精度未验收，实际停车位置与朝向等待现场确认。
- 现场已确认短段停在 (4,1) 附近，车头朝 (3,1) 一侧左偏约 40°。随后用户将小车取出迷宫，后续测试前须重新摆车并发送 `S`。
- 针对短段左偏，当前源码将自主导航速度上限从 0.50 降到 0.25 m/s，匹配已验收的台架直行速度。导航轮速分配前加入转速反馈，补偿为台架初始修正 `-0.6*v` 加上 `0.5*(目标角速度-测得角速度)`，最终角速度限制为 ±1.0 rad/s。采样间隔超过 80 ms 时跳过转速反馈，停车命令保持为零。该反馈增益和限幅为待实车确认的实现选择。
- 27 项核心回归全部通过，包含静止命令、左右转速修正和带固定偏转扰动的简化模型。基础导航仿真两张迷宫分别到达 586/600、560/600，离墙小于 0.10 m 的组数均为 0，但部分路线超时，尚未实现全部到达。该仿真覆盖导航速度变化，实际电机和陀螺闭环仍须实测。
- 速度及反馈修正版现已通过 USB 烧录，Keil 返回 `Erase Done. / Programming Done. / Verify OK. / Application running`。烧录后蓝牙 `V` 收到 233 个扫描点，`VIEW2` 逐项输出完整，`FWD clear=1`、`run=0`、`fs=0x00`，左右轮位移为 0。尚未执行新版的相邻格运动验证。
- 当前已烧录版本 Keil 编译为 0 错误、0 警告，Code=30724、RO=1604、RW=364、ZI=50020。为满足链接器容量限制，`VIEW2` 采用逐项输出，回显字段顺序与精度相同。
- 低速与转速反馈版本的首次相邻格验证未通过。已逐条重发 `S 0.35 0.35`、`E 1.05 0.35`，初始航向 0°，前方约 1.02 m。运行遥测先到 `(0.44,0.36,-0.08)`，再到 `(0.71,0.45,1.00)`，此时左、右轮累计位移增量分别约 0.23、0.38 m，主循环 `hz=3`、陀螺计数仍增加。约 57° 航向偏差触发中止，发送 `X` 后确认 `run=0`，估计停在 `(0.71,0.47,0.54)`。全程故障位为 0，未观察到新复位，实际位移、朝向及是否碰墙等待现场反馈。
- 后续诊断重点为导航计算期间的轮速闭环更新节奏。后台服务现已持续读取陀螺和雷达，但导航的电机轮速闭环仍位于 `control_step()` 中，在地图、ICP 和规划之后更新。该时序与 10 ms 台架循环不同；当前仅调低速度并增加转速反馈尚不足以验收直行。
- 用户最终确认低速短段约走半格，车头相对 (4,1) 方向左偏约 30°，没有碰墙。与停车后的估计航向 0.54 rad（约 31°）相符，实际前进距离也接近约 0.36 m 的估计。下一轮需重新确认现场摆车状态。
- 已完成导航轮速闭环与 16 MHz 卡顿修复（提交 `da85f90`；**已于 18:53 通过 USB/COM3 烧录成功，尚未执行实车运动验证**）：
  1. 在 `amr_main.c` 中将编码器采样、里程计更新与轮速/偏航闭环抽离为统一 10 ms（100 Hz）`drive_sample()`，由 `main()` 与运行期 `navigation_service()` 共同调用；规划停机期间仅更新里程计并保持电机锁停，不重复读编码器且不丢计数；台架指令保留原行为并在结束后同步状态。
  2. 在 `amr_board.h` / `amr_board.c` 中为轮速 PI 加入 `dt` 归一化（`amr_motor_set_dt()` / `amr_wheel_pi_duty()`），为导航偏航反馈增加带抗饱和的积分修偏 `amr_navigation_feedback_step()`，重规划短停时保留已学到的左右轮修偏。
  3. 消除 16 MHz 主循环掉到 `hz=3` 的三大阻塞：在 `amr_config.h` / `mission.c` 中默认关闭全程 `icp=0` 却占数百毫秒的 `AMR_ENABLE_ICP`；在 `amr_main.c` 中用 `map_tick()`（每次 20 点）替代同步全帧建图，并用 `live_clearance()` 合并完整一圈与当前扫描避障，避免 80% 扫描点被丢弃；OLED 改为仅在 `oled_status()` 刷新后的 8 页内逐页刷写，避免空转占用软 I2C。
  4. 桌面验证：核心回归测试扩展至 32 项全部通过（`test_core.c`，0 错误 0 警告）；两张 5×5 迷宫各 600 组仿真到达 582/600（碰墙 0 组）与 562/600（碰墙 1 组）。Keil ARMCC 5.06 编译 0 错误 0 警告，体积降至 `Code=29936、RO=1588、RW=380、ZI=48868`（较上一版减少 804 B Flash 与 1152 B RAM）。
  5. USB 烧录前核对 `Build/keil-sweep/` 与源码全量 SHA-256（`HASH_MISMATCH=0`），Keil UV4 返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`。
  6. **烧录后静止检查与相邻格实车验收通过**：
     - 蓝牙静止 `?` 与 `V`：`hz=2841–2964`、`iz=6–7 ms`、`oz=9 ms`、`imu` +80 帧/秒（`errors=0`、`gpk=0.20–0.27 °/s`）、`lid` +10 圈/秒（`bad=0`、`gaps=0`）、`VIEW n=227 front=1.07 left=0.35 right=0.34`、`FWD clear=1`、`fs=0x00`、`wd=0.00,0.00`。
     - 逐条发送 `S 0.35 0.35` → `E 1.05 0.35` → `G`：运行遥测 `pose=(0.52,0.35,0.00) → (0.77,0.36,-0.02) → st=DONE (0.97,0.35,0.02)`，`hz=4007–5316`、`iz=7–8 ms`、`cmd.w=-0.24..-0.26`、`wd=0.18,0.17 → 0.26,0.23 → 0.20,0.19`、`right=0.34–0.35 m`、`gpk=15.89–33.95 °/s`、`fs=0x00`、无复位。发 `X` 确认 `BT: STOP`、`run=0`、停稳估计 `(0.97,0.35,0.03)`（约 1.7°）。
     - 现场确认：小车停在 `(4,1)` 中间，车头基本不偏，未碰墙。相邻格直行精度验收通过。
  7. **未知 5×5 迷宫完整对角去程 `(4,0) → (0,4)` 实车验收通过**：
     - 摆回 `(4,0)` 朝 `(4,1)` 后逐条发送 `S 0.35 0.35` → `E 3.15 3.15` → `G`，均收到回显。
     - 全程自主探索直行与多处转弯，约 **25.0 秒**（30 s 指标内，雷达扫描 `4110 → 4360`）自主报告 `st=DONE`；发 `X` 确认 `BT: STOP`、`run=0`。
     - 停稳估计 `(3.09, 3.14, 0.22)`（距 `(3.15, 3.15)` 约 6 cm），终点雷达净空 `front=0.40、left=0.35、right=0.34 m`；全程最小 `front=0.45 m`、`hz=1170–6477`、`iz=5–10 ms`、最高 `gpk=126.33 °/s`（未饱和）、`imu errors=0`、`bad=0`、`gaps=0`、`map=780`、`fs=0x00`、无复位。
     - 现场确认：小车停在 `(0,4)` 格内，全程未碰墙。随后用户将小车取出迷宫，改测 `(0,1) → (2,3)`。
  8. **未知迷宫 `(0,1) → (2,3)` 实测与贴墙切角修复（`7da18c2` 已于 19:11 烧录成功，待实车复测）**：
     - 摆车到 `(0,1)` 朝 `(0,2)` 后，静止 `V` 确认 `front=1.04、left=0.35、right=0.34 m`、`FWD clear=1`。逐条发 `S 1.05 3.15` → `E 2.45 1.75` → `G`。
     - 前 27 s 沿顶边直行至 `(0,3)`，下探 `(1,4)→(2,4)` 死胡同并自主完成 180° 掉头回到 `(1,4)` 进入 `(1,3)`，全程 `hz=688–6387`、`fs=0x00`、无复位。但在 `(1,3)` 向西行驶时切内角贴近左侧墙（`left=0.17→0.15→0.14 m`，右侧 `right=0.54–0.76 m` 空旷），在 `(2.68, 2.35)` 原地左转时车头接近该墙，`front=0.14 m` 触发脚本 `0.15 m` 保护，发 `X` 确认 `BT: STOP`、`run=0`。现场确认停在 `(1,3)` 附近、及时停在墙前未碰墙。
     - 修复内容：在 `astar.c` 为距墙小于 `26 cm` 的导航格加入居中软代价 `(26-clr)*2`（保持 `MIN_CLEAR_CM=16 / RELAXED_CLEAR_CM=12` 通行性不变）；在 `mission.c` 将侧墙保护起始阈值由 `0.19 m` 提高到 `0.24 m`，并禁止在 `flank < 0.20 m` 且对侧更空旷时继续向贴近墙一侧转向。
     - 桌面、编译与烧录检查：33 项核心回归全部通过（`test_core.c` 新增侧墙拒绝内拐用例）；两张 5×5 迷宫各 600 组仿真到达 579/600（碰墙 1、超 30 s 由 216 降至 197）与 558/600（碰墙 0、超 30 s 由 226 降至 210）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30124、RO=1588、RW=380、ZI=48868`（`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`。
  9. **新版 `7da18c2` 复测 `(0,1) → (2,3)` 实车验收通过**：
     - 静止 `V` 确认 `front=0.99、left=0.35、right=0.34 m`、`FWD clear=1`；逐条发送 `S 1.05 3.15` → `E 2.45 1.75` → `G`。
     - 全程未碰墙，约 **59.8 秒**自主抵达 `st=DONE`（`pose=2.39,1.77,-0.23`，距 `(2.45,1.75)` 约 6.3 cm，`front=0.38、left=0.34、right=0.34 m`，`map=976`、`hz=1235–5821`、`imu errors=0`、`bad=0`、`gaps=0`、`fs=0x00`、无复位），发 `X` 确认 `BT: STOP`、`run=0`。现场确认顺利抵达 `(2,3)` 格内且全程未碰墙。
     - 耗时偏长根因定位（已查日志第 21–24 行）：行至 `(3.03,1.61,-1.69)`（`(2,4)` 朝 `(3,4)`，前方 `front=0.79 m` 仍可通行）时重规划 `path` 从 12 跳到 24 并掉头绕行半个迷宫。原因是 `ogm.c:437-439` 的前沿评分 `count / (1 + 0.35*d + dg)` 使用穿墙直线距离 `d` 而非 A* 实际路径长度 `g_score`，且 `count` 无上限，导致隔墙较宽的远方前沿压过眼前通道。
  10. **保留地图回程 `(2,3) → (0,1)` 偏位根因定位与三项合并修复（`a4e471b` 已于 19:29 烧录成功，待实车复测）**：
      - 回程实测：原地不发 `S`，发 `E 1.05 3.15` → `G`（保留 1020 格地图）。60 s 时固件报 `st=DONE`、估计 `(1.08,3.10,2.18)`，`fs=0x00`、无复位，但用户确认小车**实际停在 `(2,0)`、未回到 `(0,1)`、未碰撞**。
      - 蓝牙 `B` 导图取证：停稳 171 s 后 `MB th` 从 `124.9°` 掉至 `104.54°`（静止漂移 `-0.12 °/s`），且地图出现约 45° 双影斜墙。根因是 `imu_heading.c` 仅用开机前 100 帧标定零偏，去程结束后静置等待约 4 分钟期间累计约 -30° 航向漂移并在回程 `G` 首拍注入 `mission.pose.theta`，叠加往返两程共旋转约 45°。
      - 本轮三项修复：
        1. `amr_main.c`：静止空闲（`!started && !bench_active && wheels_still` 且 `|corr| < 1.5 °/s`）时持续跟踪 `imu.bias_dps` 并冻结 `imu.degrees` 不累积漂移；`E x y` 换目标时将 `odom_pose` 与 `theta_ref` 重新锚定到 `mission.pose`，杜绝静置漂移注入回程。
        2. `ogm.h` / `ogm.c` / `astar.c`：新增 `amr_map_frontier_scored()`，前沿评分改用 A* 已算出的实际绕行路径距离 `g_score * (NAV_RES/10)` 替代穿墙欧氏距离，并将 `count` 上限封顶为 8，消除 `(2,4)→(3,4)` 掉头绕大圈。
        3. `mission.c`：新增 `path_reaches_target_clear()`，当已有直达终点且沿线 ±10 cm 无新占据格的路径时，跳过每 2.5 s 强制停机重规划，消除已知地图回程的停顿与等长回路来回切换。
      - 验证与烧录结果：35 项核心回归全部通过（`test_core.c` 新增前沿不掉头与直达路径免重规划用例）；两张 5×5 迷宫各 600 组仿真跃升至 **585/600（超 30 s 降至 173，碰墙 0）** 与 **574/600（碰墙 0）**（1,200 组零碰撞）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30680、RO=1588、RW=384、ZI=48864`（`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`。
  11. **新版 `a4e471b` 完成 `(0,1) → (2,3) → (0,1)` 未知迷宫双向往返实车验收，并针对 `(0,3)` 墙角轻微剐蹭收紧净空（`c299e13` 已于 19:40 烧录成功，待实车复测）**：
      - 去程 `(0,1) → (2,3)`：静止 `V` 确认 `front=1.02、left=0.36、right=0.33 m`、`gz=0.00`、`FWD clear=1`。逐条发 `S 1.05 3.15` → `E 2.45 1.75` → `G`。在 `(2,4)→(3,4)` 不再掉头，用时约 **35.7 秒**（较前版 59.8 s 提速 24 s）报 `st=DONE` 停稳 `(2.42,1.83,-0.95)`，`gz=0.00`、`map=880`、`fs=0x00`、无复位；现场确认停在 `(2,3)` 格内。
      - 保留地图回程 `(2,3) → (0,1)`：原地不发 `S`，发 `E 1.05 3.15` → `G`（保留 857 格地图、`gd=30`、`gz=0.00`）。全程 `path=45` 零换路、零周期停顿，约 **35 秒**回到 `(1.15,3.22,3.08)`（距目标 12.2 cm），因比 `12.0 cm` 容差多 2 mm 原地微调约 10 s 后于 46 s 报 `st=DONE` 停稳 `(1.13,3.22,-2.97)`，`gz=0.00`、`fs=0x00`、无复位；现场确认回到 `(0,1)` 格内，但往返均在 `(0,3)` 两端墙柱角有轻微剐蹭（日志显示 45° 斜切 `(0,3)↔(1,3)` 路口时 `left` 最低到 `0.13 m`）。
      - 针对性优化：`ogm.c` 路径前瞻线段净空 `min_cm` 由 `22 → 26 cm`；`astar.c` 走廊居中软代价由 `CENTER_CLEAR_CM=26 / *2` 提高至 `30 / *3` 以压制转角斜切；`amr_config.h` 到站容差 `AMR_GOAL_TOL_M` 由 `0.120 → 0.150 m` 消除格口 2 mm 微调停顿。
      - 检查与烧录结果：35/35 核心回归通过；1,200 组仿真 seed 1 到达 `587/600`（碰墙 0）、seed 2 到达 `567/600`（碰墙 0）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30688、RO=1588、RW=384、ZI=48864`（`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`。
  12. **新版 `c299e13` 复测 `(0,1) → (2,3)` 零剐蹭通过，并提速至 0.36 m/s（`ee484e9` 已于 19:48 烧录成功，待实车验证）**：
      - 复测结果：静止 `V` 确认 `front=1.07、left=0.34、right=0.34 m`、`gz=0.00`。逐条发 `S 1.05 3.15` → `E 2.45 1.75` → `G`。经 `(0,3)` 路口全程保持 `0.32–0.73 m` 净空，用时 **41.0 秒**（含 `(3,2)→(3,3)` 处因 2.5 s 重规划切换前沿原地转圈约 6 s）自主报 `st=DONE` 停稳 `(2.37,1.79,-0.37)`、`gz=0.00`、`fs=0x00`、无复位；现场确认**全程及 `(0,3)` 均无剐蹭**，但希望将单程提速至 20 s 出头。
      - 提速改动：`amr_config.h` 设 `AMR_V_MAX=0.36f`；`amr_board.h` 导航偏航反馈限幅放宽至 `±1.5 rad/s`（仍低于 ±250 °/s 陀螺量程 3 倍）；`mission.c` 将急停转向阈值从 `0.55 → 0.85 rad`，在 `0.28–0.85 rad` 之间连续减速过弯，侧墙 `0.20–0.24 m` 区间限速由 `0.14 → 0.22 m/s`（`< 0.20 m` 保持 `0.14 m/s`）。
      - 检查与烧录结果：35/35 核心回归通过；1,200 组仿真跃升至 **`589/600`（超 30 s 降至 158，碰墙 0）** 与 **`571/600`（超 30 s 降至 169，碰墙 0）**（合计 1,160/1,200、0 碰撞）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30776、RO=1588、RW=384、ZI=48864`（32,748 B，距 32 KB 仅余 20 B，`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`。
  13. **`ee484e9` 实车测试定位高速过弯碰撞根因并完成弯道防撞 + 原地快转 + Flash 瘦身修复（`ff3725f` 已于 20:01 烧录成功，待实车验证）**：
      - `ee484e9` 实测 `(0,1) → (2,3)`：静止 `V` 确认 `front=1.06、left=0.33、right=0.35 m`、`gz=0.00`。运行全程无复位（`imu` 单调递增 `10546 → 14319`）、`fs=0x00`，证实电源可承载高速。但进入 `(0,3)→(1,3)` 路口时在 `pose=(2.39,2.92,-0.62)` 仍以全速 `0.36 m/s` 斜向过弯，下一拍 `pose=(2.59,2.82,-0.01)` 处 `front=0.18 m、gz=138.70、gpk=149.09` 车头撞击前方墙角；碰撞引入约 0.35 m 里程计偏移，导致后续在右上角折返打转 ~12 s，38–40 s 报 `st=DONE (2.40,1.73)` 时现场确认实际停在 `(2,3)` 与 `(2,2)` 之间，且右侧直道因 `±1.5 rad/s` 转向限幅出现 `-1.45 ↔ -1.97 rad` 摆尾。
      - 修复内容：
        1. `amr_config.h` / `mission.c`：巡航上限调整为 `0.32 m/s`；恢复零碰撞急弯原地转向阈值 `abs_err > 0.55 rad`（`0.22–0.55 rad` 线性减速）；前方减速起始距离由 `0.40 → 0.58 m`，前向避障扇区由 `±0.35 → ±0.42 rad` 覆盖 0.20 m 车宽前角；侧墙 `0.20–0.24 m` 限速 `0.20 m/s`。
        2. `amr_board.h`：`amr_navigation_feedback_step()` 区分工况限幅——前进（`|v| > 0.05`）保持 `±1.0 rad/s` 消除直道摆尾，原地转向（`|v| <= 0.05`）放开至 `±1.6 rad/s` 提速 90°/180° 掉头。
        3. `mission.c`：正在原地转向（`path.count > 0 && |last_cmd.v| < 0.05 && front > 0.25`）时延后 2.5 s 周期重规划，避免转向中途切换前沿原地转圈。
        4. `amr_bt.c`：用轻量 `parse_float()` 替代标准库 `strtof()`，移除 `scanf_fp.o` 等库代码，释放 **2.3 KB** Flash。
      - 检查与烧录结果：核心回归扩展至 **37/37 PASS**（0 警告）；1,200 组仿真到达 **`590/600`（超 30 s 降至 154，碰墙 0）** 与 **`569/600`（超 30 s 198，碰墙 0）**（合计 1,159/1,200、**0/1,200 碰撞**）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=28536、RO=1524、RW=384、ZI=48864`（合计 **30,444 B**，距 32 KB 留出 **2,324 B** 余量，`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`（20:01:42）。
  14. **`ff3725f` 完成 `(0,1) → (2,3) → (0,1)` 零碰撞双向往返验收，并升级直道 `0.42 m/s` + 边走边算不刹车（`5ff5916` 已于 20:12 烧录成功，待实车验证）**：
      - 去程 `(0,1) → (2,3)`：静止 `V` 确认 `front=1.08、left=0.34、right=0.34 m`、`gz=0.00`、`FWD clear=1`。逐条发 `S 1.05 3.15` → `E 2.45 1.75` → `G`。全程最小 `front=0.30 m`、最小 `left=0.23 m`、最小 `right=0.27 m`，用时 **37.9 秒**报 `st=DONE (2.34,1.77,-0.20)`、`gz=0.00`、`fs=0x00`、无复位；现场确认停在 `(2,3)` 格内、零碰撞，但去程每 2.5 s 周期重规划急刹导致行驶一卡一卡。
      - 保留地图回程 `(2,3) → (0,1)`：原地不发 `S`，发 `E 1.05 3.15` → `G`（保留 880 格地图）。全程 `path=44` 零周期停顿，`hz=4235–5827`，行进最小 `front=0.41 m`、`left=0.28 m`、`right=0.24 m`，用时 **28.8 秒**（含起步 180° 掉头 2.5 s，较前版 46 s 提速 17.2 s）报 `st=DONE (1.12,3.16,-3.12)`（距目标 7.1 cm）、`gz=0.00`、`fs=0x00`、无复位；现场确认回到 `(0,1)` 格内、零碰撞、顺滑度明显高于去程，但仍希望继续提速。
      - 本轮提速与顺滑度升级：
        1. `amr_config.h` / `mission.c`：巡航上限提至 `0.42 m/s`；保持 `0.55 rad` 急弯停转（`0.18–0.55 rad` 线性减速），将过早限速的 `front < 0.58 m` 收回调至 `0.48 m`（保留 `±0.42 rad` 宽前向扇区）；前瞻距离由 `0.40 → 0.50 m`（仍受 `min_cm=26` 净空保护）；终点减速改按路径末端距离 `end_dist` 计算，不再被中间航点拖慢。
        2. `amr_board.h`：原地转向角速度上限提至 `±1.8 rad/s`（缩短 90°/180° 掉头），前进稳态仍锁定 `±1.0 rad/s` 防摆尾。
        3. `amr_main.c`：在 10 ms `drive_sample()` 中加入 `0.85 m/s²` 正向加速斜坡（减速/急停瞬时响应），抑制高速起步电流尖峰与打滑；`navigation_service(true)` 在前方空旷直行（`forward_clear() && front > 0.48 m && v > 0.05 && |w| < 0.45`）时不再急刹停机，而是以 `<= 0.26 m/s` 在 100 Hz 陀螺+雷达闭环下边走边算，消除去程一卡一卡的停滞。
      - 检查与烧录结果：核心回归 **37/37 PASS**（0 警告）；1,200 组仿真到达 **`588/600`（超 30 s `161`，碰墙 0）** 与 **`582/600`（超 30 s `161`，碰墙 0）**（合计 **1,170/1,200 创纪录、0/1,200 碰撞**）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=28736、RO=1524、RW=388、ZI=48868`（合计 **30,648 B**，距 32 KB 余量 **2,120 B**，`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`（20:12:35）。
  15. **`5ff5916` 实测抓出直道“一卡一卡”误刹车真凶（`160 ms` 扫圈超时 + 单点雷达噪点），已修复并烧录（`b3f1d44` 已于 20:24 烧录成功，待实车验证）**：
      - `5ff5916` 实测 `(0,1) → (2,3)`：静止 `V` 确认 `front=1.04、left=0.35、right=0.34 m`、`gz=0.00`。运行全程最小 `front=0.32 m`、`left=0.23 m`、`right=0.26 m`、`fs=0x00`、无复位，43.9 s 报 `st=DONE (2.33,1.83,-0.53)`（实际格位待现场确认）。
      - 根因抓包：日志第 44 行直接抓到 `front=0.47, left=0.36, right=0.31, path=6` 却出现 `cmd=0.00, 0.00`，且直道每 1–2 秒 `cmd.v` 骤降到 `0.01~0.14 m/s`（`wd` 仅 `0.13~0.18 m/s`）。原因是 `amr_main.c` 中 `recent_sweep() < 160 ms`（单圈上限 `<= 180 ms`）与 `forward_clear()` 200 ms 窗口/单点 `<= 0.25 m` 触发条件过于敏感，10 Hz 雷达稍有抖动或单点噪点即误触发 `amr_motor_hold()` 并清零 `nav_v_ramp`，叠加 `0.85 m/s²` 软启动把直道均速砍半。
      - 修复内容（[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)）：`recent_sweep` 放宽至 `400 ms`、单圈有效窗放宽至 `350 ms`；`forward_clear()` 采样超时放宽至 `320 ms`（真实障碍保持 `180 ms` 且须连续 2 个点 `<= 0.25 m` 才锁存，屏蔽单点噪点）；软启动斜坡由 `0.85 → 1.60 m/s²`；将 `sk` / `rb` 接通为 `!recent_sweep` 与 `!forward_clear` 实时触发计数便于遥测观测。
      - 检查与烧录结果：核心算法与 1,200 组仿真（1,170/1,200、0 碰撞）未变；37/37 桌面单测 PASS；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=28792、RO=1524、RW=388、ZI=48868`（合计 **30,704 B**，余量 **2,064 B**，`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`（20:24:05）。
  16. **2026-12-08 `b3f1d44` 实测由 `sk=3..10` 锁定全天卡顿终极真凶（`recent_sweep` 无符号整数下溢），已修复并完成 Keil 编译（待烧录与实车验证）**：
      - `b3f1d44` 实测 `(0,1) → (2,3)`：静止 `V` 确认 `front=1.00、left=0.30、right=0.36 m`、`gz=0.00`、`fs=0x00`。逐条发 `S 1.05 3.15` → `E 2.45 1.75` → `G`。全程 `fs=0x00`、无复位、`rb=0`，56 s 抵达 `st=DONE (2.40,1.81,-0.83)`（距目标 7.8 cm，`front=0.26、left=0.41、right=0.25`）。
      - 终极根因实锤：尽管雷达每秒稳定 10 圈、`gaps=0` 且超时放宽到了 400 ms，遥测仍**每秒打印 `sk=2..10`**（甚至到站静止时仍 `sk=4`）。逐行核对 [amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c) 发现：`service_sensors(now)` 在 `imu_step()`（软 I2C 耗时 1~2 ms）之前取 `now`，随后的 `amr_lidar_poll()` 在 `lidar_point()` 内重新取 `HAL_GetTick()` 把 `sweep_completed_at` 设为 `now + 1..2 ms`，再调用 `drive_sample(now)` 时 `(uint32_t)(now - sweep_completed_at)` **下溢为 `4,294,967,295 ms >= 400u`**！只要一圈雷达恰在 `imu_step()` 后的同一拍完成，就会每秒 **3~10 次**无故执行 `amr_motor_hold()`、清零轮速 PI 积分与 `nav_v_ramp`，这正是全天小车一直“一卡一卡、加速起不来”的真正源头。
      - 修复内容（[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)）：`recent_sweep()` 与 `forward_clear()` 改用有符号 `int32_t` 时差比较；`service_sensors()` 在 `amr_lidar_poll()` 之后改为调用 `drive_sample(HAL_GetTick())`。
      - 检查结果：37/37 桌面单测 PASS，1,200 组仿真未变（1,170/1,200、0 碰撞）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=28792、RO=1524、RW=388、ZI=48868`（**30,704 B**，余量 2,064 B，`HASH_MISMATCH=0`）。
  17. **2026-12-08 开局防掉头前沿评分 + 36 束实时激光帧 `L` + 2D/3D 前端蓝牙直连与实时建图接入（`62dac4b` 已于 17:08 烧录成功，待通过前端实车验证）**：
      - 开局防掉头（[ogm.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/ogm.c)）：`b3f1d44` 实测 `(0,1)→(2,3)` 起步时因后方 `(0,0)` 敞口前沿格数多于前方走廊且 `dg` 权重仅 0.8，导致开局原地 180° 掉头绕远。现改为 `eff_count = 8 + min(count, 6)` 且目标距离权重提高至 `1.0 * dg`（削弱格数倍率、优先朝目标方向探索）。
      - 36 束实时激光流（[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)）：在 `lidar_point()` 中同步采集 36 扇区（逆时针每 10° 一束）最近回波，每 280 ms 在 `amr_bt_tx_free() > 160u` 时非阻塞发送 `L <72 hex>\r\n`（0 阻塞主循环，符合 `dashboard/README.md` 协议）。
      - 前端蓝牙直连与实时建图（[app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/app.py)、[bt_rfcomm_bridge.ps1](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/bt_rfcomm_bridge.ps1)、[Start_Dashboard.cmd](file:///f:/小车/ebu6470u-lidar-rover/dashboard/Start_Dashboard.cmd)）：新增 Windows WinRT 蓝牙 RFCOMM 桥接（无 `COM7` 时选择 `BT-RFCOMM` 或直接点 `COM7` 均可自动连小车 MAC `04:26:03:17:05:6E`）；收到每帧 `L <72 hex>` 时在后端按当前位姿做对数几率射线建图并实时推送 `map` 栅格更新，使 2D/3D 沙盘随车行进实时生长迷宫墙体与已探区域。
      - 检查与烧录结果：37/37 单测 PASS；1,200 组仿真到达 `587/600`（`over30=146`）与 `574/600`（`over30=152`，合计超 30 s 由 322 降至 **298**，**0/1,200 碰撞**）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=29096、RO=1540、RW=392、ZI=49152`（**31,028 B**，余量 **1,740 B**，`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`（17:08:50）；`dashboard/server/test_e2e.py` 返回 `E2E_ALL_CHECKS_PASSED`。**尚未执行实车联测。**
  18. **2026-12-08 打包独立 Windows 桌面 App（`dashboard/EBU6470U_Rover_App.exe`）**：
      - 新增 [desktop_app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/desktop_app.py)（内嵌 `uvicorn` 后端 + `pywebview` Edge WebView2 无地址栏原生窗口，自动兜底 Edge/Chrome `--app` 模式，关窗自动发送急停 `X` 并清理蓝牙/后端进程）、自定义雷达图标 [rover_app.ico](file:///f:/小车/ebu6470u-lidar-rover/dashboard/assets/rover_app.ico)、零黑框 Win32 启动器 [desktop_launcher.c](file:///f:/小车/ebu6470u-lidar-rover/dashboard/desktop_launcher.c) → 编译生成 `dashboard/EBU6470U_Rover_App.exe`（67 KB，0 警告），并提供 [Start_Desktop_App.cmd](file:///f:/小车/ebu6470u-lidar-rover/dashboard/Start_Desktop_App.cmd) 与仓库根目录快捷方式。实测启动后原生窗口 `EBU6470U LiDAR Rover Console` 正常显示、内嵌接口 `/api/status` 返回 HTTP 200（`BT-RFCOMM` 已就绪）、`test_e2e.py` 全通过。
  19. **2026-12-08 `62dac4b` 经桌面 App 实车联测结果，以及根治开局掉头、乱转与直转衔接 gap 的新一轮修复（已于 17:35 USB 烧录成功，待实车复测）**：
      - `62dac4b` 通过桌面 App（`ws://127.0.0.1:8766` + 修复后的全双工 `bt_rfcomm_bridge.ps1` `a2406c8`）完成 `(0,1) → (2,3)` 实车联测：全程 **`sk=0`**（卡顿彻底消除）、直道轮速达 **`0.40–0.43 m/s`**、`st=DONE (2.45, 1.76)`（误差 1 cm）、`fs=0x00`、无复位；现场确认**直行已完全平滑、全程无碰撞停在 `(2,3)` 格内**，但仍暴露三个问题：(a) `(0,1)→(0,2)` 畅通时开局仍 180° 掉头进 `(0,0)`；(b) 中段 `(1.14,1.45)↔(1.19,1.54)` 出现每 2.5 s 前沿来回翻面乱转，并在 `front=0.25 m` 时以 `cmd.w=-0.08` 低于死区停滞 4 秒；(c) 直行与转弯之间仍有急停衔接 gap。
      - 本轮合并修复（同步拉取队友 3D 渲染升级 `a02f6a7`）：
        1. **根治开局掉头与前沿距离畸变**（[astar.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/astar.h)、[astar.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/astar.c)、[ogm.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/ogm.c)）：`frontier_path_m()` 改用纯几何步长 `geo_g[]`（不再被 `nav_clearance_penalty` 放大 2~4 倍扭曲直道代价），新增 `amr_plan_maze_path_guided()` 利用 `first_dir[]` 对离开起点所需的初始转向角叠加 `0.35 * turn_rad`（180° 掉头等价 `+1.10 m`，顺车头 `0 m`），并对当前活跃前沿给予 `-0.25 m` 滞回黏性；`ogm.c` 前沿评分改为 `(10 + min(count, 4)) / (0.5 + d + 1.1*dg)`。
        2. **消除每 2.5 s 到处乱转与 4 秒近墙死区停滞**（[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)）：探索期锁定当前清晰且仍有未知格的前沿路径，不再每 2.5 s 盲目重规划翻面，仅在路径受阻、终点进入已知空旷区、前沿末端已被探明、提前到达 `0.40 m` 内或 6 s 兜底时重规划；`front <= 0.25 m` 存在实测开口时强制最小角速度 `>= 0.65 rad/s`（跳过死区）并将 `block_timer` 缩至 `0.8 s`。
        3. **平滑直行↔转弯衔接 gap + `S` 指令自动消零偏**（[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)、[amr_board.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_board.h)、[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)）：实测三向空旷（`front > 0.46 m && left > 0.25 m && right > 0.25 m`）时将连续带速过弯上限放宽至 `0.85 rad`（贴墙或未测得净空仍保持 `0.55 rad` 停转）；前瞻微调至 `0.56 m`（受 `min_cm=26` 净空保护）；低速弯道角速度限幅提至 `1.45 rad/s`、原地快转 `1.9 rad/s`（高速直行维持 `1.0 rad/s`）；`nav_v_ramp` 提至 `2.40 m/s²` 并放宽边走边算窗口；`S x y` 静止时自动校准 `imu.bias_dps` 消除搬车开机零偏。
        4. **前端同步**（[app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/app.py)）：将 `send_command_wait_ack` / `dispatch_mission` 蓝牙命令回显超时从 `2.5 / 3.0 s` 放宽至 `5.0 s`，匹配 9600 波特率叠加 36 束激光流时的回显延迟。
      - 检查与烧录结果：**39/39** 桌面单测 PASS（新增顺车头防掉头与近墙非死区脱困用例）；1,200 组仿真跃升至 **`594/600`（`over30=103`、`avg=17.74 s`、碰撞 0）** 与 **`583/600`（`over30=141`、`avg=20.79 s`、碰撞 0）**（合计 **1,177/1,200 创纪录、平均 19.25 s、0/1,200 碰撞**）；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30100、RO=1572、RW=392、ZI=51032`（**32,064 B**，距 32 KB 余 **704 B**，`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`，`ExitCode=0`（17:35:00）；`dashboard/server/test_e2e.py` 返回 `E2E_ALL_CHECKS_PASSED`。
  20. **2026-12-08 `5d438cc` 实车复测抓出 `hz=1` 无限重规划死锁与 90° 侧入口过罚分，已修复并完成 Keil 编译（待 USB 烧录与实车复测）**：
      - `5d438cc` 通过桌面 App（`dashboard/sessions/20261208_174053_live_fresh.jsonl`）实车复测 `(0,1) → (2,3)`：前 7.9 s 开局**彻底消除掉头**，顺畅直行并通过弯道从 `(0,1)→(0,2)→(0,3)→(1,4)→(2,4)` 达 `0.42–0.49 m/s`；但在 `(4,3)` 处越过通向 `(3,3)→(2,3)` 的 90° 入口继续西行至 `(1.34, 0.67)` 后，尽管四周空旷（`front=0.54、left=0.52、right=0.50 m`），主循环骤降至 `hz=1..2`、`cmd=0.00,0.00` 卡死原地 10 s 直至被拿离触发 `st=FAULT`。
      - 根因实锤：
        1. `path_remaining_clear()` 用 `±2` 格（`10–14.1 cm`）校验 `astar.c` 放宽模式（`RELAXED_CLEAR_CM = 12 cm`）规划出的合法路径，导致新规划路径立刻被判阻塞 → `0.30 s` 冷却短于 STM32 16 MHz 一次重规划耗时（~0.5 s）→ 每拍重复重规划并锁停电机，陷入 `hz=1` 死循环。
        2. `astar.c` 线性转向罚分 `0.35 * turn` 给 90° 路口额外加 `+0.55 m` 成本，且探索重规划周期拉长到 `6 s`，导致经过 `(4,3)` 时错过 90° 北转入 `(3,3)` 入口。
      - 修复内容（[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)、[astar.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/astar.c)）：`path_remaining_clear()` 收紧为仅检查真正堵路的 `±1` 格（`<= 7 cm`，严格小于 `12 cm`）且跳过起点格，阻塞重规划最小冷却提至 `1.20 s`、前沿提前切换冷却 `1.50 s` 且仅对 `path.count >= 5` 生效、探索兜底周期回调至 `3.2 s`；`astar.c` 转向罚分改为后向为主 `(turn > 1.80f) ? 0.85f : (0.12f * turn)`（90° 路口仅 `+0.19 m`，180° 掉头仍保持 `+0.85 m`）。
      - 验证结果：**40/40** 单测 PASS（新增 `relaxed-clearance` 防死锁回归用例）；1,200 组仿真 `589/600`（`avg=18.64 s`）与 `584/600`（`avg=21.92 s`），合计 **1,173/1,200、0/1,200 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30260、RO=1572、RW=392、ZI=51032`（**32,224 B**，余 **544 B**，`HASH_MISMATCH=0`）；前端 `test_e2e.py` 全通过。
  21. **2026-12-08 嫁接 Micromouse 反向 Flood-Fill 目标距离场（1,200 组仿真创纪录 `1,191/1,200`、均值 `18.22 s`、0 碰撞，已通过 Keil 32 KB 编译，待 USB 烧录实车验证）**：
      - 改动（[astar.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/astar.c)）：探索前沿规划前在 `25×25` 导航格上复用现有 `heap[]` 作为队列，从 `target` 运行一次 4 邻域无堆反向 BFS `compute_goal_flood()`（允许穿过未知格，但对任意已建墙体保持 `map->dist > RELAXED_CLEAR_CM` 杜绝单面墙穿透）；`frontier_path_m()` 用 `goal_flood[node] * NAV_RES` 与欧氏 `dg` 的绕行增量 `1.1 * (flood_m - euclid_m)` 替代纯穿墙直线估计，并对被墙彻底封死的死胡同前沿叠加 `+8.0 m` 强罚分（保留兜底避免噪声误报 FAULT）。
      - 离线与编译验证：**41/41** 桌面单测 PASS（[test_core.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/host/tests/test_core.c) 新增隔墙假近前沿绕行用例）；1,200 组未知 5×5 迷宫仿真跃升至 **Seed 1 `597/600`（`99.5%`、`over30=104`、`avg=16.83 s`、`coll=0`）** 与 **Seed 2 `594/600`（`99.0%`、`over30=132`、`avg=19.62 s`、`coll=0`）**，合计 **`1,191/1,200`（`99.25%`）、均值 `18.22 s`、平均重规划降至 `8.2` 次、`0/1,200` 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30660、RO=1640、RW=392、ZI=52280`（合计 **`32,692 / 32,768 B`**，余 `76 B`，`HASH_MISMATCH=0`）；USB/COM3 烧录返回 `Erase Done. / Programming Done. / Verify OK. / Application running`（`FLASH_EXIT=0`，17:58:21）。
      - **`bf76e7d` 桌面 App 实车验收通过（`25.9 s` 未知迷宫去程）**：完整实车录制已归档至 `dashboard/sessions/20261208_175944_live_fresh.jsonl`。从 `(0,1)` 出发零开局掉头，经 `(0,2)→(0,3)→(1,4)→(2,4)→(3,4)→(4,4)→(4,3)→(3,3)→(2,2)→(2,3)`，用时 **`25.9 s`** 自主报 `st=DONE (2.38, 1.88)`、`fs=0x00`、最小 `front=0.39 m`、`left=0.19 m`、`right=0.24 m`、`min hz=1115`、`max iz=9 ms`，全程无碰撞、无复位、无 `hz=1` 死锁。日志抓出两处可继续打磨点：(a) `lid=12.9–16.0 s` 在 `(4,4)` 因重规划重置 `path_idx=0` 回追脚下 14 cm 格中心原地转了一圈（约 3 s）；(b) 过弯期触发重规划时 `navigation_service(true)` 短暂停机/降速造成轻微顿挫。
  22. **2026-12-08 前端与后端升级“去程到站后自动保留地图立即返程”（默认开启）**：
      - 后端（[app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/app.py)）：新增默认开启的 `auto_return_on_done=True` 与 `leg_label`（`outbound` / `return` / `idle`），并修复实车模式下 STM32 `st=DONE` 时 `run=1` 导致前端原 `run==0` 判断未触发到站逻辑的问题。去程到达 `st=DONE` 后等待 `0.5 s` 稳车，自动向小车下发 `E <start_x> <start_y>`（**不发 `S`，完整保留已建地图**）并等 `BT: GOAL` 后发 `G` 启动返程；全程录制为连续往返 JSONL；返程 `st=DONE` 后自动发 `X` 停机并按需自动拉图 `B/D`（Live 与 C-Sim 双模式均支持）。
      - 前端（[ControlSidebar.tsx](file:///f:/小车/ebu6470u-lidar-rover/dashboard/web/src/components/ControlSidebar.tsx)、[roverStore.ts](file:///f:/小车/ebu6470u-lidar-rover/dashboard/web/src/store/roverStore.ts) + 重新编译 `dashboard/web/dist/`）：发射台新增勾选框「去程到站后自动保留地图返程」（默认勾选），主按钮自动显示 **`全新往返 S→E→G→返`**，返程阶段保留地图与轨迹并显示「返程中」徽章；[AGENTS.md](file:///f:/小车/ebu6470u-lidar-rover/AGENTS.md) 已固化该测试规范。
      - 离线验证：`tsc -b && vite build`（0 错误）、`MOCK-ROVER` 全链路实车协议往返测试通过（精确顺序 `S → E(goal) → G → DONE → E(start) → G → DONE → B`）、`test_e2e.py` 通过。**尚未执行实车自动往返联测（需重启桌面 App 加载新版界面与后端）。**
  23. **2026-12-08 4 项规划提速与去顿挫优化（目标将未知去程从 `25.9 s` 压进 `20–22 s`，已通过 43/43 单测、1,200 组仿真、Keil 31.6 KB 编译与 E2E，待 USB 烧录与实车自动往返复测）**：
      - 改动清单（保留 `usable-vA` 作为稳定回滚标签）：
        1. **裁剪场外无效计算**（[ogm.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/ogm.c)）：`frontier_search()` 仅扫描场地 `[13..82]`（扫描量 `-47%`），`amr_map_rebuild_distance()` 两遍倒角收窄到 `[7..88]`（计算量 `-27%`，完整保留外墙 `30 cm` 净空传播）。
        2. **消除 `(4,4)` 原地转圈与内角贴墙**（[astar.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/astar.c)、[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)）：`frontier_path_m()` 升级 3 档转向罚分（`>1.80` 加 `0.85 m`，`1.25–1.80` 加 `0.35 m`，`<1.25` 保持 `0.12*turn`）及更强滞回（`0.55 m / -0.40 m`）；重规划后带 `amr_map_segment_free(pose, path[1])` 安全校验跳过脚下 `path[0]`；前瞻回调 `0.56 → 0.50 m`。
        3. **消除过弯期半秒锁停**（[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)）：过弯中（`|last_cmd.w| > 0.60 && front > 0.25 && active_clear && end_remain >= 0.40`）延后 `periodic_replan`（上限 `4.5 s` 兜底，不阻塞 `replan_now` / 遇障重规划）。
        4. **直道边走边算分级提速 + 释放 1.3 KB Flash**（[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)）：`navigation_service(true)` 前方 `> 0.52 m` 放宽至 `0.34 m/s`（`0.40–0.52 m` 维持 `0.26 m/s`）；将 `bench_course()` 120 行重复代码收归复用 `bench_drive()` + `bench_turn()`，释放约 **1.3 KB** Flash（全部蓝牙指令保持兼容）。
        5. **前端 C-Sim 原子构建**（[app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/app.py)）：`ensure_sim_binary()` 改用临时目标编译 + 原子替换，解决桌面 App 运行中 `sim_stream.exe` 占用导致 E2E 重编失败的问题。
      - 离线与编译验证：**43/43** 单测 PASS（新增 `path[0]` 安全跳过与过弯延后周期重规划用例）；1,200 组未知迷宫仿真 **Seed 1 `593/600`（`over30=101`、`avg=16.48 s`、碰撞 0）**、**Seed 2 `597/600`（`99.5%`、`over30=132`、`avg=19.68 s`、碰撞 0）**，合计 **`1,190/1,200`（99.17%）、`over30=233` 历史最低、均值 `18.08 s` 历史最快、平均重规划 `8.1` 次、`0/1,200` 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=29628、RO=1564、RW=392、ZI=52280`（合计 **`31,584 / 32,768 B`**，余量跃升至 **1,184 B**，`HASH_MISMATCH=0`）；前端 `test_e2e.py` 全通过；USB 烧录通过（18:23:55）。实车首次测试 `c9bc075` 前 6 s 提速显著（`0.42–0.53 m/s`），但 HC-04 蓝牙在墙后持续静默 `54.1 s`，导致前端未收到 `DONE` 未能触发返程。
  24. **2026-12-08 固件原生零延迟自动返程（`TO_EXIT → RETURN → DONE`）+ 蓝牙降负防堵 + 前端断线自动重连（已通过 44/44 单测、1,200 组完整往返仿真、Keil 31.7 KB 编译与前端双 E2E，待 USB 烧录与实车验收）**：
      - **固件原生自动返程**（[mission.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/mission.h)、[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)、[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)）：`S → E → G` 全新任务默认 `auto_return=true`，到达终点后由 STM32 本身 0 延迟切入 `AMR_STATE_RETURN`、完整保留已建地图直接返航，彻底不依赖迷宫远端蓝牙信号；返程回到起点进入 `AMR_STATE_DONE` 时立即 `started=false`（`run=0` 停车并恢复静止陀螺零偏跟踪）；已有运行后手动发 `E` 保留地图续跑仍为单程。
      - **蓝牙防堵 + 自动重连**（[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)、[app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/app.py)）：`L <72 hex>` 发送周期从 `280 ms → 650 ms` 且发送缓冲门限提至 `> 400 B`（蓝牙负载降 57%，防 9600 波特率 HC-04 堵死）；后端识别原生 `st=RETURN` 自动同步返程状态与目标点（避免重复下发 `E→G`），静默 `>= 8 s` 时保留建图与录制状态自动重连 `BT-RFCOMM`，握手超时自动重试 1 次，护栏默认单次超时放宽至 `90 s` 以覆盖完整往返。
      - **验证结果**：**44/44** 单测 PASS（新增原生 `TO_EXIT→RETURN→DONE` 与手动换目标单程回归用例）；1,200 组**完整双向往返**（2,400 程）仿真 **Seed 1 `575/600`（去程均值 `16.01 s`、返程均值 `12.49 s`、碰撞 0）** 与 **Seed 2 `580/600`（去程均值 `19.38 s`、返程均值 `13.30 s`、碰撞 0）**，合计 **`1,155/1,200` 全程往返、0 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=29704、RO=1564、RW=392、ZI=52280`（**`31,660 / 32,768 B`**，余 `1,108 B`，`HASH_MISMATCH=0`）；`test_e2e.py` 与 `MOCK-ROVER` 往返测试全通过；USB/COM3 烧录通过（`FLASH_EXIT=0`，18:38:02）。
      - **`9ac71c4` 首次全自动双向往返实车验收通过**：从 `(0,1)` 出发经桌面 App 触发，即使第 `4.2 s` 蓝牙进墙后断流（日志归档至 `dashboard/sessions/20261208_184025_live_roundtrip.jsonl`），小车仍由 STM32 原生状态机全自主跑完 `(0,1) → (2,3) → (0,1)` 双向往返，重连蓝牙确认稳稳停回 `(0,1)` 格内（`st=DONE run=0`、`pose=(1.19, 3.16, -3.09)`、`front=1.09 / left=0.27 / right=0.36 m`、`gz=0.00`、`fs=0x00`、`sk=0`、`map=843`、零复位）。现场在 `(4,4)` 与 `(4,3)/(4,2)` 处各观察到一次轻微无意义旋转，底层根因已定位为：(1) `amr_map_segment_free()` 从 `i=0`（车体自身位置）起即要求 `dist > 26 cm`，在 60 cm 走廊中稍偏中线 4 cm 即返回 `false`，导致弯道同时失效 `path[0]` 跳过与 0.50 m 前瞻退化为 10 cm 侧向追格；(2) A* 14 cm 网格居中罚分在贴内角重规划时把 `path[0..1]` 拉向侧方；(3) `ogm.c` 对 3 格弯角阴影前沿赋权过高且 `reactive_replan` 未在 `turning` 时延后。
  25. **2026-12-08 单调棘轮净空前瞻 + 切向点积航点推进 + 弯角阴影抑权 + `et/rt` 精确往返计时与蓝牙持续自动重连（1,200 组完整往返仿真跃升至 `1,185/1,200` `98.75%` 零碰撞，已通过 Keil 31.9 KB 编译与双 E2E，待 USB 烧录实车验证）**：
      - **单调棘轮净空包络 + 弯角阴影抑权**（[ogm.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/ogm.c)）：`amr_map_segment_free()` 改为从起点 `d0 > 14 cm` 出发、随沿途净空单调递增锁死至 `27 cm`（`dist > 26`）的棘轮机制，既允许偏中线车体直看前方中线跳过 A* 90° 侧移点，又保持 100% 原版防切角强度；前沿权重改为 `eff_count = 3 + min(count, 8)`（保留 `count >= 3` 兜底，压低 15 cm 墙角阴影 45%，所有 ≥40 cm 真实走廊保持平权 `11`）。
      - **切向点积淘汰 + `reactive_replan` 过弯护栏**（[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)）：`path_target()` 在距车 `< 0.24 m` 且沿 `path[idx]→path[idx+1]` 投影 `> 0.003f` 时直接推进 `path_idx` 杜绝侧向追格；非紧急 `reactive_replan` 在 `turning && active_clear && end_remain >= 0.30f` 时延后至出弯再算。
      - **`et/rt` 精确分段计时 + 蓝牙每 5 s 持续自动重连**（[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)、[app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/app.py)）：`AMR` 遥测行末尾新增 `et=%.1f rt=%.1f`（STM32 内部精确去程/回程秒数，断流后重连到站也能直接读出）；后端记录 `bt_auto_reconnect_port`（仅手动点断开时清零），断流后即使 `serial_connected == False` 仍每 `5 s` 持续自动重连直到恢复。
      - **离线与编译验证**：**46/46** 单测 PASS（新增单调棘轮净空与过弯延后 `reactive_replan` 用例）；1,200 组**完整双向往返**（2,400 程）仿真跃升至 **Seed 1 `594/600`（`99.0%`、去程 `16.15 s`、返程 `12.43 s`、碰撞 0）** 与 **Seed 2 `591/600`（`98.5%`、去程 `19.60 s`、返程 `12.93 s`、碰撞 0）**，合计 **`1,185/1,200`（`98.75%`，较上版 +30 组完整往返）、0/2,400 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=29936、RO=1580、RW=392、ZI=52280`（**`31,908 / 32,768 B`**，余 `860 B`，`HASH_MISMATCH=0`）；`test_e2e.py` 与 `MOCK-ROVER` 往返测试全通过；USB/COM3 烧录通过（`FLASH_EXIT=0`，18:59:06）。
  26. **2026-12-08 前端全界面新增“去程秒数 / 回程秒数 / 往返总计”实时与结算显示，完成 `81d6889 + 148b7a4` 实车往返验收并标记为可用版本 B（`usable-vB`）**：
      - 同步修改 [sim_stream.c](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sim_bridge/sim_stream.c)、[roverStore.ts](file:///f:/小车/ebu6470u-lidar-rover/dashboard/web/src/store/roverStore.ts)、[ControlSidebar.tsx](file:///f:/小车/ebu6470u-lidar-rover/dashboard/web/src/components/ControlSidebar.tsx)、[StageHudOverlay.tsx](file:///f:/小车/ebu6470u-lidar-rover/dashboard/web/src/components/StageHudOverlay.tsx) 并重编 `dashboard/web/dist/`：顶部 HUD 状态条、右侧发射台 3 栏计时卡、以及到站 `DONE` 结算卡均直接实时展示 STM32 精准回传的 `et`（去程秒数）、`rt`（回程秒数）与往返总计（实时模式、C-Sim 与回放模式三端一致）。`tsc -b && vite build` 与 `test_e2e.py` 全通过。
      - **实车全自动往返验收通过并封板 `usable-vB`**（实车录制归档至 [20261208_191337_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_191337_live_roundtrip.jsonl)）：固件 `81d6889` 经桌面 App 完整自主跑完 `(0,1) → (2,3) → (0,1)`，STM32 回报去程 `et=26.06 s`，随后 0 延迟保留地图自主返程并稳稳停回 `(0,1)` 格内（`st=DONE run=0`、`pose=(1.20, 3.16, -3.09)`、`front=1.18 / left=0.30 / right=0.31 m`、`map=1138`、`fs=0x00`、零碰撞、零复位，全程约 `49.4 s` / 返程约 `23.3 s`；注：长跑后 `amr_vcp_printf` 的 `char line[320]` 缓冲区会在 `AMR` 行尾 `et=26.06` 后截断 `rt=`，留待后续版本顺手扩至 `384` 字节即可让 STM32 同步输出精确 `rt`）。
  27. **2026-12-08 根治 `(0,4)` 轻微过冲回头 + `(4,4)` 弯角残留转圈 + `rt=` 行尾截断，实车 `22.55 s` 去程 + `22.43 s` 返程验收通过并封板可用版本 C（`usable-vC`）**：
      - **根治 `(0,4)` 路口过冲**：
        1. [astar.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/astar.c)：移除 `turn > 1.25f` 误伤 90° 路口（`1.57 rad`）的 `+0.35 m` 阶跃罚分，仅对真正后向/掉头（`> 1.85 rad`）加 `+0.85 m`，并将原前沿滞回从 `0.55 m / -0.40 m` 收敛至 `0.50 m / -0.25 m`，避免直行死胡同压过新露出的 90° 朝目标路口。
        2. [mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)：直行期探测到侧向新开口（`left > 0.55 m || right > 0.55 m`）且 `replan_timer >= 1.20 s` 时立刻触发重规划，不再等到 `3.2 s` 已经驶过 `(0,3)` 才换路。
        3. [amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)：`navigation_service(true)` 仅在两侧有墙的直道（`front > 0.50 m && left/right ∈ (0.24, 0.55) m && |w| < 0.35`）以 `0.24–0.30 m/s` 边走边算；遇到侧向路口、贴近内墙或入弯时稳停重规划，彻底消除 0.55 s 盲滚过路口及盲滚入内角。
      - **根治 `(4,4)` 弯角残留转圈**：
        1. [ogm.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/ogm.c)：单调棘轮净空起点底线由 `d0 > 14 cm` 放宽至 `d0 > 11 cm`（匹配 A* `RELAXED_CLEAR_CM = 12 cm`，上升后仍锁死 `27 cm` 防切角）。
        2. [mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)：重规划若身处 `path[0]` 格内（`< 0.16 m`）无条件跳过 `path[0]`；切向点积淘汰半径扩至 `0.28 m`；前瞻改为向前扫描至多 `+4` 步（`<= 0.54 m`）取最远棘轮安全点（不再被单个偏移中线的 `path[1]` 提前截断）；入弯防重规划阈值由 `|w| > 0.60` 放宽至 `|w| > 0.35`。
      - **修复 `rt=` 截断**（[amr_board.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_board.c)）：`amr_vcp_printf()` 缓冲区由 `char line[320]` 扩至 `char line[384]`，保证长跑后完整输出 `et=%.1f rt=%.1f`。
      - **离线、烧录与实车验收结果**：**48/48** 桌面单测 PASS（[test_core.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/host/tests/test_core.c) 新增侧向开口即时重规划与 90° 朝目标路口胜出死胡同 2 项回归）；1,200 组**完整双向往返**（2,400 程）仿真创历史新高——**Seed 1 `596/600`（`99.33%`、去程 `16.18 s`、返程 `12.47 s`、碰撞 0）**、**Seed 2 `593/600`（`98.83%`、去程 `19.65 s`、返程 `13.10 s`、碰撞 0）**，合计 **`1,189/1,200`（`99.08%`）、0/2,400 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30016、RO=1580、RW=392、ZI=52280`（**`31,988 / 32,768 B`**，余 `780 B`，`HASH_MISMATCH=0`）；`dashboard/server/test_e2e.py` 返回 `E2E_ALL_CHECKS_PASSED`；ST-LINK USB 烧录通过（`FLASH_EXIT=0`，20:48:41）。**实车全自动往返验收通过并封板 `usable-vC`**（完整录制归档至 [20261208_205029_live_roundtrip.jsonl](file:///f:/小车/ebu6470u-lidar-rover/dashboard/sessions/20261208_205029_live_roundtrip.jsonl)，46 帧蓝牙零断流）：未知迷宫去程 `(0,1) → (2,3)` 实测 **`et = 22.55 s`**（`(0,3)` 零过冲 `max_x_row0 = 2.51 m`，`(4,4)` 顺滑单弧过弯零转圈），保留地图自主返程 **`rt = 22.43 s`**（`path=46` 零重规划），往返总计 **`44.98 s`**，停回 `(0,1)` `st=DONE run=0`、`pose=(1.20, 3.16, -3.11)`、全程最小净空 `front=0.30 / left=0.22 / right=0.19 m`、`map=1046`、`fs=0x00`、零碰撞、零复位。
  28. **2026-12-08 全链路支持自定义起点朝向 `S x y [deg]`（东 0° / 北 90° / 西 180° / 南 -90°），定位 `(4,4)→(0,0)` 在 `(4,1)` 停机原因（已完成 Keil 编译与 E2E，待 USB 烧录验证非 0° 起点）**：
      - `(4,4)→(0,0)` 日志（`dashboard/sessions/20261208_210841_live_roundtrip.jsonl`）证实开局 `L02` 为 `F=2.46 m / L=2.52 m / B=0.34 m / R=0.31 m`，说明物理车头朝正北（`+90°`）而非正东（`0°`），导致地图整体顺时针错位 90°、行至 `(4,1)` 时真实右侧通道被映射到场地外 `x > 3.50 m` 无可行前沿触发 `st=FAULT fs=0x08`。
      - **全链路支持起点朝向**：固件 [amr_bt.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_bt.h) / [amr_bt.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_bt.c) / [amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c) 兼容扩展 `S x y [deg]`（省略第 3 参数默认 `0°` 保持旧协议兼容；非零时以 `theta_ref = amr_wrap_pi(imu_theta - rad)` 对齐初始航向并回显 `BT: START x,y,deg`）；后端 [app.py](file:///f:/小车/ebu6470u-lidar-rover/dashboard/server/app.py)（同步透传 C-Sim `START x y deg`）与前端 [ControlSidebar.tsx](file:///f:/小车/ebu6470u-lidar-rover/dashboard/web/src/components/ControlSidebar.tsx) / [roverStore.ts](file:///f:/小车/ebu6470u-lidar-rover/dashboard/web/src/store/roverStore.ts) 新增 `东 → 0° / 北 ↑ 90° / 西 ← 180° / 南 ↓ -90°` 四向一键切换。Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30160、RO=1580、RW=396、ZI=52276`（**`32,136 / 32,768 B`**，余 `632 B`，`HASH_MISMATCH=0`）；前端 `tsc -b && vite build` 与 `test_e2e.py` 全通过；USB 烧录通过（21:18:48）。随后前端全面切换为标准直角坐标系 `(0,0)` 左下、`+X` 东、`+Y` 北（`cbbae90`）。
  29. **2026-12-08 修复长路线（9–10 m）累积里程漂移导致进格后擦边未触发到站，实车连续 3 趟复杂往返 100% 通过并封板可用版本 D（`usable-vD`）**：
      - 实车日志定位（`dashboard/sessions/20261208_213838_live_roundtrip.jsonl`）：`(4,4)` 朝南（`S 3.15 3.15 -90` 一次成功）穿越全图南侧小迷宫零碰撞抵达 `(0,0)`（`t=31.3 s`），但近 10 m 航程累计约 `14 cm` 里程漂移使估计位姿为 `(0.42, 0.49)`、距 `(0.35, 0.35)` 为 **`0.1565 m`**（仅比 `0.150 m` 到站半径多 **6.5 mm**！），同时实体西南外墙（`front=0.24 m / left=0.23 m`）阻挡小车继续靠近且使地图中 `(0.35, 0.35)` 落入墙体膨胀区，小车转而北出 `(0,1)` 重新探索。
      - 修复内容（[amr_config.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_config.h)、[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)）：`AMR_GOAL_TOL_M` 由 `0.150 → 0.220 m`（严格落在 0.70 m 目标格内部、距邻格界尚余 13 cm）；并新增“漂移致目标格心落入墙体膨胀区（`dist <= 16 cm || dist == 255`）时，`< 0.28 m` 亦判定到站”（隔墙邻格最近距离 `>= 0.45 m`，数学上杜绝隔墙误判）。
      - 验证与实车验收结果：**49/49** 桌面单测 PASS（[test_core.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/host/tests/test_core.c) 新增墙体遮挡格心漂移到站用例）；1,200 组**完整双向往返**（2,400 程）仿真刷新纪录——**Seed 1 `597/600`（`99.50%`、`16.18 / 12.13 s`、碰撞 0）**、**Seed 2 `597/600`（`99.50%`、`19.53 / 12.77 s`、碰撞 0）**，合计 **`1,194/1,200`（`99.50%`）、0/2,400 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30264、RO=1580、RW=396、ZI=52276`（**`32,240 / 32,768 B`**，余 `528 B`，`HASH_MISMATCH=0`）；`test_e2e.py` 全通过；ST-LINK USB 烧录通过（`FLASH_EXIT=0`，21:48:23）。**实车连续 3 趟全自动复杂往返 100% 一次通过并封板 `usable-vD`**（零碰撞、零复位、零断流、`fs=0x00`，3 份完整录制均已归档）：`(4,4)→(0,0)→(4,4)` **`16.99 + 14.65 = 31.64 s`**、`(4,3)→(0,0)→(4,3)` **`27.65 + 12.81 = 40.46 s`**、`(4,4)→(0,0)→(4,4)`（南侧最长小迷宫去程 + 全局最短路返程）**`30.96 + 14.30 = 45.26 s`**。
  30. **2026-12-08 面向长迷宫去程的 4–5 s 安全提速包，实车连续 3 趟高难对角/横穿往返 100% 通过并封板可用版本 E（`usable-vE`）**：
      - 改动清单（保留 `usable-vD` 作为回滚基线）：
        1. [amr_config.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_config.h)：直道巡航上限 `AMR_V_MAX` 由 `0.42 → 0.50 m/s`（外轮峰值 `0.592 < 0.60 m/s` 不饱和）。
        2. [amr_board.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_board.h)：转向角速度分级限幅调至 `v > 0.36: 1.0 rad/s`（保持高速直道零摆尾）、`0.05 < v <= 0.36: 1.65 rad/s`（提速带速过弯）、`v <= 0.05: 2.20 rad/s`（提速原地 90°/180° 掉头，仍远低于陀螺 ±250 °/s 量程）。
        3. [mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)：起步建图预热由 `10u → 5u`（省 `0.5 s`）；空旷大弯 `open_curve` 放宽 `stop_err 0.85→0.95 rad` / `min_frac 0.26→0.36`（贴墙急弯保持 `0.55 rad` 原地转不变）；前向线性减速起始距离同步提前至 `0.54 m` 匹配 `0.50 m/s`；转向增益提至 `2.6f`（限幅 `±2.2`）；侧墙 `0.20–0.24 m` 限速 `0.24→0.28 m/s`（`< 0.20 m` 维持 `0.14 m/s`）。
        4. [amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c)：加速斜坡 `2.40→3.00 m/s²`；闭墙直道边走边算上限提至 `0.36 / 0.28 m/s`（路口/贴墙/入弯仍稳停）。
      - 离线、烧录与实车验收结果：**49/49** 桌面单测 PASS；1,200 组**完整双向往返**（2,400 程）仿真刷新历史最高——**Seed 1 `597/600`（`99.50%`、去程 `13.70 s` / 返程 `10.51 s`、`over30=59`、碰撞 0）**、**Seed 2 `598/600`（`99.67%`、去程 `16.54 s` / 返程 `10.99 s`、`over30=99`、碰撞 0）**，合计 **`1,195/1,200`（`99.58%`）、平均提速 `15.3%`（超 30 s 组数由 `239 → 158` 骤降 34%）、`0/2,400` 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30264、RO=1580、RW=396、ZI=52276`（**`32,240 / 32,768 B`**，0 字节增量，`HASH_MISMATCH=0`）；`test_e2e.py` 全通过；ST-LINK USB 烧录通过（`FLASH_EXIT=0`，22:08:45）。**实车连续 3 趟高难全自动往返 100% 一次通过并封板 `usable-vE`**（零碰撞、零复位、零断流、`fs=0x00`，3 份完整录制均已归档）：`(4,4)→(0,0)→(4,4)` **`25.25 + 16.29 = 41.54 s`**（去程较版本 D 快 `5.71 s`）、`(0,4)→(4,0)→(0,4)` **`12.76 + 13.34 = 26.10 s`**、`(0,2)→(4,2)→(0,2)` **`11.79 + 12.80 = 24.59 s`**。
  31. **2026-12-08 加权目标前沿（Weighted A\* `0.45*geo_g + 1.35*flood`）+ 死胡同 `1.0 s` 即时止损 + `0.54 m/s`（`760` 占空比）再提速（1,200 组往返仿真 `1,195/1,200` `99.58%`、均速再降 `13.14/10.08 s`、0/2,400 碰撞，已完成 Keil 编译与 E2E，待 USB 烧录实车验证）**：
      - 改动清单（保留 `usable-vE` 作为回滚基线）：
        1. [astar.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/astar.c) & [ogm.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/ogm.c)：前沿评分改用 `0.45*geo_g + 1.35*max(flood_m, dg)`，消除长直走廊因雷达看得远（`geo_g` 大）反被近旁短死胡同抢跑的探索悖论。
        2. [mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c)：当前活跃前沿已被完全探明闭合（`!endpoint_has_unknown`）时，将掉头止损重规划冷却由 `1.50 → 1.00 s`，少往死胡同深处多走半格。
        3. [amr_config.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_config.h) & [amr_board.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_board.h)：`AMR_V_MAX` 提至 `0.54 m/s`、`AMR_MAX_WHEEL_MPS = 0.66 m/s`、`AMR_MAX_DUTY_PERMILLE = 760`（相对安全余量仍充足）。
      - 离线与编译验证：**49/49** 单测 PASS；1,200 组完整双向往返仿真 **Seed 1 `599/600`（`99.83%`、`13.14 / 10.08 s`、`over30=50`、碰撞 0）**、**Seed 2 `596/600`（`99.33%`、`15.43 / 10.38 s`、`over30=88`、碰撞 0）**，合计 **`1,195/1,200`（`99.58%`）、`over30` 再降至 `138`、`0/2,400` 碰撞**；`(4,4)→(0,0)` 朝南实景仿真：含 `(3,2)` 死胡同探查去程 **`18.15 s`**、无死胡同已知返程 **`11.30 s`**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30284、RO=1580、RW=396、ZI=52276`（**`32,260 / 32,768 B`**，余 `508 B`，`HASH_MISMATCH=0`）；`test_e2e.py` 全通过。**尚未 USB 烧录与实车验证。**
  32. **2026-12-08 0.60 m/s 零碰撞极限冲刺包（`3.10 rad/s` 原地极速掉头 + `2.05 rad/s` 弯道切线 + `0.75 s` 死胡同即时止损，1,200 组往返仿真创纪录 `1,196/1,200` `99.67%`、0/2,400 碰撞，已完成 Keil 编译与 E2E，待 USB 烧录实车验证）**：
      - 对比实验：`0.66 m/s` 出现 `2/2,400` 碰撞，收敛回零碰撞甜点 **`0.60 m/s`**（[amr_config.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_config.h)、[amr_board.h](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Inc/amr_board.h)）：`AMR_V_MAX = 0.60 m/s`、`AMR_MAX_WHEEL_MPS = 0.74 m/s`、`AMR_MAX_DUTY_PERMILLE = 840`；分级角速度限幅 `v > 0.48: 1.0 rad/s`、`0.05 < v <= 0.48: 2.05 rad/s`、`v <= 0.05: 3.10 rad/s`（`178 °/s`，仍留足陀螺 ±250 °/s 余量）；[mission.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/mission.c) 同步解开 `heading_error > 1.10` 原地掉头上限至 `±3.1 rad/s`、空旷大弯 `open_curve`（`stop_err=1.00 / min_frac=0.48`、前向减速起始 `0.60 m`）、起步预热 `4u`、死胡同闭合重规划冷却 `0.75 s`；[amr_main.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/firmware/App/Src/amr_main.c) 加速斜坡 `3.60 m/s²`、闭墙直道边走边算 `0.44 / 0.34 m/s`。
      - 离线与编译验证：**49/49** 桌面单测 PASS（[test_core.c](file:///f:/小车/ebu6470u-lidar-rover/final-amr/host/tests/test_core.c) 校准总偏航抵消量断言以适配高速 `AMR_V_MAX`）；1,200 组**完整双向往返**（2,400 程）仿真刷新历史最高——**Seed 1 `598/600`（`99.67%`、去程 `12.17 s` / 返程 `9.11 s`、`over30=25`、碰撞 0）**、**Seed 2 `598/600`（`99.67%`、去程 `14.21 s` / 返程 `9.42 s`、`over30=67`、碰撞 0）**，合计 **`1,196/1,200`（`99.67%`）、`over30` 压至 `92`、`0/2,400` 碰撞**；Keil ARMCC 5.06 编译 0 错误 0 警告，`Code=30280、RO=1580、RW=396、ZI=52276`（**`32,256 / 32,768 B`**，余 `512 B`，`HASH_MISMATCH=0`）；`test_e2e.py` 全通过。**尚未 USB 烧录与实车验证（需重点关注 `840` 占空比下实车电池稳压与轮胎抓地表现，`usable-vE` 完整保留作稳定回滚基线）。**
- 最近实车运行期间未观察到新复位，历史负载复位的电源原因仍待电压实测。
- 最新桌面核心回归通过。两张随机迷宫各 600 组有向起终点，分别到达 593、574 组，分别有 1、2 组出现中心离墙小于 0.10 m。仿真没有复现真实硬件调度和陀螺时序，任意两点双向可达仍未验收。
- Keil ARMCC 5.06 编译为 0 错误、0 警告。Code=30732、RO=1672、RW=364、ZI=50020。当前链接器受 32 KB 镜像限制，启动提示已精简。
- 原样交接附件为根目录 `EBU6470U_交接_2026-12-07.txt`，记录的是本节更新前的状态。后续同步约定见 `AGENTS.md`。

下文保留前序联调记录。

> 本文是给**下一个接手的人/模型**看的唯一权威文件。先读第 0、8、9 节，再决定动手。
> 上一版 `STATUS.md`（2026-12-06）里有两处已被实测推翻，已在文首标注，其余内容仍然有效。

---

## 0. 一句话现状

**直线、转弯、连续动作、雷达测距与建图、蓝牙链路全部实测通过**；自主导航 `G`（A\* + frontier 探索）**能起步、能规划、能沿 +x 直行 0.7 m，但被一次硬件复位打断，尚未完整跑完 5×5 迷宫**。当前唯一的硬阻塞是**电机负载下的复位（`RST pin`）**，其次是**陀螺开机瞬态导致的约 49° 初始航向偏置**。

---

## 1. 系统构成与接线

| 项 | 内容 |
| --- | --- |
| 主控 | NUCLEO-F446RE（STM32F446RE） |
| 执行 | 双直流减速电机，TIM3/PA5 左、TIM4/PB7 右（PWM + 方向脚） |
| 反馈 | TIM2 左编码器、TIM8 右编码器；MPU-6050（软 I2C，0x68） |
| 感知 | RPLIDAR A1（USART1，460800） |
| 人机 | SSD1306 OLED（I2C1 0x3C）、电位器 ADC 调速、板载按键 |
| 链路 | USART3 9600 ↔ HC-04 蓝牙；USB VCP 115200（COM6） |
| 代码目录 | `final-amr/`（新增），`block1~block5` 只读未改 |

接线引脚表以 `block4-rtos-navigation/wiring.md` 为准，本文不复制，避免与源文件不一致。

**已确认的硬件事实（今天实测）**

- 脱机运行必须把 **JP5 插在 E5V 侧**。插 U5V 侧时只有插 USB 才有电。
- 超声波/结构上：小车宽 20 cm，迷宫格 70 cm，墙高 30 cm，墙厚 10 cm（用建图反推：中缝净宽 60 cm + 墙厚 10 cm = 柱距 70 cm）。
- 右编码器标定值今天从 `6206` 改成 **`6880`**（`amr_board.h`），这是让 1 m 直行从偏 9 cm 收敛到 0.5~1 cm 的关键一步。
- 烧录纪律：旧记录说“电池与 USB 同时供电会导致烧录失败（`Erase Done.` 后报 `No ST-LINK detected`）”。今天 6 次烧录均在 USB 在位下成功，但**当时电池开关状态没有记录**，所以这条纪律**暂按旧记录保留**：烧录前把小车的电源开关关掉更稳妥，且不会影响 ST-LINK 识别。

---

## 2. 代码结构与关键参数

### 2.1 主要文件

```
final-amr/firmware/App/
  Src/amr_main.c      主循环、IMU 采样、台架动作、指令分发、导图   ← 今天的改动主要在这
  Src/mission.c       位姿预测/ICP/建图/规划/纯跟踪控制
  Src/astar.c         14 cm 导航栅格上的 A*（NAV_W=26, NAV_RES=0.14）
  Src/dwa.c           未被调用（控制实际走 pure pursuit）
  Src/ogm.c           5 cm 占据栅格 + 倒角距离场
  Src/amr_bt.c        蓝牙行协议解析 + 异步发送环
  Src/amr_i2c.c       软 I2C（bus_delay=2）
  Src/amr_board.c     电机/编码器/VCP
  Inc/amr_board.h     电机与编码器符号、每米计数、台架参数
  Inc/amr_config.h    地图尺寸/原点、限速、规划周期
```

### 2.2 当前生效的关键参数

| 参数 | 值 | 说明 |
| --- | --- | --- |
| `AMR_MAP_W/H` | **96 × 96** | 今天从 72 改上来（4.8 m） |
| `AMR_MAP_RES` | 0.05 | 5 cm |
| `AMR_MAP_OX/OY` | **-0.65** | 今天从 -0.05 改 |
| `AMR_LEFT_COUNTS_PER_M` | 6186 | 历史值 |
| `AMR_RIGHT_COUNTS_PER_M` | **6880** | 今天改（原 6206） |
| `AMR_WHEEL_BASE_M` | 0.160 | 从未实测，仅影响位置积分中点航向 |
| 台架速度 | `AMR_BENCH_SPEED_MPS 0.25` | 直行定速 |
| 航向环 | `HEADING_GAIN 1.8` + `HEADING_I 1.0`，`TRIM_RATE -0.6` | 今天加的 I 项 |
| 转弯 | 半径 0.25、速度 0.18、`RATE_GAIN 6.0`、容差 0.0175 rad | 角速度闭环 |
| 规划 | `AMR_REPLAN_PERIOD 2.50 s`，导航格 14 cm | |
| 建图 | 10 Hz，空闲分支整帧、运行分支增量 12 点/拍 | |

---

## 3. 串口 / 蓝牙指令集（现状）

> VCP（COM6, 115200）与蓝牙共用同一套解析。**多条命令必须逐条发**：用 `|` 连发时，第二、三条会被丢掉（今天实测 `S|E|G` 只有 `S` 生效）。

| 命令 | 作用 | 回显 |
| --- | --- | --- |
| `G` / `X` / `R` | 启动导航 / 停车 / 复位 | `BT: GO` / `BT: STOP` |
| `S x y` | 设起点，**会 memset 地图**，同时 `theta_ref = imu_theta`、`odom.theta = 0` | `BT: START x,y` |
| `E x y` | 设终点 | `BT: GOAL x,y` |
| `F <米>` | 台架定距直行（走 mission 符号链） | `BENCH fwd= t= L= R= th= wi= od=` |
| `T <角度>` | 起弧转弯（正=左，负=右） | `TURN cmd= got= t= wt= od=` |
| `A <米> <角度>` | 直行 + 转弯（连续，中间不停） | `COURSE m= deg= got= t= t2= wt= pose=` |
| `AL <米>` / `AR <米>` | 直行 + 左/右 90° | 同上 |
| `QF/QL/QR <值>` | 动作入队（F/左/右），`QX` 清空，`QG` 依次执行 | `BT: Qn ...` |
| `V` | 雷达探针（静止，跑 0.4 s 取一帧） | `VIEW ...` + `VIEW2 <12 扇区>` |
| `B` | 蓝牙导图（10 cm，只画墙，48×48，带背压） | `MB 48 x= y= th= res=` + 48 行 |
| `D` | USB 导图（5 cm，全图，**不透传蓝牙**） | 行 + `MB` 头 |
| `M` | VCP 行镜像到蓝牙 开关 | |
| `C` / `K` | 四象限标定 / 旋钮读数 | |
| `P <l> <r>` | 原始占空比 1.2 s（**不乘电机符号**，两轮同号 = 同向，**不能用来判断转向**） | |
| `?` | ping + 一整行遥测 | `OK` + `AMR ...` |

---

## 4. 遥测字段速查（`AMR ...` 行）

```
st= 状态机  run= 是否在跑  pose=x,y,th(rad)  icp= ICP 是否生效  map= 占据格数
path= 路径格数  np= 无路计时  diag= 规划诊断  front/left/right= 三扇区最近距离(m)
glo= 终点格 log-odds  gd= 剩余路径长度(cm)  scan= 累计扫描点  cmd= 当前速度/角速度指令
imu=samples/errors  gz= 当前角速度(dps)  gpk= 本秒内角速度峰值  bad= 坏帧计数
lid=bytes/scans/bad  gaps=  lidar 重连次数  rty=  flt=  fs=故障位(0x01 ESTOP,0x02 IMU,0x04 LIDAR,0x08 MISSION,0x10 KNOB)
knob=raw/permille  es=急停锁存  e1=外部急停  hz= 每秒循环数  oz= OLED 耗时(ms)
iz= 空闲分支整帧建图耗时(ms)  sk= 看门狗喂狗  mp= 建图耗时  rb= 距离场耗时
wd=l,r 轮位移  rst= 复位原因
```

**两个容易误读的点**

1. `hz`/`iz` 在**空闲分支**会被“整帧扫描一次性积分”拖到 20 Hz / 90 ms，这是空闲路径的固有开销，**不代表运行时性能**。运行时走增量 12 点，实测 `hz=63~65 / iz=23 / oz=9`。
2. `pose=` 打印的是 `mission.pose`，**它只在 `started` 时更新**；`MB` 头打印的是 `odom_pose`。空闲时两者会不一致（今天实测 `pose=0.35,1.05,0.00` 而 `MB th=-48.61`），**不要据此判断 IMU 坏了**。

---

## 5. 今天（12-07）完成并验收的内容

### 5.1 台架运动（全部实测通过）

| 项目 | 结果 |
| --- | --- |
| 直线 1 m | 偏差 **0.5~1 cm**（多轮重复）；提速到 0.35 m/s 版本左偏 7 cm，已放弃提速 |
| 左转 90° | `T 90 → got=89.09`，`AL 1.0 → got=89.13` |
| 右转 90° | `T -90 → got=-89.05`，`AR 1.0 → got=-89.00` |
| 左右一致性 | 同样 90° 左右仅差 **16 ms** |
| 连续动作 | `AL`（直行→左转）中间不停车，实测通过；队列 `QF/QL/QR/QG` 可用 |
| 转弯形态 | 圆弧（半径 0.25 m），不追求直角，用户验收“效果我现在确实很满意” |

### 5.2 雷达与建图（实测通过）

- 正前方 30 cm 放板：`front=0.34`（器件零点偏差 4 cm，**距离维度无需标定**）。
- 左侧 30 cm 放板：`near=0.27@77.25`，`left=0.27 right=1.56`（角度符号修正后左右正确）。
- `VIEW2` 12 扇区除真实遮挡外全部 ≥0.9 m，**线缆没有产生反射**（但注意：真遮挡屏蔽只做了 `<0.10 m` 丢弃，没做自遮挡区）。
- 建图比例验收：两条竖墙落在第 7~8 格和第 15~16 格，中缝 6 格 = 60 cm，墙厚 2 格 = 10 cm ⇒ **柱距正好 70 cm**；外墙平直 ⇒ 栅格比例、雷达角度、原点全部正确。

### 5.3 自主导航 `G`（部分打通）

今天唯一一次有效运行（起点已改为正确坐标后）：

```
BT: GO
cmd=(0.50,-0.01) → pose 0.56,0.35  path=14
cmd=(0.50,-0.12) → pose 0.91,0.36
cmd=(0.50,-0.31) → pose 1.06,0.37
RST pin                  ← 2 s 后硬件复位，跑车中断
```

**结论：A\* 出了 14 格路径、控制器给出了合理的前进+微转角速度、车沿 +x 走了 0.7 m。** 链路是通的，缺的是一次不被打断的完整跑。

---

## 6. 今天定位并修复的 7 个缺陷（都是实测证据，不是猜的）

| # | 现象 | 根因 | 修复 |
| --- | --- | --- | --- |
| 1 | 左侧的板子被算成右侧 | 雷达**顺时针为正**，而栈内约定逆时针为正 | `take_scan()` 角度取反；`mission.c` 左右扇区窗口 `±1.50 → ±1.75 rad`（90° 的墙原来落在窗外） |
| 2 | 台架动作期间地图全空 | `bench_drive/turn/course` 是阻塞循环，`control_step` 不跑，不建图也不累积位姿 | 新增 `map_tick()` 在这三个循环里调用；`bench_course` 补 `odom.x/y` 步进；`bench_turn` 改每拍累加 `odom.theta` |
| 3 | 前进一卡一卡 | `amr_map_integrate_scan` 一次吃 220 点、每点最多 80 格射线，耗时 30~40 ms，卡死 10 ms 控制环 | 改**增量消费**：每拍只处理 12 点，一帧摊到约 190 ms；`amr_bt_tx_free()` 做发送背压。用户验收“很顺滑了，我很满意” |
| 4 | 车原地满速自转十几秒 | IMU 坏帧门限**单位搞错两次**（`rate` 单位是 °/s，却按 rad/s 填了 2.0 和 5.0），把正常运动当坏帧丢掉 → 航向冻结 → DWA 拿到冻结角度 | 门限改成 `±286 °/s`（=5 rad/s，覆盖 DWA 上限 2.4 rad/s），并加 **3 点中值滤波**；再加“IMU 故障则停车”兜底 |
| 5 | 主循环被 I2C 拖慢 | `bus_delay` 从 2 加到 10 想治坏帧，结果 `hz 65→11`、`iz 22→96`（10 Hz 采样，2.4 rad/s 下一拍转 14°，不可用）；加到 3 也只有 20 Hz | **回到 2**，坏帧交给中值滤波。实测 `hz=63~65 / iz=23` |
| 6 | 一按 `G` 就原地转圈不收敛 | 起点被设成 `(3.15,0.35)`，而栅格只有 3.55 m → 车跑 0.4 m 就出界；`amr_map_xy_dist()` 对越界返回 `OCC_CM`(0)，等于**四面全是墙** → 规划器无解 → 掉进“无条件原地转最大值”兜底，`cmd` 锁死在 `(0,-2.20)` | 栅格改 **96×96 / 原点 -0.65**（4.8 m）；起点改为 `(0.35,0.35)`，让 3.5 m 迷宫朝 +x/+y 展开 |
| 7 | 跑 2 s 后整车复位，复位后陀螺乱跳、地图斜纹 | 复位源 `pin`（NRST，不是看门狗）；复位打断 I2C 事务把 SDA 拉住 → `gz` 静置就报 -27/-22/+10 °/s、`hz 27`、`iz 65`；同时复位后 `theta_ref=0` 而 `imu.degrees` 已带开机瞬态偏置 → 地图整体旋转约 49°（斜纹） | **未修复**，见第 7 节 |

---

## 7. 现在卡在哪（按优先级）

### 7.1 【硬阻塞】电机负载下的 `RST pin` 复位

证据：`G` 起步约 2 s、速度爬到 0.5 m/s 时复位；复位源 `pin`（`amr_reset_cause()` 的判定顺序是 IWDG→WWDG→LPWR→SW→BOR→POR→PIN，所以**不是看门狗、不是掉电标志**）。复位前 `hz` 从 63 掉到 5、`iz=0`、`knob` 从 776 跳到 414（ADC 参考都在抖）。

判断：**电源在电机电流冲击下塌陷**，被板上复位监控拉低 NRST。旋钮 ADC 读数同步骤降是旁证。

未做的验证（下一步第一件事）：

1. 万用表量电池电压（空载 / 两轮堵转各一次）。若空载 <7.0 V（2S）或负载跌 >1 V，直接换电池。
2. 换满电电池后重跑：连续 `G` 60 s 不复位即认为解决。
3. 若换电池仍复位：给电机电源并 470~1000 µF 电解 + 0.1 µF 瓷片，或把电机地与逻辑地单点汇接。

### 7.2 陀螺开机瞬态 → 约 49° 初始航向偏置

证据：复位后 `RST pin` 那一帧 `gpk=53.90 °/s`；随后 `MB` 头 `th=-48.61`（= -0.85 rad），而车是静止的。

机理：`theta_ref` 只在 `S` 里赋值（`amr_main.c:776`）。开机后不发 `S`，`theta_ref` 保持 0，而 `imu.degrees` 已经把开机那一下 54 °/s 的瞬态积进去了 → 整个地图被旋转约 49°，形成**斜向条纹**（今天在地图 dump 里看到的斜纹就是这个，不是建图算法错）。

规则（务必写进操作流程）：**任何复位/上电之后，必须重新发 `S x y` 再发 `E`/`G`**，否则地图带着旋转误差。

建议的根治（改代码，1 处）：`imu_step()` 里加“预热门”——上电后丢弃样本，直到连续 250 ms `|rate| < 5 °/s` 才允许 `imu_heading_update()` 生效，并把 `theta_ref` 重同步；`G` 启动前校验 `|odom_pose.theta| < 0.17 rad`，否则拒绝启动并回 `BT: GO refused`。

### 7.3 `G` 尚未完整跑通

今天只走了 0.7 m 就被 7.1 打断。A\* 与控制器本身已经证明可用（`path=14`、`cmd` 合理）。

### 7.4 其他已记录但未修的小问题

- **空闲位姿漂移**：空闲时 `od=` 会多走约 6 cm（怀疑 `control_step()` 把编码器残差又积了一次）。
- **`bench_view()` 与 `mission.c` 的扇区窗口不一致**：`V` 用 `±1.50`，mission 用 `±1.75`。`VIEW` 的 `left/right` 会比 mission 的判断更紧，别拿 `VIEW` 去反推 mission 行为。
- **`mission.pose` 只在 `started` 时更新**：空闲时与 `odom_pose` 脱节，遥测 `pose=` 与 `MB th=` 不一致是正常的。
- **`icp` 全程为 0**：ICP 门限要求 `|v|>0.05 && |w|<0.40` 且占据 >40，只在 `do_map` 时跑；目前定位实际全靠轮式里程 + 陀螺。这不是坏，是没启用。
- **地图自遮挡**：只丢 `<0.10 m` 的点，没有真的屏蔽车体/线缆区。

---

## 8. 下一步（严格按顺序，每步有验收标准再进）

### 第 1 步：解决复位（不做完，后面全是空转）

- 量电池电压；换满电电池。
- 验收：`G` 起步后连续跑 **60 s 不复位**（不需要走通迷宫，撞墙停住也算通过），`rst=` 仍是上一次的值。

### 第 2 步：固定开机手势

```
上电 → 等 3 s（让陀螺瞬态过去）→ S 0.35 0.35 → E 3.15 3.15 → G
```

- 每条**单独发**，不要用 `|` 连发。
- 验收：`?` 里 `od=` 的 `th` 在 0 附近（|th| < 10°），且 `MB` 头的 `th` 与它一致。

### 第 3 步：跑通 (4,0) → (0,4)

- 车放 **(4,0)、车头朝 (4,1)**（图上“上”）。
- `S 0.35 0.35`（起点=栅格原点方向）、`E 3.15 3.15`（对角 = 物理 (0,4)）。
- 坐标约定：**车头朝 (4,1) 时 = 地图 +x**；**车左侧（西）= 地图 +y**。所以物理 (i,j) → 地图 `(0.35+0.7j, 0.35+0.7(4-i))`。
- 验收：30 s 内 `pose` 到 `(3.15,3.15)` 且 `st=DONE`；全程 `front > 0.20 m`（不撞墙）。

### 第 4 步：异常快速判定表（省时间用）

| 现象 | 先看什么 | 结论 |
| --- | --- | --- |
| 原地满速转不停 | `cmd` 是否恒为 `(0,±2.2)`、`front` 是否正常 | `front` 正常 → 航向链路；`front≈0.1` 且 `pose` 在栅格外 → 坐标越界（检查 `S` 是否发过） |
| 陀螺静置乱跳 | `wd` 是否为 0、`gz` 是否 >20 °/s | `wd=0` 但 `gz` 大 → I2C 帧错位，**整车断电重开**，别改代码 |
| 地图斜纹 | `MB` 头的 `th` | `th` 明显非 0 → 复位后没发 `S` |
| 主循环慢 | `hz`/`iz` | 空闲分支 20 Hz/90 ms 属正常；运行时低于 40 Hz 才算真慢 |
| 车不走直 | 先看 `wd=` 左右轮位移比 | 左轮常年偏弱约 45%，靠 `HEADING_I` 补 |

### 第 5 步：收尾（用户当前不关心，别主动提）

`Report.pdf` / `Product.mp4` / `Transcript.pdf` / `Trial.mp4` 四件交付件仍为零；30 s 指标未测。用户明确否决过“整理工作区提交”“平台层补全”“交付件骨架”“仿真 30 s 优化”。

---

## 9. 与用户协作的铁律（很重要，违反必被骂）

1. **测试与烧录必须分开**。烧录可以自己做完，**动车必须等用户口令**。
2. 每次动车前必须说清：**哪台轮、多快、多远、朝哪个方向**。
3. **不许猜硬件接法**。要指到文件行号或实测数据。
4. 用户极度反感“再试一次”式盲试：先给证据、给判断、给下一步，再一次动手。
5. 用户骂人通常是因为**方向反了、单位错了、把测试和烧录混在一起**，不是因为你慢。
6. 车卡住、线缆束缚、车轮悬空时，运动学数据一律作废，不要拿它下结论。
7. 回复要短，先给结论；不要长篇解释推理过程。

---

## 10. 复现环境（直接可用）

### 10.1 编译 / 烧录

```powershell
$proj="C:\Users\lenovo\Doubao\chats\2026-12-04\new-chat-6\lidar-rover\final-amr\firmware\MDK-ARM\EBU6470U_AMR.uvprojx"
Get-Process UV4 -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Process "C:\Keil_v5\UV4\UV4.exe" -ArgumentList @("-b","`"$proj`"","-j0","-o","`"$env:TEMP\build.log`"") -Wait -NoNewWindow
# 烧录前先确认 ST-LINK 在位：
(Get-CimInstance Win32_SerialPort).DeviceID -contains "COM6"
Start-Process "C:\Keil_v5\UV4\UV4.exe" -ArgumentList @("-f","`"$proj`"","-j0","-o","`"$env:TEMP\flash.log`"") -Wait -NoNewWindow
```

成功标志：`Erase Done. / Programming Done. / Verify OK. / Application running ...`
工程占用（96×96 地图版本）：`Code=29768  RO-data=1612  RW-data=328  ZI-data=50424`，即 Flash ≈ 31.7 KB、RAM ≈ 50.7 KB，F446RE（512 KB / 128 KB）余量充足。

### 10.2 蓝牙（唯一稳定通道）

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\bt3.ps1" -Cmd "S 0.35 0.35" -Listen 3
```

脚本已随仓库提供：`tools/bt3.ps1`（蓝牙）、`tools/amr_serial.ps1`（USB VCP）。

- HC-04 地址 `04:26:03:17:05:6e`，SPP UUID `00001101-0000-1000-8000-00805f9b34fb`，**波特率 9600**（`amr_bt.c` 的 `BT_BAUD`）。
- 必须用 **PowerShell 5.1 + WinRT StreamSocket** 直连 RFCOMM；`System.IO.Ports.SerialPort` 在 COM7/COM8 上都打不开（`ERROR_ACCESS_DENIED (5)`，驱动层问题）。
- 9600 波特率决定了**大流量必须限速**：`B` 导图 48 行约 2.5 KB，需要 3~5 s。

### 10.3 USB

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\amr_serial.ps1" -Cmd "?" -Seconds 5
```

COM6 / 115200。`D` 只走这条。

---

## 11. 禁止引用清单（已作废，写报告时别用）

- 四象限标定 `L+30 / L-862 / R+(-118) / R-843` —— **作废**。
- `P 400 -400` 用来判断转向 —— **错的**，两轮其实是同向。
- “烧录必须关掉小车电源” —— **作废**，今天整车通电连续烧录 6 次全成功；真正的规律是“电池与 USB 不能同时供电”。
- “`COM7`=出站 / `COM8`=入站”（旧 `STATUS.md` 第 2.1 节）—— **未复现，别引用**；两个口都不可用，走 `bt3.ps1`。
- “`AMR_BENCH_TURN_SCALE 1.235` 能修正转不够” —— 作废（用户当时说的是“转猛了”，即角速度过高）。
- “改 `COUNTS_PER_M` 能让车走直”在 168 MHz 方案下无效；该方案已 `git stash`（`afternoon-168MHz-and-openloop-attempts`），**不要恢复**。
- “`front/left/right` 恒 0 = 感知坏了” —— 实际是 mission 没在运行。
- “IMU 坏帧门限填 2.0 / 5.0” —— 单位错（那是 °/s 不是 rad/s），已改 286。
- “`bus_delay=10` 能治坏帧” —— 会把 IMU 压到 10 Hz，不可用。
- “`dwa.c` 在用” —— **没有被调用**，控制走 pure pursuit；报告里不要写 DWA。

---

## 12. 今天的代码改动清单

未提交前的改动（本仓库已包含）：

| 文件 | 改动 |
| --- | --- |
| `Inc/amr_board.h` | `RIGHT_COUNTS_PER_M 6206 → 6880`；新增台架参数（HEADING_I / TRIM_RATE / SPEED / TURN_*） |
| `Inc/amr_config.h` | 地图 `72×72, 原点 -0.05` → **`96×96, 原点 -0.65`** |
| `Inc/amr_bt.h` | 枚举加 `TURN/COURSE/VIEW/MAPBT/QPUSH/QCLEAR/QRUN`；声明 `amr_bt_tx_free()` |
| `Src/amr_bt.c` | 解析 `T`/`A`/`AL`/`AR`/`V`/`B`/`QF|QL|QR|QX|QG`；新增 `amr_bt_tx_free()` |
| `Src/amr_main.c` | `take_scan()` 角度取反；IMU 286 dps 门控 + 3 点中值；IMU 故障停车；`map_tick()` 增量建图；`bench_drive/turn/course/view`；`B` 导图；`Q*` 队列；`BT_MAP_N = AMR_MAP_W/2` |
| `Src/mission.c` | 左右扇区窗口 `±1.50 → ±1.75 rad` |

`Src/amr_i2c.c` 的 `bus_delay` 最终仍是 **2**，与入仓版本一致，无净改动。
