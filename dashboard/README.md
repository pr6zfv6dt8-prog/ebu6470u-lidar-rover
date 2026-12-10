# EBU6470U · 2D & 3D 激光雷达迷宫小车控制台 (Showcase & Engineering Console)

面向课程答辩展示与实车联调验收的一体化 Web 控制台（支持 **2D 战术俯视 / 3D 立体激光沙盘 / 2D+3D 同屏双视**），**0 固件侵入**即可运行，同时向下/向上兼容实车蓝牙实时激光流。

## 1. 一键启动

- **独立桌面 App（推荐，无浏览器地址栏）**：双击仓库根目录 `EBU6470U_Rover_App.lnk` 或 `dashboard\EBU6470U_Rover_App.exe`（或 `dashboard\Start_Desktop_App.cmd`）。原生 Windows WebView2 桌面窗会自动托管后端服务并在关闭窗口时自动急停 `X` 与断开蓝牙。
- **浏览器模式**：双击 `dashboard\Start_Dashboard.cmd`，或在仓库根目录执行：

```powershell
python dashboard/server/app.py
```

浏览器访问 `http://127.0.0.1:8765` 即可使用（`dashboard/web/dist` 已预构建打包，答辩现场离线无 Node.js 环境也可直接启动）。

如需修改前端或继续扩展 3D 视图：

```powershell
cd dashboard/web
npm install
npm run dev      # 开发热更新 (http://localhost:5173，自动代理 8765 后端)
npm run build    # 构建静态包到 dashboard/web/dist
```

## 2. 核心功能

- **三源无缝切换**：
  - **实车无线 `Live`**：支持蓝牙（默认 `COM7 @ 9600`）与 USB VCP（`COM6 @ 115200`），统一管理串口避免多脚本抢占。
  - **C 仿真 `50Hz`（`host/sim` 联动）**：后端自动使用 `gcc` 将 `dashboard/sim_bridge/sim_stream.c` 与车上真实固件源码（`mission.c / astar.c / ogm.c / icp.c / dwa.c`）编译链接，50 Hz 实时流式推送 **72 束 360° 激光扫描、荧光余辉点云、占据栅格地图生长与流光 A* 路径**。支持切换随机迷宫种子、点击内部格线实时增删墙体、生成紫色参考轨迹叠底对比。
  - **实测回放 `Replay`**：每次运行自动在 `dashboard/sessions/` 录制 `.jsonl`，支持时间轴拖拽回放（内置 `showcase_diagonal_roundtrip_5x5.jsonl` 5×5 对角探索+保留地图回程演示录像）。
- **5×5 交互迷宫沙盘 & 车载极坐标雷达盘（PPI）**：
  - 严格对齐现场物理格号 `(row, col)` 与米坐标（如 `(4,0) -> (0.35, 0.35)`、`(0,4) -> (3.15, 3.15)`、`(0,1) -> (1.05, 3.15)`）。
  - **左键点格子设起点 `S`，右键点格子设终点 `E`**。
- **防丢包状态机命令发射器**：自动按 `S x y` → 等待 `BT: START` 回显 → `E x y` → 等待 `BT: GOAL` 回显 → `G` 顺序握手；支持**全新出发**与**保留地图续跑**，以及**空格键全局一键急停（`X`）**。
- **自动安全护栏 & 流式波形 & L0–L5 阶梯验收打卡**：支持超时、前向极限距离、故障位 `fs!=0` 与直道偏航角自动急停；实时绘制 `gz/gpk`（含 `±250 °/s` 饱和线）、双轮位移 `wd` 与 `hz` 曲线；一键将验收快照追加至 `dashboard/reports/acceptance_log_2026-12-07.md`。
- **3D 扩展接口预留**：`roverStore.ts` 将世界坐标占据栅格、激光命中点云与车体位姿抽象为共享数据总线，后续可直接挂载 Three.js (`@react-three/fiber`) 3D 视口。

在实车模式展开产品展示面板第 4 项，可以查看 Rotation X3 的原始 ADC、滤波比例和启用状态。第 2 项显示轮速，实车的实测曲线由编码器位移换算，目标曲线由规划指令估算。接线和两档演示步骤见 [Rotation X3](../final-amr/README.md#rotation-x3-wiring-and-demonstration)。

### 架空双轮调速

使用 Rotation X3 演示版固件和本分支的面板。打开「验收展示页」第 4 项，固定车身并架空两轮，旋钮回到 0%，勾选「两轮已架空」，点击「启动双轮空转」。缓慢转动旋钮，观察 PWM 和两轮编码器实测轮速。旋钮回零后，两轮输出归零。点击「停止空转」或顶部「急停 X」退出。

空转期间保持展示页可见。断开蓝牙、切走展示页或关闭面板后，固件会在最后一次心跳后约 1.2 秒内停止输出。直行调速使用第 4 项的 K 开关单独演示。

## 3. 实车蓝牙 36 束实时激光帧协议（`L <72 hex>`，可选固件微扩展）

- 未烧录扩展帧时，实车模式自动渲染 `AMR` 遥测中的 `front / left / right` 动态测距波束锥、`V` 探针的 `VIEW2` 12 扇区轮廓与 `B / D` 栅格地图。
- 如需在 9600 bps 蓝牙行驶中开启 3.5 Hz × 36 束（每 10° 一束）360° 真激光束：
  - 格式：`L <72个十六进制字符>\r\n`（共 76 字节/帧，约 266 B/s）。
  - 第 `k` 束（`k = 0..35`，车体逆时针角度 `k * 10°`）取 `scan_range[240]` 对应扇区最近有效距离 `r`（米）：无回波编码为 `ff`，有效回波编码为 `clamp(round(r / 3.95 * 254), 0, 254)` 的两位小写 hex。
  - 发送条件：仅当 `amr_bt_tx_free() > 160u` 时调用非阻塞 `amr_bt_write_async()`，缓冲忙则直接跳过，对 STM32 控制主循环 **0 阻塞**。
