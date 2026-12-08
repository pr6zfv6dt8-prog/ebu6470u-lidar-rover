# 项目协作约定

用户要求从 2026-12-07 起，每次完成本项目更新并运行对应检查后，将改动提交并推送到用户账号下的公开仓库 `https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover`。该目标取代先前的推送目标。报告提交链接和检查结果。推送失败时说明原因并保留本地改动。

原项目来源为 `https://github.com/deepspace1111/ebu6470u-lidar-rover`。保留原作者说明、依赖与许可证。迁移前已有 Git 历史保存在 `docs/migration-history.bundle`，可通过 `git clone docs/migration-history.bundle` 恢复查看。

烧录通过 USB，实车测试通过蓝牙。动车前确认用户已经准备好现场，并告知速度、距离或目标及方向。任何上电或复位后，逐条发送起点 `S` 和目标 `E`，再启动 `G`。

从 2026-12-08 起，每次固件或协议更新都必须与前端控制台（`dashboard/` 及远端 `main` / `feat/dashboard` 分支）同步：改动前先 `git fetch origin` 对齐前端最新提交，确保遥测字段、命令协议、`L <72 hex>` 36 束实时激光帧、实时建图可视化和 C-Sim 桥接与固件一致，并运行 `dashboard/server/test_e2e.py` 验证通过后一并提交推送。

从 2026-12-08 起，每次实车去程测试抵达终点（`st=DONE`）后，默认立即执行**保留地图返程**（只发 `E <start_x> <start_y>` 与 `G`，不发 `S`），前端控制台已默认开启 `auto_return_on_done`（`全新往返 S→E→G→返`）并在返程到站后自动发 `X` 停车、拉图与归档完整往返录制日志。
