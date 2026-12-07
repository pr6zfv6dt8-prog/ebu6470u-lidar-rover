import React from 'react';
import { ArrowLeftRight, Navigation, Play, RotateCcw, ShieldAlert, ShieldCheck } from 'lucide-react';
import { cellToWorld, roverStore, useRoverUi } from '../store/roverStore';
import { TelemetryCharts } from './TelemetryCharts';

export const ControlSidebar: React.FC = () => {
  const ui = useRoverUi();
  const [sx, sy] = cellToWorld(ui.startCell[0], ui.startCell[1]);
  const [gx, gy] = cellToWorld(ui.goalCell[0], ui.goalCell[1]);

  const swapStartGoal = () => {
    roverStore.updateUi({
      startCell: ui.goalCell,
      goalCell: ui.startCell,
    });
  };

  const launchFresh = () => {
    roverStore.updateUi({ guardAlert: null });
    roverStore.send({
      action: 'dispatch_mission',
      sx,
      sy,
      gx,
      gy,
      retain_map: false,
    });
  };

  const launchRetain = () => {
    roverStore.updateUi({ guardAlert: null });
    roverStore.send({
      action: 'dispatch_mission',
      sx,
      sy,
      gx,
      gy,
      retain_map: true,
    });
  };

  const updateGuard = (patch: Record<string, unknown>) => {
    roverStore.send({ action: 'update_guard', ...patch });
  };

  const hs = ui.handshake;

  return (
    <aside className="w-[350px] shrink-0 h-full bg-slate-950/90 border-l border-slate-800/80 flex flex-col justify-between p-3.5 overflow-y-auto gap-3">
      <div className="flex flex-col gap-3">
        {/* 1. Mission Dispatch Card */}
        <div className="bg-slate-900/75 border border-slate-800 rounded-2xl p-3.5 shadow-lg">
          <div className="flex items-center justify-between mb-2.5">
            <div className="flex items-center gap-1.5 text-xs font-semibold text-slate-200">
              <Navigation className="w-3.5 h-3.5 text-cyan-400" />
              <span>A* 迷宫导航发射台</span>
            </div>
            <button
              onClick={swapStartGoal}
              title="互换起点与终点（方便测试原路回程）"
              className="flex items-center gap-1 text-[11px] px-2 py-0.5 rounded-lg bg-slate-800 hover:bg-slate-700 text-slate-300 transition cursor-pointer"
            >
              <ArrowLeftRight className="w-3 h-3" /> 互换起终
            </button>
          </div>

          <div className="grid grid-cols-2 gap-2 mb-3">
            <div className="bg-slate-950/80 border border-emerald-500/30 rounded-xl px-2.5 py-2">
              <div className="text-[10px] text-emerald-400 font-medium">起点 START (S)</div>
              <div className="font-mono font-bold text-sm text-slate-100 mt-0.5">
                格 ({ui.startCell[0]},{ui.startCell[1]})
              </div>
              <div className="font-mono text-[11px] text-slate-400">
                {sx.toFixed(2)}, {sy.toFixed(2)} m
              </div>
            </div>
            <div className="bg-slate-950/80 border border-amber-500/30 rounded-xl px-2.5 py-2">
              <div className="text-[10px] text-amber-400 font-medium">终点 GOAL (E)</div>
              <div className="font-mono font-bold text-sm text-slate-100 mt-0.5">
                格 ({ui.goalCell[0]},{ui.goalCell[1]})
              </div>
              <div className="font-mono text-[11px] text-slate-400">
                {gx.toFixed(2)}, {gy.toFixed(2)} m
              </div>
            </div>
          </div>

          {ui.mode === 'live' && !ui.startSetSinceConnect && (
            <div className="mb-2.5 text-[11px] bg-amber-500/10 border border-amber-500/30 text-amber-200 rounded-lg px-2.5 py-1.5">
              提示：重摆车或刚连蓝牙后，请先点「全新建图出发」发 S 对齐航向。
            </div>
          )}

          <div className="grid grid-cols-2 gap-2">
            <button
              disabled={ui.mode === 'replay'}
              onClick={launchFresh}
              className="flex items-center justify-center gap-1.5 py-2.5 px-2 rounded-xl bg-gradient-to-r from-cyan-500 to-sky-600 hover:from-cyan-400 hover:to-sky-500 disabled:opacity-40 text-slate-950 font-bold text-xs shadow-lg shadow-cyan-500/20 transition cursor-pointer"
            >
              <Play className="w-3.5 h-3.5 fill-current" />
              全新出发 S→E→G
            </button>
            <button
              disabled={ui.mode === 'replay'}
              onClick={launchRetain}
              className="flex items-center justify-center gap-1.5 py-2.5 px-2 rounded-xl bg-slate-800 hover:bg-slate-700 border border-amber-500/40 disabled:opacity-40 text-amber-300 font-semibold text-xs transition cursor-pointer"
            >
              <RotateCcw className="w-3.5 h-3.5" />
              保留地图 E→G
            </button>
          </div>

          {/* Echo Handshake Progress Bar */}
          <div
            className={`mt-2.5 rounded-lg px-2.5 py-1.5 text-[11px] border flex items-center justify-between ${
              hs.stage === 'error'
                ? 'bg-rose-500/15 border-rose-500/40 text-rose-300'
                : hs.stage === 'waiting'
                  ? 'bg-cyan-500/15 border-cyan-500/40 text-cyan-200'
                  : hs.stage === 'running'
                    ? 'bg-emerald-500/15 border-emerald-500/40 text-emerald-300'
                    : 'bg-slate-950/60 border-slate-800 text-slate-400'
            }`}
          >
            <span className="truncate">{hs.detail}</span>
            {hs.stage === 'waiting' && hs.total && (
              <span className="font-mono ml-2 shrink-0">
                {hs.step}/{hs.total}
              </span>
            )}
          </div>
        </div>

        {/* 2. Auto-Stop Safety Guardrail Card */}
        <div className="bg-slate-900/75 border border-slate-800 rounded-2xl p-3">
          <div className="flex items-center justify-between mb-2">
            <div className="flex items-center gap-1.5 text-xs font-semibold text-slate-200">
              {ui.guard.enabled ? (
                <ShieldCheck className="w-4 h-4 text-emerald-400" />
              ) : (
                <ShieldAlert className="w-4 h-4 text-slate-500" />
              )}
              <span>自动安全护栏 (Auto-Stop)</span>
            </div>
            <label className="inline-flex items-center gap-1.5 text-[11px] cursor-pointer">
              <input
                type="checkbox"
                checked={ui.guard.enabled}
                onChange={(e) => updateGuard({ enabled: e.target.checked })}
                className="accent-emerald-400 rounded cursor-pointer"
              />
              <span className={ui.guard.enabled ? 'text-emerald-300' : 'text-slate-500'}>
                {ui.guard.enabled ? '已布防' : '已关闭'}
              </span>
            </label>
          </div>

          <div className="grid grid-cols-2 gap-2 text-[11px]">
            <div className="bg-slate-950/70 rounded-lg px-2.5 py-1.5 flex items-center justify-between">
              <span className="text-slate-400">超时急停</span>
              <select
                value={ui.guard.timeout_s}
                onChange={(e) => updateGuard({ timeout_s: Number(e.target.value) })}
                className="bg-transparent font-mono text-slate-200 focus:outline-none cursor-pointer"
              >
                <option className="bg-slate-900" value={20}>20s</option>
                <option className="bg-slate-900" value={30}>30s</option>
                <option className="bg-slate-900" value={45}>45s</option>
                <option className="bg-slate-900" value={65}>65s</option>
                <option className="bg-slate-900" value={90}>90s</option>
              </select>
            </div>
            <div className="bg-slate-950/70 rounded-lg px-2.5 py-1.5 flex items-center justify-between">
              <span className="text-slate-400">前向极限</span>
              <select
                value={ui.guard.min_front_m}
                onChange={(e) => updateGuard({ min_front_m: Number(e.target.value) })}
                className="bg-transparent font-mono text-slate-200 focus:outline-none cursor-pointer"
              >
                <option className="bg-slate-900" value={0.12}>0.12m</option>
                <option className="bg-slate-900" value={0.14}>0.14m</option>
                <option className="bg-slate-900" value={0.18}>0.18m</option>
                <option className="bg-slate-900" value={0.22}>0.22m</option>
              </select>
            </div>
          </div>

          <div className="flex items-center justify-between mt-2 text-[11px] bg-slate-950/70 rounded-lg px-2.5 py-1.5">
            <label className="flex items-center gap-1.5 text-slate-300 cursor-pointer">
              <input
                type="checkbox"
                checked={ui.guard.yaw_limit_enabled}
                onChange={(e) => updateGuard({ yaw_limit_enabled: e.target.checked })}
                className="accent-cyan-400 cursor-pointer"
              />
              <span>直道测偏航保护 (L1短段测试用)</span>
            </label>
            <span className="font-mono text-cyan-300">±{ui.guard.max_yaw_deg}°</span>
          </div>
        </div>

        {/* 3. Streaming Telemetry Sparklines */}
        <TelemetryCharts />
      </div>
    </aside>
  );
};
