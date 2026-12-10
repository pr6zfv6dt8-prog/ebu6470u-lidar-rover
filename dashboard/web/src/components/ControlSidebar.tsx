import React from 'react';
import { ArrowLeftRight, BookmarkCheck, Navigation, Play, RotateCcw, ShieldAlert, ShieldCheck } from 'lucide-react';
import { cellToWorld, roverStore, useRoverUi } from '../store/roverStore';
import { TelemetryCharts } from './TelemetryCharts';

const CLASSIC_PRESETS: { label: string; start: [number, number]; goal: [number, number]; desc: string }[] = [
  { label: '对角探索 (0,0)→(4,4)', start: [0, 0], goal: [4, 4], desc: '左下 (0,0) → 右上 (4,4) 全场对角建图验收路线' },
  { label: '死胡同绕行 (1,4)→(3,2)', start: [1, 4], goal: [3, 2], desc: '含死胡同与多弯走廊（经典 22.55s 验收路线）' },
  { label: '隔墙绕行 (3,3)→(3,2)', start: [3, 3], goal: [3, 2], desc: '一墙之隔绕行 10 格，考验反向 Flood-Fill' },
  { label: '反斜对角 (0,4)→(4,0)', start: [0, 4], goal: [4, 0], desc: '左上 (0,4) → 右下 (4,0) 穿越西侧未知深水区' },
  { label: '相邻格直行 (0,0)→(1,0)', start: [0, 0], goal: [1, 0], desc: 'L1 70cm 短段航向闭环基准测试' },
  { label: '中轴穿行 (2,0)→(2,4)', start: [2, 0], goal: [2, 4], desc: '正南 → 正北中路纵深多岔口探索测试' },
];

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

  const applyPreset = (start: [number, number], goal: [number, number]) => {
    roverStore.updateUi({ startCell: start, goalCell: goal });
  };

  const benchActive = (ui.latestFrame?.bench_duty ?? -1) >= 0;

  const launchFresh = () => {
    roverStore.updateUi({ guardAlert: null, completionSummary: null });
    roverStore.send({
      action: 'dispatch_mission',
      sx,
      sy,
      gx,
      gy,
      start_theta_deg: ui.startHeadingDeg,
      retain_map: false,
      auto_return: ui.autoReturnOnDone,
    });
  };

  const launchRetain = () => {
    roverStore.updateUi({ guardAlert: null, completionSummary: null });
    roverStore.send({
      action: 'dispatch_mission',
      sx,
      sy,
      gx,
      gy,
      retain_map: true,
      auto_return: false,
    });
  };

  const updateGuard = (patch: Record<string, unknown>) => {
    roverStore.send({ action: 'update_guard', ...patch });
  };

  const hs = ui.handshake;

  return (
    <aside className="w-[356px] shrink-0 h-full bg-slate-950/90 border-l border-slate-800/80 flex flex-col justify-between p-3.5 overflow-y-auto gap-3">
      <div className="flex flex-col gap-3">
        {/* 1. Mission Dispatch Card + Classic Route Presets */}
        <div className="bg-slate-900/75 border border-slate-800 rounded-2xl p-3.5 shadow-lg">
          <div className="flex items-center justify-between mb-2">
            <div className="flex items-center gap-1.5 text-xs font-semibold text-slate-200">
              <Navigation className="w-3.5 h-3.5 text-cyan-400" />
              <span>A* 迷宫导航发射台</span>
            </div>
            <button
              onClick={swapStartGoal}
              title="互换起点与终点（一键切换返程目标）"
              className="flex items-center gap-1 text-[11px] px-2 py-0.5 rounded-lg bg-slate-800 hover:bg-slate-700 text-amber-300 transition cursor-pointer"
            >
              <ArrowLeftRight className="w-3 h-3" /> 互换返程
            </button>
          </div>

          {/* 1-Click Showcase Route Presets */}
          <div className="mb-2.5">
            <div className="text-[10px] text-slate-400 mb-1 flex items-center gap-1">
              <BookmarkCheck className="w-3 h-3 text-cyan-400" />
              <span>答辩与验收经典路线一键预设</span>
            </div>
            <div className="grid grid-cols-2 gap-1.5">
              {CLASSIC_PRESETS.map((p) => {
                const active =
                  ui.startCell[0] === p.start[0] &&
                  ui.startCell[1] === p.start[1] &&
                  ui.goalCell[0] === p.goal[0] &&
                  ui.goalCell[1] === p.goal[1];
                return (
                  <button
                    key={p.label}
                    onClick={() => applyPreset(p.start, p.goal)}
                    title={p.desc}
                    className={`text-left px-2 py-1 rounded-lg text-[11px] font-mono transition cursor-pointer truncate border ${
                      active
                        ? 'bg-cyan-500/20 border-cyan-400/50 text-cyan-200 font-semibold'
                        : 'bg-slate-950/70 border-slate-800/80 text-slate-300 hover:border-slate-700'
                    }`}
                  >
                    {p.label}
                  </button>
                );
              })}
            </div>
          </div>

          <div className="grid grid-cols-2 gap-2 mb-3">
            <div className="bg-slate-950/80 border border-emerald-500/30 rounded-xl px-2.5 py-1.5">
              <div className="flex items-center justify-between text-[10px] text-emerald-400 font-medium mb-1">
                <span>起点 START (S)</span>
                <span className="font-mono text-slate-400">
                  {sx.toFixed(2)},{sy.toFixed(2)}
                </span>
              </div>
              <div className="flex items-center gap-1 font-mono text-xs text-slate-100">
                <span className="text-[10px] text-slate-400">X</span>
                <select
                  aria-label="起点X(东)"
                  value={ui.startCell[0]}
                  onChange={(e) =>
                    roverStore.updateUi({ startCell: [Number(e.target.value), ui.startCell[1]] })
                  }
                  className="bg-slate-900 border border-emerald-500/40 rounded px-1 py-0.5 font-bold text-emerald-200 focus:outline-none cursor-pointer"
                >
                  {[0, 1, 2, 3, 4].map((x) => (
                    <option key={x} className="bg-slate-900" value={x}>
                      {x}
                    </option>
                  ))}
                </select>
                <span className="text-[10px] text-slate-400 ml-0.5">Y</span>
                <select
                  aria-label="起点Y(北)"
                  value={ui.startCell[1]}
                  onChange={(e) =>
                    roverStore.updateUi({ startCell: [ui.startCell[0], Number(e.target.value)] })
                  }
                  className="bg-slate-900 border border-emerald-500/40 rounded px-1 py-0.5 font-bold text-emerald-200 focus:outline-none cursor-pointer"
                >
                  {[0, 1, 2, 3, 4].map((y) => (
                    <option key={y} className="bg-slate-900" value={y}>
                      {y}
                    </option>
                  ))}
                </select>
              </div>
            </div>
            <div className="bg-slate-950/80 border border-amber-500/30 rounded-xl px-2.5 py-1.5">
              <div className="flex items-center justify-between text-[10px] text-amber-400 font-medium mb-1">
                <span>终点 GOAL (E)</span>
                <span className="font-mono text-slate-400">
                  {gx.toFixed(2)},{gy.toFixed(2)}
                </span>
              </div>
              <div className="flex items-center gap-1 font-mono text-xs text-slate-100">
                <span className="text-[10px] text-slate-400">X</span>
                <select
                  aria-label="终点X(东)"
                  value={ui.goalCell[0]}
                  onChange={(e) =>
                    roverStore.updateUi({ goalCell: [Number(e.target.value), ui.goalCell[1]] })
                  }
                  className="bg-slate-900 border border-amber-500/40 rounded px-1 py-0.5 font-bold text-amber-200 focus:outline-none cursor-pointer"
                >
                  {[0, 1, 2, 3, 4].map((x) => (
                    <option key={x} className="bg-slate-900" value={x}>
                      {x}
                    </option>
                  ))}
                </select>
                <span className="text-[10px] text-slate-400 ml-0.5">Y</span>
                <select
                  aria-label="终点Y(北)"
                  value={ui.goalCell[1]}
                  onChange={(e) =>
                    roverStore.updateUi({ goalCell: [ui.goalCell[0], Number(e.target.value)] })
                  }
                  className="bg-slate-900 border border-amber-500/40 rounded px-1 py-0.5 font-bold text-amber-200 focus:outline-none cursor-pointer"
                >
                  {[0, 1, 2, 3, 4].map((y) => (
                    <option key={y} className="bg-slate-900" value={y}>
                      {y}
                    </option>
                  ))}
                </select>
              </div>
            </div>
          </div>

          {/* Initial Heading Selector (S x y [deg]) */}
          <div className="mb-2.5 bg-slate-950/75 border border-emerald-500/25 rounded-xl px-2.5 py-1.5">
            <div className="flex items-center justify-between text-[10px] mb-1">
              <span className="text-emerald-400 font-medium">起点摆车朝向 (S 初始航向)</span>
              <span className="font-mono text-slate-400">{ui.startHeadingDeg}°</span>
            </div>
            <div className="grid grid-cols-4 gap-1 font-mono text-[11px]">
              {(
                [
                  { deg: 0, label: '东 →' },
                  { deg: 90, label: '北 ↑' },
                  { deg: 180, label: '西 ←' },
                  { deg: -90, label: '南 ↓' },
                ] as const
              ).map((opt) => {
                const active = ui.startHeadingDeg === opt.deg;
                return (
                  <button
                    key={opt.deg}
                    type="button"
                    onClick={() => roverStore.updateUi({ startHeadingDeg: opt.deg })}
                    className={`py-1 rounded-lg border transition cursor-pointer ${
                      active
                        ? 'bg-emerald-500/25 border-emerald-400/60 text-emerald-200 font-bold'
                        : 'bg-slate-900/80 border-slate-800 text-slate-300 hover:border-slate-700'
                    }`}
                  >
                    {opt.label}
                  </button>
                );
              })}
            </div>
          </div>

          {ui.mode === 'live' && !ui.startSetSinceConnect && (
            <div className="mb-2.5 text-[11px] bg-amber-500/10 border border-amber-500/30 text-amber-200 rounded-lg px-2.5 py-1.5">
              提示：重摆车或刚连蓝牙后，请先点「全新出发」发 S 对齐航向。
            </div>
          )}

          <div className="mb-2.5 flex items-center justify-between text-[11px] bg-slate-950/75 border border-cyan-500/25 rounded-lg px-2.5 py-1.5">
            <label className="flex items-center gap-1.5 text-cyan-200 cursor-pointer">
              <input
                type="checkbox"
                checked={ui.autoReturnOnDone}
                onChange={(e) =>
                  roverStore.send({ action: 'update_live_options', auto_return_on_done: e.target.checked })
                }
                className="accent-cyan-400 cursor-pointer"
              />
              <span>去程到站后自动保留地图返程</span>
            </label>
            {ui.legLabel === 'return' ? (
              <span className="font-mono text-[10px] px-1.5 py-0.5 rounded bg-amber-500/20 text-amber-300 border border-amber-400/40">
                返程中
              </span>
            ) : (
              <span className="font-mono text-[10px] text-cyan-400">E→G</span>
            )}
          </div>

          <div className="grid grid-cols-2 gap-2">
            <button
              disabled={ui.mode === 'replay' || benchActive}
              onClick={launchFresh}
              className="flex items-center justify-center gap-1.5 py-2.5 px-2 rounded-xl bg-gradient-to-r from-cyan-500 to-sky-600 hover:from-cyan-400 hover:to-sky-500 disabled:opacity-40 text-slate-950 font-bold text-xs shadow-lg shadow-cyan-500/20 transition cursor-pointer"
            >
              <Play className="w-3.5 h-3.5 fill-current" />
              {ui.autoReturnOnDone ? '全新往返 S→E→G→返' : '全新出发 S→E→G'}
            </button>
            <button
              disabled={ui.mode === 'replay' || benchActive}
              onClick={launchRetain}
              className="flex items-center justify-center gap-1.5 py-2.5 px-2 rounded-xl bg-slate-800 hover:bg-slate-700 border border-amber-500/40 disabled:opacity-40 text-amber-300 font-semibold text-xs transition cursor-pointer"
            >
              <RotateCcw className="w-3.5 h-3.5" />
              保留地图 E→G
            </button>
          </div>

          {/* Live Outbound / Return / Total Timing Strip (from STM32 et/rt) */}
          <div className="mt-2.5 grid grid-cols-3 gap-1.5 text-center font-mono">
            <div className="bg-slate-950/80 border border-cyan-500/25 rounded-lg py-1 px-1.5">
              <div className="text-[10px] text-slate-400">去程秒数</div>
              <div className="text-xs font-bold text-cyan-300">
                {ui.metrics.exitTimeS > 0 ? `${ui.metrics.exitTimeS.toFixed(1)} s` : '--'}
              </div>
            </div>
            <div className="bg-slate-950/80 border border-amber-500/25 rounded-lg py-1 px-1.5">
              <div className="text-[10px] text-slate-400">回程秒数</div>
              <div className="text-xs font-bold text-amber-300">
                {ui.metrics.returnTimeS > 0 ? `${ui.metrics.returnTimeS.toFixed(1)} s` : '--'}
              </div>
            </div>
            <div className="bg-slate-950/80 border border-slate-700/70 rounded-lg py-1 px-1.5">
              <div className="text-[10px] text-slate-400">往返总计</div>
              <div className="text-xs font-bold text-slate-100">
                {ui.metrics.elapsedS > 0 ? `${ui.metrics.elapsedS.toFixed(1)} s` : '--'}
              </div>
            </div>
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
              <span>直道偏航保护 (L1短段测试用)</span>
            </label>
            <span className="font-mono text-cyan-300">±{ui.guard.max_yaw_deg}°</span>
          </div>

          {ui.mode === 'live' && (
            <div className="mt-2 pt-2 border-t border-slate-800/80 flex flex-col gap-1.5 text-[11px]">
              <label className="flex items-center justify-between text-slate-300 cursor-pointer">
                <span>到站自动拉图 (DONE 后发 B/D)</span>
                <input
                  type="checkbox"
                  checked={ui.autoMapOnDone}
                  onChange={(e) =>
                    roverStore.send({ action: 'update_live_options', auto_map_on_done: e.target.checked })
                  }
                  className="accent-emerald-400 cursor-pointer"
                />
              </label>
              <label className="flex items-center justify-between text-slate-400 cursor-pointer" title="9600波特率下每帧约占2.5s，默认关闭以免挤占遥测">
                <span>行驶中每 10s 自动发 B 刷墙</span>
                <input
                  type="checkbox"
                  checked={ui.autoMapLivePoll}
                  onChange={(e) =>
                    roverStore.send({ action: 'update_live_options', auto_map_live_poll: e.target.checked })
                  }
                  className="accent-amber-400 cursor-pointer"
                />
              </label>
            </div>
          )}
        </div>

        {/* 3. Streaming Telemetry Sparklines */}
        <TelemetryCharts />
      </div>
    </aside>
  );
};
