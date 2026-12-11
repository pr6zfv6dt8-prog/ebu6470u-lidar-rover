import React, { useEffect, useState } from 'react';
import {
  Activity,
  Box,
  Camera,
  Columns2,
  Cpu,
  Gauge,
  History,
  Layers,
  Maximize2,
  Minimize2,
  OctagonAlert,
  Pause,
  Play,
  Plug,
  Radio,
  RefreshCw,
} from 'lucide-react';
import { DataSourceMode, ViewDimensionMode, roverStore, useRoverUi } from './store/roverStore';
import { LidarArena2D } from './components/LidarArena2D';
import { LidarArena3D } from './components/LidarArena3D';
import { RadarPpiScope } from './components/RadarPpiScope';
import { StageHudOverlay } from './components/StageHudOverlay';
import { ControlSidebar } from './components/ControlSidebar';
import { EngineeringDrawer } from './components/EngineeringDrawer';
import { ProductShowcasePanel } from './components/ProductShowcasePanel';

export const App: React.FC = () => {
  const ui = useRoverUi();
  const [portInput, setPortInput] = useState('BT-RFCOMM');
  const [baudInput, setBaudInput] = useState(9600);
  const [shotToast, setShotToast] = useState(false);

  useEffect(() => {
    roverStore.connect();

    const onKeyDown = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement | null)?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
      if (e.code === 'Space') {
        e.preventDefault();
        roverStore.send({ action: 'emergency_stop', reason: '按下空格键触发全局急停 (X)' });
      } else if (e.code === 'KeyF' && !e.ctrlKey && !e.metaKey && !e.altKey) {
        e.preventDefault();
        roverStore.updateUi({ zenMode: !roverStore.ui.zenMode });
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, []);

  const switchMode = (mode: DataSourceMode) => {
    roverStore.clearTrailAndHits();
    roverStore.updateUi({ guardAlert: null, completionSummary: null });
    roverStore.send({ action: 'set_mode', mode });
  };

  const switchView = (viewDimension: ViewDimensionMode) => {
    roverStore.updateUi({ viewDimension });
  };

  const toggleSerial = () => {
    if (ui.serialConnected) {
      roverStore.send({ action: 'disconnect_serial' });
    } else {
      roverStore.send({ action: 'connect_serial', port: portInput, baud: baudInput });
    }
  };

  const takeScreenshot = () => {
    if (roverStore.exportScreenshotPng()) {
      setShotToast(true);
      setTimeout(() => setShotToast(false), 2400);
    }
  };

  const frame = ui.latestFrame;
  const stateLabel =
    frame?.state === 'DONE'
      ? '已到站 DONE'
      : frame?.state === 'FAULT'
        ? '故障 FAULT'
        : frame?.run === 1
          ? `自主导航中 · ${frame.state}`
          : '待命 IDLE';

  return (
    <div className="w-screen h-screen flex flex-col bg-[#060a12] text-slate-100">
      {/* Top Command Header */}
      <header className="h-14 px-4 bg-slate-950/90 border-b border-slate-800/80 flex items-center justify-between shrink-0 gap-2.5">
        {/* Brand & Status */}
        <div className="flex items-center gap-3 min-w-0">
          <div className="w-9 h-9 rounded-xl bg-gradient-to-br from-cyan-400 to-blue-600 flex items-center justify-center shadow-lg shadow-cyan-500/20 shrink-0">
            <Radio className="w-5 h-5 text-slate-950" />
          </div>
          <div className="min-w-0">
            <div className="flex items-center gap-2">
              <h1 className="font-bold text-sm tracking-wide text-slate-100 truncate">
                EBU6470U · 全嵌入式激光雷达迷宫小车
              </h1>
              <span
                className={`text-[10px] px-2 py-0.5 rounded-full font-mono border shrink-0 ${
                  frame?.state === 'DONE'
                    ? 'bg-emerald-500/20 border-emerald-400/40 text-emerald-300'
                    : frame?.run === 1
                      ? 'bg-cyan-500/20 border-cyan-400/40 text-cyan-200'
                      : 'bg-slate-800 border-slate-700 text-slate-300'
                }`}
              >
                {stateLabel}
              </span>
            </div>
            <div className="text-[11px] text-slate-400 flex items-center gap-2">
              <span className="truncate">STM32F446RE 片上 OGM + A* 自主探索</span>
              <span>·</span>
              <span className={ui.wsConnected ? 'text-emerald-400 shrink-0' : 'text-rose-400 shrink-0'}>
                {ui.wsConnected ? '本地引擎在线' : '连接中...'}
              </span>
            </div>
          </div>
        </div>

        {/* Mode Switcher Pill (Live / C-Sim / Replay) */}
        <div className="flex items-center gap-1 bg-slate-900/90 border border-slate-800 p-1 rounded-xl shrink-0">
          {(
            [
              ['live', '实车无线', Activity, 'text-emerald-300 bg-emerald-500/20 border-emerald-500/40'],
              ['sim', 'C 仿真 50Hz', Cpu, 'text-cyan-300 bg-cyan-500/20 border-cyan-500/40'],
              ['replay', '实测回放', History, 'text-indigo-300 bg-indigo-500/20 border-indigo-500/40'],
            ] as const
          ).map(([m, label, Icon, activeCls]) => (
            <button
              key={m}
              onClick={() => switchMode(m)}
              className={`flex items-center gap-1.5 px-2.5 py-1.5 rounded-lg text-xs font-semibold transition cursor-pointer border ${
                ui.mode === m ? activeCls : 'border-transparent text-slate-400 hover:text-slate-200'
              }`}
            >
              <Icon className="w-3.5 h-3.5" />
              <span>{label}</span>
            </button>
          ))}
        </div>

        {/* Right Controls: Serial Picker, 2D/3D/Split Switcher, Screenshot, Zen Fullscreen & E-Stop */}
        <div className="flex items-center gap-2 shrink-0">
          {ui.mode === 'live' && (
            <div className="flex items-center gap-1.5 bg-slate-900 border border-slate-800 rounded-xl px-2.5 py-1 text-xs">
              <Plug className={`w-3.5 h-3.5 ${ui.serialConnected ? 'text-emerald-400' : 'text-slate-400'}`} />
              <input
                value={portInput}
                onChange={(e) => setPortInput(e.target.value)}
                list="com-ports-list"
                className="w-20 bg-transparent font-mono text-slate-200 focus:outline-none"
                placeholder="BT-RFCOMM"
              />
              <datalist id="com-ports-list">
                {ui.ports.map((p) => (
                  <option key={p.port} value={p.port}>
                    {p.desc}
                  </option>
                ))}
              </datalist>
              <select
                value={baudInput}
                onChange={(e) => setBaudInput(Number(e.target.value))}
                className="bg-slate-950 border border-slate-800 rounded px-1 py-0.5 font-mono text-[11px] text-slate-300"
              >
                <option value={9600}>9600</option>
                <option value={115200}>115200</option>
              </select>
              <button
                onClick={toggleSerial}
                className={`px-2 py-0.5 rounded-lg font-semibold cursor-pointer transition ${
                  ui.serialConnected
                    ? 'bg-rose-500/20 text-rose-300 border border-rose-500/40'
                    : 'bg-emerald-500 text-slate-950'
                }`}
              >
                {ui.serialConnected ? '断开' : '连接'}
              </button>
              <button
                onClick={() => roverStore.send({ action: 'list_ports' })}
                title="刷新串口列表"
                className="p-0.5 text-slate-400 hover:text-slate-200 cursor-pointer"
              >
                <RefreshCw className="w-3.5 h-3.5" />
              </button>
            </div>
          )}

          {/* 2D / 3D / Split Dimension Switcher */}
          <div className="flex items-center bg-slate-900 border border-slate-800 rounded-xl p-0.5 text-xs">
            {(
              [
                ['2d', '2D', Layers],
                ['3d', '3D', Box],
                ['split', '2D+3D双视', Columns2],
              ] as const
            ).map(([v, label, Icon]) => (
              <button
                key={v}
                onClick={() => switchView(v)}
                className={`flex items-center gap-1 px-2.5 py-1 rounded-lg transition cursor-pointer ${
                  ui.viewDimension === v
                    ? 'bg-cyan-500/25 text-cyan-200 border border-cyan-400/40 font-semibold'
                    : 'text-slate-400 hover:text-slate-200 border border-transparent'
                }`}
              >
                <Icon className="w-3.5 h-3.5" />
                <span>{label}</span>
              </button>
            ))}
          </div>

          {/* Expandable 4-Item Video & Acceptance Showcase Toggle */}
          <button
            onClick={() => roverStore.updateUi({ showcaseOpen: !ui.showcaseOpen })}
            title="展开/收起拍摄与验收专项展示页（车载建图/规划、双轮目标与实测轮速、雷达失联急停时序）"
            className={`flex items-center gap-1.5 px-2.5 py-1.5 rounded-xl border text-xs cursor-pointer transition ${
              ui.showcaseOpen
                ? 'bg-cyan-500/25 border-cyan-400/60 text-cyan-200 font-bold shadow-md shadow-cyan-500/15'
                : 'bg-slate-900 hover:bg-slate-800 border-cyan-500/35 text-cyan-300 font-semibold'
            }`}
          >
            <Gauge className="w-3.5 h-3.5" />
            <span>{ui.showcaseOpen ? '收起展示页' : '验收展示页'}</span>
            {(frame?.fs ?? 0) !== 0 && (
              <span className="w-2 h-2 rounded-full bg-rose-500 animate-ping" />
            )}
          </button>

          {/* 1-Click High-Res PNG Export */}
          <div className="relative">
            <button
              onClick={takeScreenshot}
              title="导出当前沙盘高清 PNG 截图（分屏模式下自动拼接 3D+2D 双联图）"
              className="flex items-center gap-1 px-2.5 py-1.5 rounded-xl bg-slate-900 hover:bg-slate-800 border border-slate-800 text-xs text-slate-200 cursor-pointer transition"
            >
              <Camera className="w-3.5 h-3.5 text-cyan-400" />
              <span>截图</span>
            </button>
            {shotToast && (
              <div className="absolute top-10 right-0 whitespace-nowrap bg-emerald-950/95 border border-emerald-400/50 text-emerald-200 text-[11px] rounded-lg px-2.5 py-1 shadow-xl z-50">
                已导出高清 PNG 报告图
              </div>
            )}
          </div>

          {/* Zen Presentation Mode Toggle (Shortcut: F) */}
          <button
            onClick={() => roverStore.updateUi({ zenMode: !ui.zenMode })}
            title="沉浸答辩大屏模式 (快捷键 F)"
            className={`flex items-center gap-1 px-2.5 py-1.5 rounded-xl border text-xs cursor-pointer transition ${
              ui.zenMode
                ? 'bg-indigo-500/25 border-indigo-400/50 text-indigo-200 font-semibold'
                : 'bg-slate-900 hover:bg-slate-800 border-slate-800 text-slate-300'
            }`}
          >
            {ui.zenMode ? <Minimize2 className="w-3.5 h-3.5" /> : <Maximize2 className="w-3.5 h-3.5" />}
            <span>{ui.zenMode ? '退出沉浸' : '沉浸(F)'}</span>
          </button>

          {/* Global Emergency Stop Button (X / Space) */}
          <button
            onClick={() => roverStore.send({ action: 'emergency_stop', reason: '点击顶部急停按钮 (X)' })}
            className="flex items-center gap-1.5 px-3 py-2 rounded-xl bg-rose-600 hover:bg-rose-500 active:scale-95 text-white font-bold text-xs shadow-lg shadow-rose-600/30 transition cursor-pointer"
          >
            <OctagonAlert className="w-4 h-4" />
            <span>急停 X</span>
          </button>
        </div>
      </header>

      {/* Passive Telemetry Silence Notice (Visual warning only - never auto-stops the autonomous rover) */}
      {ui.mode === 'live' && ui.serialConnected && ui.telemetrySilenceS >= 3 && (
        <div className="bg-amber-950/85 border-b border-amber-500/50 px-4 py-1 flex items-center justify-between text-xs text-amber-200 shrink-0">
          <span>
            <strong>蓝牙遥测静默 {ui.telemetrySilenceS.toFixed(0)} 秒</strong>（车上 STM32 仍自主运行，系统不会自动发 X 打断任务；如需停车请按空格键）
          </span>
          <button
            onClick={() => roverStore.send({ action: 'raw_cmd', cmd: '?' })}
            className="px-2 py-0.5 rounded bg-amber-500/20 hover:bg-amber-500/30 border border-amber-400/40 text-amber-100 cursor-pointer"
          >
            发 ? 探活
          </button>
        </div>
      )}

      {/* Guardrail Trigger Banner */}
      {ui.guardAlert && (
        <div className="alert-glow bg-rose-950/90 border-b border-rose-500/60 px-4 py-1.5 flex items-center justify-between text-xs text-rose-200 shrink-0">
          <span>
            <strong>[{ui.guardAlert.ts}]</strong> {ui.guardAlert.reason}
          </span>
          <button
            onClick={() => roverStore.updateUi({ guardAlert: null })}
            className="text-rose-300 hover:text-white underline cursor-pointer"
          >
            知道了
          </button>
        </div>
      )}

      {/* Replay Timeline Scrub Bar */}
      {ui.mode === 'replay' && (
        <div className="bg-indigo-950/40 border-b border-indigo-500/30 px-4 py-1.5 flex items-center gap-3 text-xs shrink-0">
          <button
            onClick={() =>
              roverStore.send({ action: 'replay_play', playing: !ui.replay.playing, speed: 1.0 })
            }
            className="flex items-center gap-1 px-3 py-1 rounded-lg bg-indigo-500 hover:bg-indigo-400 text-white font-semibold cursor-pointer"
          >
            {ui.replay.playing ? <Pause className="w-3.5 h-3.5" /> : <Play className="w-3.5 h-3.5" />}
            <span>{ui.replay.playing ? '暂停' : '播放回放'}</span>
          </button>

          <select
            value={ui.replay.name}
            onChange={(e) => roverStore.send({ action: 'replay_load', name: e.target.value })}
            className="bg-slate-900 border border-slate-700 rounded-lg px-2.5 py-1 text-xs text-slate-200 max-w-[260px]"
          >
            {ui.sessions.map((s) => (
              <option key={s.name} value={s.name}>
                {s.name} ({s.size_kb} KB)
              </option>
            ))}
          </select>

          <input
            type="range"
            min={0}
            max={Math.max(1, ui.replay.total - 1)}
            value={ui.replay.index}
            onChange={(e) => roverStore.send({ action: 'replay_seek', index: Number(e.target.value) })}
            className="flex-1 accent-indigo-400 cursor-pointer"
          />
          <span className="font-mono text-[11px] text-indigo-200 w-24 text-right">
            {ui.replay.index} / {ui.replay.total}
          </span>
        </div>
      )}

      {/* Main Showcase Stage (2D / 3D / Split) + Optional Right Control Sidebar */}
      <div className="flex-1 flex min-h-0">
        <main className="flex-1 relative min-w-0 flex">
          <StageHudOverlay />

          {ui.viewDimension === '2d' && (
            <div className="w-full h-full relative">
              <LidarArena2D />
              <RadarPpiScope />
            </div>
          )}

          {ui.viewDimension === '3d' && (
            <div className="w-full h-full relative">
              <LidarArena3D />
              <RadarPpiScope />
            </div>
          )}

          {ui.viewDimension === 'split' && (
            <div className="w-full h-full grid grid-cols-2 divide-x divide-slate-800/90">
              <div className="relative min-w-0 h-full">
                <LidarArena3D compact />
              </div>
              <div className="relative min-w-0 h-full">
                <LidarArena2D compact />
                <RadarPpiScope />
              </div>
            </div>
          )}
        </main>

        {!ui.zenMode && <ControlSidebar />}
      </div>

      {/* Expandable 4-Item Video & Acceptance Evidence Showcase Panel */}
      {!ui.zenMode && <ProductShowcasePanel />}

      {/* Collapsible Engineering & Acceptance Drawer */}
      {!ui.zenMode && <EngineeringDrawer />}
    </div>
  );
};

export default App;
