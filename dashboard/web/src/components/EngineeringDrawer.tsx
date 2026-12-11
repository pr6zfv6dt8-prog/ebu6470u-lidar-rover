import React, { useState } from 'react';
import {
  ChevronDown,
  ChevronUp,
  ClipboardCheck,
  Cpu,
  Gauge,
  Send,
  Sliders,
  Sparkles,
  Terminal,
} from 'lucide-react';
import { cellToWorld, roverStore, useRoverUi } from '../store/roverStore';

export const EngineeringDrawer: React.FC = () => {
  const ui = useRoverUi();
  const [rawInput, setRawInput] = useState('');
  const [accLevel, setAccLevel] = useState('L1 相邻格直行');
  const [accVerdict, setAccVerdict] = useState('PASS');
  const [accNote, setAccNote] = useState('');
  const [saveFeedback, setSaveFeedback] = useState('');

  const sendRaw = (cmd: string) => {
    if (!cmd.trim()) return;
    roverStore.send({ action: 'raw_cmd', cmd: cmd.trim() });
  };

  const saveAcceptance = async () => {
    try {
      const res = await fetch('/api/acceptance_note', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ level: accLevel, verdict: accVerdict, note: accNote }),
      });
      const data = await res.json();
      if (data.ok) {
        setSaveFeedback('已写入 reports/acceptance_log_2026-12-07.md');
        setAccNote('');
        setTimeout(() => setSaveFeedback(''), 3500);
      }
    } catch {
      setSaveFeedback('保存失败，请检查后端连接');
    }
  };

  const triggerRefOverlay = () => {
    const [sx, sy] = cellToWorld(ui.startCell[0], ui.startCell[1]);
    const [gx, gy] = cellToWorld(ui.goalCell[0], ui.goalCell[1]);
    roverStore.send({
      action: 'compute_reference',
      seed: ui.simSeed,
      sx,
      sy,
      gx,
      gy,
    });
  };

  return (
    <div className="bg-slate-950/95 border-t border-slate-800/90 shrink-0 transition-all">
      {/* Collapsed Header Bar */}
      <div className="h-9 px-4 flex items-center justify-between text-xs">
        <div className="flex items-center gap-2">
          <button
            onClick={() => roverStore.updateUi({ drawerOpen: !ui.drawerOpen })}
            className="flex items-center gap-1.5 font-semibold text-slate-300 hover:text-cyan-300 transition cursor-pointer"
          >
            {ui.drawerOpen ? <ChevronDown className="w-4 h-4" /> : <ChevronUp className="w-4 h-4" />}
            <span>工程与验收工作台</span>
          </button>

          <div className="flex items-center gap-1 ml-3">
            {(
              [
                ['sim', 'C 仿真与轨迹叠底', Cpu],
                ['acceptance', '台架与 L0-L5 验收', ClipboardCheck],
                ['terminal', '串口协议流', Terminal],
              ] as const
            ).map(([key, label, Icon]) => (
              <button
                key={key}
                onClick={() => roverStore.updateUi({ drawerOpen: true, drawerTab: key })}
                className={`flex items-center gap-1 px-2.5 py-1 rounded-lg transition cursor-pointer ${
                  ui.drawerOpen && ui.drawerTab === key
                    ? 'bg-cyan-500/20 text-cyan-300 border border-cyan-500/30'
                    : 'text-slate-400 hover:text-slate-200'
                }`}
              >
                <Icon className="w-3.5 h-3.5" />
                <span>{label}</span>
              </button>
            ))}

            <button
              onClick={() => roverStore.updateUi({ showcaseOpen: !ui.showcaseOpen })}
              className={`flex items-center gap-1 px-2.5 py-1 rounded-lg transition cursor-pointer ml-1 border ${
                ui.showcaseOpen
                  ? 'bg-emerald-500/20 text-emerald-300 border-emerald-400/40 font-semibold'
                  : 'bg-slate-900 text-cyan-300 border-cyan-500/30 hover:bg-slate-800'
              }`}
            >
              <Gauge className="w-3.5 h-3.5" />
              <span>{ui.showcaseOpen ? '收起4项拍摄展示页' : '展开4项拍摄展示页'}</span>
            </button>
          </div>
        </div>

        <div className="flex items-center gap-3.5 font-mono text-[11px] text-slate-400">
          <span>
            STM32建图/规划:{' '}
            <strong className="text-emerald-300">map={ui.latestFrame?.map_occ ?? 0}</strong> /{' '}
            <strong className="text-cyan-300">
              path=
              {typeof ui.latestFrame?.path_len === 'number'
                ? ui.latestFrame.path_len
                : ui.latestFrame?.path?.length ?? 0}
            </strong>
          </span>
          <span>
            故障位:{' '}
            <strong className={(ui.latestFrame?.fs ?? 0) !== 0 ? 'text-rose-400' : 'text-emerald-400'}>
              {ui.latestFrame?.fs_hex ?? '0x00'}
            </strong>
          </span>
          <span>复位源: {ui.latestFrame?.rst ?? '--'}</span>
        </div>
      </div>

      {/* Expanded Drawer Content */}
      {ui.drawerOpen && (
        <div className="h-[168px] border-t border-slate-800/80 px-4 py-3 overflow-y-auto">
          {ui.drawerTab === 'sim' && (
            <div className="grid grid-cols-3 gap-4 h-full items-center">
              <div className="bg-slate-900/70 border border-slate-800 rounded-xl p-3">
                <div className="text-xs font-semibold text-slate-200 mb-2 flex items-center gap-1.5">
                  <Sliders className="w-3.5 h-3.5 text-cyan-400" />
                  <span>迷宫随机种子 & 墙体编辑 (host/sim)</span>
                </div>
                <div className="flex items-center gap-1.5 flex-wrap">
                  {[1, 2, 3, 7, 42].map((s) => (
                    <button
                      key={s}
                      onClick={() => roverStore.send({ action: 'sim_seed', seed: s })}
                      className={`px-2.5 py-1 rounded-lg text-xs font-mono cursor-pointer transition ${
                        ui.simSeed === s
                          ? 'bg-cyan-500 text-slate-950 font-bold'
                          : 'bg-slate-800 text-slate-300 hover:bg-slate-700'
                      }`}
                    >
                      Seed #{s}
                    </button>
                  ))}
                  <button
                    onClick={() => roverStore.updateUi({ wallEditMode: !ui.wallEditMode })}
                    className={`ml-auto px-2.5 py-1 rounded-lg text-xs cursor-pointer transition ${
                      ui.wallEditMode
                        ? 'bg-amber-400 text-slate-950 font-bold'
                        : 'bg-slate-800 text-amber-300 border border-amber-500/30'
                    }`}
                  >
                    {ui.wallEditMode ? '退出改墙' : '点击格线改墙'}
                  </button>
                </div>
              </div>

              <div className="bg-slate-900/70 border border-slate-800 rounded-xl p-3">
                <div className="text-xs font-semibold text-slate-200 mb-2">仿真推进倍速 (基准 50 Hz)</div>
                <div className="flex items-center gap-1.5">
                  {[0.5, 1, 2, 4].map((spd) => (
                    <button
                      key={spd}
                      onClick={() => roverStore.send({ action: 'sim_speed', speed: spd })}
                      className={`flex-1 py-1.5 rounded-lg text-xs font-mono cursor-pointer transition ${
                        ui.simSpeed === spd
                          ? 'bg-indigo-500 text-white font-bold'
                          : 'bg-slate-800 text-slate-300 hover:bg-slate-700'
                      }`}
                    >
                      {spd}x
                    </button>
                  ))}
                </div>
              </div>

              <div className="bg-slate-900/70 border border-slate-800 rounded-xl p-3">
                <div className="text-xs font-semibold text-slate-200 mb-2 flex items-center gap-1.5">
                  <Sparkles className="w-3.5 h-3.5 text-purple-400" />
                  <span>C 仿真参考轨迹叠底对比</span>
                </div>
                <div className="flex items-center gap-2">
                  <button
                    onClick={triggerRefOverlay}
                    className="flex-1 py-1.5 px-3 rounded-lg bg-purple-500/20 hover:bg-purple-500/30 border border-purple-400/40 text-purple-200 text-xs cursor-pointer transition"
                  >
                    生成紫色参考轨迹
                  </button>
                  <button
                    onClick={() => roverStore.send({ action: 'clear_reference' })}
                    className="py-1.5 px-2.5 rounded-lg bg-slate-800 hover:bg-slate-700 text-slate-400 text-xs cursor-pointer"
                  >
                    清除
                  </button>
                </div>
              </div>
            </div>
          )}

          {ui.drawerTab === 'acceptance' && (
            <div className="grid grid-cols-12 gap-4 h-full items-center">
              <div className="col-span-5 bg-slate-900/70 border border-slate-800 rounded-xl p-3">
                <div className="text-xs font-semibold text-slate-200 mb-2">实车诊断与台架快捷指令</div>
                <div className="flex flex-wrap gap-1.5">
                  {[
                    ['I', 'I RTOS/ICP诊断'],
                    ['V', 'V 雷达探针'],
                    ['B', 'B 蓝牙拉图'],
                    ['D', 'D USB全图'],
                    ['?', '? 状态查询'],
                    ['F 0.70', 'F 0.70m 直行'],
                    ['T 90', 'T +90° 左转'],
                    ['T -90', 'T -90° 右转'],
                  ].map(([cmd, label]) => (
                    <button
                      key={cmd}
                      onClick={() => sendRaw(cmd)}
                      className="px-2.5 py-1 rounded-lg bg-slate-800 hover:bg-slate-700 border border-slate-700 text-xs font-mono text-cyan-200 cursor-pointer transition"
                    >
                      {label}
                    </button>
                  ))}
                </div>
              </div>

              <div className="col-span-7 bg-slate-900/70 border border-slate-800 rounded-xl p-3">
                <div className="flex items-center justify-between mb-2">
                  <span className="text-xs font-semibold text-slate-200">L0–L5 阶梯验收一键快照打卡</span>
                  {saveFeedback && <span className="text-[11px] text-emerald-400">{saveFeedback}</span>}
                </div>
                <div className="flex items-center gap-2">
                  <select
                    value={accLevel}
                    onChange={(e) => setAccLevel(e.target.value)}
                    className="bg-slate-950 border border-slate-700 rounded-lg px-2 py-1.5 text-xs text-slate-200"
                  >
                    <option>L0 台架直行 F 0.70</option>
                    <option>L1 相邻格直行</option>
                    <option>L2 两格直道</option>
                    <option>L3 90° 单弯导航</option>
                    <option>L4 对角探索去程</option>
                    <option>L5 保留地图回程</option>
                  </select>
                  <select
                    value={accVerdict}
                    onChange={(e) => setAccVerdict(e.target.value)}
                    className="bg-slate-950 border border-slate-700 rounded-lg px-2 py-1.5 text-xs text-slate-200"
                  >
                    <option value="PASS">PASS 通过</option>
                    <option value="FAIL">FAIL 未过</option>
                  </select>
                  <input
                    type="text"
                    value={accNote}
                    onChange={(e) => setAccNote(e.target.value)}
                    placeholder="输入现场格位/朝向备注（如：停在(0,4)格心，未碰墙）"
                    className="flex-1 bg-slate-950 border border-slate-700 rounded-lg px-2.5 py-1.5 text-xs text-slate-200 focus:outline-none focus:border-cyan-500"
                  />
                  <button
                    onClick={saveAcceptance}
                    className="px-3 py-1.5 rounded-lg bg-emerald-500 hover:bg-emerald-400 text-slate-950 font-bold text-xs cursor-pointer shrink-0"
                  >
                    记录快照
                  </button>
                </div>
              </div>
            </div>
          )}

          {ui.drawerTab === 'terminal' && (
            <div className="flex flex-col h-full gap-2">
              <div className="flex-1 bg-slate-950 border border-slate-800 rounded-lg p-2 overflow-y-auto font-mono text-[11px] space-y-0.5">
                {roverStore.terminalLines.length === 0 ? (
                  <div className="text-slate-500">暂无串口收发记录...</div>
                ) : (
                  roverStore.terminalLines.slice(-40).map((item, idx) => (
                    <div key={idx} className="flex gap-2">
                      <span className="text-slate-600">{item.ts}</span>
                      <span className={item.dir === 'tx' ? 'text-amber-400 font-bold' : 'text-cyan-400'}>
                        {item.dir === 'tx' ? 'TX >' : 'RX <'}
                      </span>
                      <span
                        className={
                          item.line.startsWith('RTOS ')
                            ? 'text-emerald-300 font-semibold break-all'
                            : item.line.includes('icpa=')
                              ? 'text-cyan-100 break-all'
                              : 'text-slate-300 break-all'
                        }
                      >
                        {item.line}
                      </span>
                    </div>
                  ))
                )}
              </div>
              <form
                onSubmit={(e) => {
                  e.preventDefault();
                  sendRaw(rawInput);
                  setRawInput('');
                }}
                className="flex gap-2"
              >
                <input
                  type="text"
                  value={rawInput}
                  onChange={(e) => setRawInput(e.target.value)}
                  placeholder="发送原始串口命令（如 I / S 0.35 0.35 / V / B / ?），单条发送勿用 | 连发"
                  className="flex-1 bg-slate-900 border border-slate-700 rounded-lg px-3 py-1 text-xs font-mono text-slate-100 focus:outline-none focus:border-cyan-500"
                />
                <button
                  type="button"
                  onClick={() => sendRaw('I')}
                  className="px-2.5 py-1 rounded-lg bg-emerald-500/20 hover:bg-emerald-500/30 border border-emerald-500/40 text-emerald-300 font-mono font-bold text-xs cursor-pointer shrink-0"
                >
                  发 I (RTOS)
                </button>
                <button
                  type="submit"
                  className="px-3 py-1 rounded-lg bg-cyan-500 hover:bg-cyan-400 text-slate-950 font-bold text-xs flex items-center gap-1 cursor-pointer"
                >
                  <Send className="w-3 h-3" /> 发送
                </button>
              </form>
            </div>
          )}
        </div>
      )}
    </div>
  );
};
