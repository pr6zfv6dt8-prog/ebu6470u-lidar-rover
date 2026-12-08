import React from 'react';
import { Award, Camera, CheckCircle2, Play, RotateCcw, X } from 'lucide-react';
import { CELL_M, cellToWorld, roverStore, useRoverUi } from '../store/roverStore';

export const StageHudOverlay: React.FC = () => {
  const ui = useRoverUi();
  const frame = ui.latestFrame;
  const pose = frame ? frame.true_pose || frame.pose : [0.35, 0.35, 0];
  const curRow = Math.max(0, Math.min(4, Math.floor(pose[0] / CELL_M)));
  const curCol = Math.max(0, Math.min(4, Math.floor(pose[1] / CELL_M)));
  const m = ui.metrics;
  const summary = ui.completionSummary;

  const launchReturnRun = () => {
    const prevStart = summary ? summary.startCell : ui.startCell;
    const prevGoal = summary ? summary.goalCell : ui.goalCell;
    roverStore.updateUi({
      startCell: prevGoal,
      goalCell: prevStart,
      completionSummary: null,
      guardAlert: null,
    });
    const [sx, sy] = cellToWorld(prevGoal[0], prevGoal[1]);
    const [gx, gy] = cellToWorld(prevStart[0], prevStart[1]);
    roverStore.send({
      action: 'dispatch_mission',
      sx,
      sy,
      gx,
      gy,
      retain_map: true,
    });
  };

  const quickZenLaunch = () => {
    const [sx, sy] = cellToWorld(ui.startCell[0], ui.startCell[1]);
    const [gx, gy] = cellToWorld(ui.goalCell[0], ui.goalCell[1]);
    roverStore.updateUi({ completionSummary: null, guardAlert: null });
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

  return (
    <>
      {/* Top KPI Telemetry Ribbon */}
      <div className="absolute top-3 left-3 z-20 flex items-center gap-2 flex-wrap pointer-events-auto">
        <div className="bg-slate-950/85 backdrop-blur-md border border-slate-800/90 rounded-xl px-3.5 py-1.5 shadow-2xl flex items-center gap-3.5 text-xs">
          <div className="flex items-center gap-1.5">
            <span className="text-slate-400">格位</span>
            <span className="font-mono font-bold text-cyan-300 text-sm">
              ({curRow},{curCol})
            </span>
            <span className="font-mono text-[11px] text-slate-300 ml-1">
              ({pose[0].toFixed(2)}, {pose[1].toFixed(2)}m, {((pose[2] * 180) / Math.PI).toFixed(0)}°)
            </span>
          </div>

          <span className="text-slate-700">|</span>

          <div className="flex items-center gap-1">
            <span className="text-slate-400">去程</span>
            <span className="font-mono font-semibold text-cyan-300">
              {m.exitTimeS > 0 ? `${m.exitTimeS.toFixed(1)}s` : '--'}
            </span>
          </div>

          <div className="flex items-center gap-1">
            <span className="text-slate-400">回程</span>
            <span className="font-mono font-semibold text-amber-300">
              {m.returnTimeS > 0 ? `${m.returnTimeS.toFixed(1)}s` : '--'}
            </span>
          </div>

          <div className="flex items-center gap-1">
            <span className="text-slate-400">总计</span>
            <span className="font-mono font-semibold text-slate-100">{m.elapsedS.toFixed(1)}s</span>
          </div>

          <div className="flex items-center gap-1">
            <span className="text-slate-400">里程</span>
            <span className="font-mono font-semibold text-emerald-300">{m.distanceM.toFixed(2)}m</span>
          </div>

          <div className="flex items-center gap-1.5">
            <span className="text-slate-400">探索率</span>
            <div className="w-14 h-2 bg-slate-800 rounded-full overflow-hidden">
              <div
                className="h-full bg-gradient-to-r from-cyan-400 to-emerald-400 transition-all duration-300"
                style={{ width: `${Math.min(100, m.exploredPct)}%` }}
              />
            </div>
            <span className="font-mono font-semibold text-cyan-300">{m.exploredPct.toFixed(1)}%</span>
          </div>

          <div className="flex items-center gap-1">
            <span className="text-slate-400">车速</span>
            <span className="font-mono text-sky-300">{m.speedMps.toFixed(2)}m/s</span>
          </div>
        </div>

        {/* Zen Mode Floating Quick Launch Pill */}
        {ui.zenMode && ui.mode !== 'replay' && (
          <div className="bg-slate-950/90 backdrop-blur-md border border-cyan-500/35 rounded-xl p-1 flex items-center gap-1.5 shadow-xl text-xs">
            <span className="px-2 font-mono text-slate-300">
              ({ui.startCell.join(',')})→({ui.goalCell.join(',')})
            </span>
            <button
              onClick={quickZenLaunch}
              className="flex items-center gap-1 px-2.5 py-1 rounded-lg bg-cyan-500 hover:bg-cyan-400 text-slate-950 font-bold cursor-pointer"
            >
              <Play className="w-3 h-3 fill-current" /> 出发
            </button>
            <button
              onClick={launchReturnRun}
              className="flex items-center gap-1 px-2.5 py-1 rounded-lg bg-slate-800 hover:bg-slate-700 text-amber-300 font-semibold cursor-pointer"
            >
              <RotateCcw className="w-3 h-3" /> 返程
            </button>
          </div>
        )}
      </div>

      {/* Arrival DONE Settlement Card */}
      {summary && (
        <div className="absolute bottom-14 left-1/2 -translate-x-1/2 z-30 bg-slate-950/92 backdrop-blur-xl border border-emerald-400/50 rounded-2xl px-5 py-3.5 shadow-2xl shadow-emerald-950/50 min-w-[440px] max-w-[92%]">
          <div className="flex items-center justify-between gap-4 mb-2">
            <div className="flex items-center gap-2">
              <CheckCircle2 className="w-5 h-5 text-emerald-400 shrink-0" />
              <div>
                <div className="text-sm font-bold text-slate-100">
                  自主导航抵达目标 · ({summary.startCell.join(',')}) → ({summary.goalCell.join(',')})
                </div>
                <div className="text-[11px] font-mono text-slate-400">
                  停稳位姿 ({summary.finalPose[0].toFixed(2)}m, {summary.finalPose[1].toFixed(2)}m,{' '}
                  {((summary.finalPose[2] * 180) / Math.PI).toFixed(1)}°)
                </div>
              </div>
            </div>

            <div className="flex items-center gap-2">
              {summary.collisions === 0 && (
                <span className="flex items-center gap-1 px-2.5 py-0.5 rounded-full bg-emerald-500/20 border border-emerald-400/40 text-emerald-300 text-[11px] font-semibold">
                  <Award className="w-3.5 h-3.5" /> 零碰撞通过
                </span>
              )}
              <button
                onClick={() => roverStore.updateUi({ completionSummary: null })}
                className="p-1 text-slate-400 hover:text-slate-200 cursor-pointer"
                title="关闭结算卡"
              >
                <X className="w-4 h-4" />
              </button>
            </div>
          </div>

          <div className="grid grid-cols-5 gap-2 my-2.5 text-center font-mono">
            <div className="bg-slate-900/90 rounded-xl py-1.5 px-2">
              <div className="text-[10px] text-slate-400">去程耗时</div>
              <div className="text-sm font-bold text-cyan-300">
                {summary.exitTimeS > 0 ? `${summary.exitTimeS.toFixed(1)} s` : '--'}
              </div>
            </div>
            <div className="bg-slate-900/90 rounded-xl py-1.5 px-2">
              <div className="text-[10px] text-slate-400">回程耗时</div>
              <div className="text-sm font-bold text-amber-300">
                {summary.returnTimeS > 0 ? `${summary.returnTimeS.toFixed(1)} s` : '--'}
              </div>
            </div>
            <div className="bg-slate-900/90 rounded-xl py-1.5 px-2">
              <div className="text-[10px] text-slate-400">往返总计</div>
              <div className="text-sm font-bold text-slate-100">{summary.elapsedS.toFixed(1)} s</div>
            </div>
            <div className="bg-slate-900/90 rounded-xl py-1.5 px-2">
              <div className="text-[10px] text-slate-400">行驶里程</div>
              <div className="text-sm font-bold text-emerald-300">{summary.distanceM.toFixed(2)} m</div>
            </div>
            <div className="bg-slate-900/90 rounded-xl py-1.5 px-2">
              <div className="text-[10px] text-slate-400">探索率</div>
              <div className="text-sm font-bold text-sky-300">{summary.exploredPct.toFixed(1)}%</div>
            </div>
          </div>

          <div className="flex items-center justify-end gap-2 mt-2">
            <button
              onClick={() => roverStore.exportScreenshotPng()}
              className="flex items-center gap-1.5 px-3 py-1.5 rounded-xl bg-slate-800 hover:bg-slate-700 text-slate-200 text-xs font-medium cursor-pointer transition"
            >
              <Camera className="w-3.5 h-3.5 text-cyan-400" /> 导出报告截图
            </button>
            {ui.mode !== 'replay' && (
              <button
                onClick={launchReturnRun}
                className="flex items-center gap-1.5 px-3.5 py-1.5 rounded-xl bg-gradient-to-r from-amber-400 to-orange-400 hover:from-amber-300 hover:to-orange-300 text-slate-950 text-xs font-bold cursor-pointer transition"
              >
                <RotateCcw className="w-3.5 h-3.5" /> 保留地图一键返程 (E→G)
              </button>
            )}
          </div>
        </div>
      )}
    </>
  );
};
