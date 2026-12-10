# FINAL-TEST

发布日期 2026-12-11。适用小车主板为 NUCLEO-F446RE。固件和面板来自实车已烧录的统一版 `57ed7291081f3ed65baea763f8250157f28adf53`。

| 内容 | 位置 |
| --- | --- |
| 可直接烧录的 STM32 HEX | [EBU6470U-AMR-FINAL-TEST.hex](EBU6470U-AMR-FINAL-TEST.hex) · [SHA-256](SHA256SUMS.txt) |
| 完整固件工程与板级依赖 | [Keil 工程](../../final-amr/firmware/MDK-ARM/EBU6470U_AMR.uvprojx) · [固件说明](../../final-amr/README.md) |
| 面板源码和预构建文件 | [Dashboard](../../dashboard/) · [预构建前端](../../dashboard/web/dist/) |
| 复用说明和变更清单 | [代码来源](SOURCE-ORIGINS.md) · [逐文件清单](FILES.tsv) |

## 部署

在 Windows PowerShell 运行以下命令，获取带版本标签的完整仓库并计算固件校验值。

```powershell
git clone --branch FINAL-TEST https://github.com/pr6zfv6dt8-prog/ebu6470u-lidar-rover.git
cd ebu6470u-lidar-rover
Get-FileHash .\releases\FINAL-TEST\EBU6470U-AMR-FINAL-TEST.hex -Algorithm SHA256
```

对照本目录的 SHA-256 校验后再烧录。关闭驱动板与雷达的共用电池，固定车身并架空两轮。在整车断电时将 NUCLEO-F446RE 的 JP5 切到 U5V，再接上 ST-LINK USB。可用 STM32CubeProgrammer 通过 ST-LINK/SWD 下载本目录的 HEX，完成后执行校验和复位。也可用 Keil 打开工程，选择 `EBU6470U_AMR_F446RE`，用 ARM Compiler 5.06 update 7 重新构建并执行下载。Keil 生成的 HEX 位于 `final-amr/firmware/MDK-ARM/Objects/EBU6470U_AMR.hex`。

Rotation X3 的 `OT1` 接主板 `A0 / PA0`（CN8 第 1 脚），`VCC` 接经确认的 `3.3 V`，`GND` 接小车共地。主板 `3V3` 可取 CN6 第 4 脚或 CN7 第 16 脚。更换接线前断开 USB 和电池。

启动面板需要 Python、Git 和能在 `PATH` 找到的主机 `gcc.exe`。测试环境为 Python 3.12.7 和 GCC 13.1.0。Windows 首次启动时，后端使用 GCC 构建配套的 C 仿真程序。面板的预构建静态文件已随仓库发布，直接运行无需安装 Node.js。

```powershell
gcc --version
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r dashboard\server\requirements.txt
.\.venv\Scripts\python.exe dashboard\server\app.py
```

保持 PowerShell 窗口打开，访问本机操作面板。开发人员需要重建面板时，在 `dashboard/web/` 执行 `npm ci` 和 `npm run build`。测试环境为 Node.js 24.18.1、npm 11.16.0。修改后的前端与后端一起验证时，在仓库根目录运行 `.\.venv\Scripts\python.exe dashboard\server\test_e2e.py`。 [本机操作面板](http://127.0.0.1:8765)

## 使用与演示

1. 无线运行前关共用电池，拔掉 ST-LINK USB，断电时把 JP5 切回 E5V。固定车身，架空两轮后再打开共用电池。确认两轮静止。
2. 面板选「实车无线」，已配对的本车选 `BT-RFCOMM`、`9600` 后连接。使用 Windows 蓝牙串口时，选择小车的出站 COM 口。连接成功后查看雷达扫描圈数是否持续增加、`fs=0x00`、轮速接近零。
3. **默认寻路。** 把车放在地图起点，左键选起点，右键选终点，设置面板中的初始朝向。点击「全新出发」或「全新往返」，面板按 `S → E → G` 发送。`K` 在上电时关闭，默认使用原速度。
4. **直行旋钮调速。** 停车状态下，在「验收展示页」第 4 项开启 `K`，选一段短直线，再全新出发。可以用同一路线比较旋钮在约 40% 和 70% 时的双轮实测速度。两次之间使用「急停 X」停车，然后重新启用 `K`。
5. **架空模拟断连。** 固定车身，让两轮完全离地。旋钮回零，在第 4 项勾选「两轮已架空」，点击「启动双轮空转」。缓慢转动旋钮，等两轮转动后，在第 3 项点击「蓝牙急停 · 模拟雷达断连」。录屏同时展示最后的 `L <72 hex>` 36 束遥测帧、接收时间、雷达扫描圈数停更、`fs=0x05`、空转 OFF 和双轮轮速归零。`L` 帧是固件编码后的雷达遥测。
6. **恢复。** 点「恢复雷达」，等新的扫描帧出现，再按「急停 X」解除锁定。两轮仍保持静止。架空演示需要旋钮回零后重新启动。实验结束后按 X、确认轮速归零，再关共用电池。

空转期间需要保持展示页可见。最后一次心跳后约 1.2 秒没有续期，固件会退出空转。导航与空转互锁。按 X 或触发急停会清除旋钮导航限速设置。点断连按钮时，保留雷达接线和蓝牙连接。

## 验证范围

- Keil 编译通过，0 错误、0 警告，下载校验 `Verify OK`。统一版已在实车读取到 `run=0`、`fs=0x00`、`knob=0/0/0`、`bs=-1`、`es=0`、`lf=0`，统一面板也已收到蓝牙遥测和雷达 `L` 帧。
- C 仿真与模拟实车串口端到端测试通过。覆盖导航、旋钮指令、架空空转和心跳超时、空转时模拟断连、保持停车锁定和手动恢复。
- 早期 `77d3c31` 版已实测架空双轮调速。统一版的架空急停和落地导航急停仍需分别进行实车动态验证。
