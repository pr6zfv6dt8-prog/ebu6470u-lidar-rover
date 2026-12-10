import React, { useEffect, useRef, useState } from 'react';
import {
  Activity,
  ChevronDown,
  Gauge,
  Map as MapIcon,
  Maximize2,
  Minimize2,
  RefreshCw,
  ShieldAlert,
  Sliders,
} from 'lucide-react';
import {
  ARENA_M,
  MAP_H,
  MAP_OX,
  MAP_OY,
  MAP_RES,
  MAP_W,
  TelemetrySample,
  decodeFaultBits,
  roverStore,
  useRoverUi,
} from '../store/roverStore';

type WheelFilter = 'all' | 'left' | 'right';

function prepCanvas(c: HTMLCanvasElement | null): {
  ctx: CanvasRenderingContext2D;
  w: number;
  h: number;
} | null {
  if (!c) return null;
  const dpr = window.devicePixelRatio || 1;
  const w = Math.max(120, c.clientWidth || 300);
  const h = Math.max(60, c.clientHeight || 120);
  if (c.width !== Math.floor(w * dpr) || c.height !== Math.floor(h * dpr)) {
    c.width = Math.floor(w * dpr);
    c.height = Math.floor(h * dpr);
  }
  const ctx = c.getContext('2d');
  if (!ctx) return null;
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  return { ctx, w, h };
}

function drawMiniMap(
  c: HTMLCanvasElement | null,
  grid: Uint8Array,
  wallColor: string,
  freeColor: string,
  pose: [number, number, number] | null,
  path: [number, number][] | undefined
) {
  const ready = prepCanvas(c);
  if (!ready) return;
  const { ctx, w, h } = ready;

  ctx.fillStyle = '#050911';
  ctx.fillRect(0, 0, w, h);

  const pad = 8;
  const size = Math.max(40, Math.min(w - pad * 2, h - pad * 2));
  const ox = (w - size) * 0.5;
  const oy = (h - size) * 0.5;
  const viewMin = -0.15;
  const viewMax = 3.65;
  const scale = size / (viewMax - viewMin);
  const toPx = (wx: number, wy: number): [number, number] => [
    ox + (wx - viewMin) * scale,
    oy + (viewMax - wy) * scale,
  ];

  const cellPx = Math.max(1.2, MAP_RES * scale);
  let drawnCells = 0;
  for (let gy = 0; gy < MAP_H; gy++) {
    const wy = MAP_OY + (gy + 1) * MAP_RES;
    if (wy < viewMin || wy - MAP_RES > viewMax) continue;
    for (let gx = 0; gx < MAP_W; gx++) {
      const v = grid[gy * MAP_W + gx];
      if (v === 0) continue;
      drawnCells++;
      const wx = MAP_OX + gx * MAP_RES;
      if (wx < viewMin || wx + MAP_RES > viewMax) continue;
      const [px, py] = toPx(wx, wy);
      ctx.fillStyle = v === 3 ? wallColor : freeColor;
      ctx.fillRect(px, py, cellPx + 0.35, cellPx + 0.35);
    }
  }

  // 5x5 Arena grid lines
  const [ax0, ay0] = toPx(0, ARENA_M);
  const arenaPx = ARENA_M * scale;
  ctx.strokeStyle = 'rgba(148, 163, 184, 0.25)';
  ctx.lineWidth = 1;
  ctx.strokeRect(ax0, ay0, arenaPx, arenaPx);
  for (let i = 1; i < 5; i++) {
    const m = i * 0.7;
    const [vx, vyT] = toPx(m, ARENA_M);
    const [, vyB] = toPx(m, 0);
    ctx.strokeStyle = 'rgba(148, 163, 184, 0.11)';
    ctx.beginPath();
    ctx.moveTo(vx, vyT);
    ctx.lineTo(vx, vyB);
    ctx.stroke();
    const [hxL, hy] = toPx(0, m);
    const [hxR] = toPx(ARENA_M, m);
    ctx.beginPath();
    ctx.moveTo(hxL, hy);
    ctx.lineTo(hxR, hy);
    ctx.stroke();
  }

  // Optional A* planned path overlay
  if (path && path.length > 1) {
    ctx.strokeStyle = 'rgba(56, 189, 248, 0.85)';
    ctx.lineWidth = 1.6;
    ctx.beginPath();
    path.forEach((pt, idx) => {
      const [px, py] = toPx(pt[0], pt[1]);
      if (idx === 0) ctx.moveTo(px, py);
      else ctx.lineTo(px, py);
    });
    ctx.stroke();
  }

  // Rover pose marker
  if (pose) {
    const [rx, ry] = toPx(pose[0], pose[1]);
    ctx.fillStyle = '#34d399';
    ctx.beginPath();
    ctx.arc(rx, ry, 3.2, 0, Math.PI * 2);
    ctx.fill();
  }

  if (drawnCells === 0) {
    ctx.fillStyle = 'rgba(148, 163, 184, 0.55)';
    ctx.font = '11px ui-sans-serif, system-ui, sans-serif';
    ctx.textAlign = 'center';
    ctx.fillText('等待该来源地图数据...', w * 0.5, h * 0.5 + 4);
  }
}

function drawWheelCompareChart(
  c: HTMLCanvasElement | null,
  samples: TelemetrySample[],
  filter: WheelFilter
) {
  const ready = prepCanvas(c);
  if (!ready) return;
  const { ctx, w, h } = ready;

  const padL = 38;
  const padR = 10;
  const padT = 10;
  const padB = 18;
  const pw = Math.max(40, w - padL - padR);
  const ph = Math.max(30, h - padT - padB);

  let maxAbs = 0.65;
  for (const s of samples) {
    maxAbs = Math.max(
      maxAbs,
      Math.abs(s.vTargetL),
      Math.abs(s.vTargetR),
      Math.abs(s.vMeasL),
      Math.abs(s.vMeasR)
    );
  }
  maxAbs = Math.min(1.0, Math.ceil(maxAbs * 10) / 10);

  const yOf = (v: number) => {
    const clamped = Math.max(-maxAbs, Math.min(maxAbs, v));
    return padT + ph * 0.5 - (clamped / maxAbs) * (ph * 0.46);
  };

  // Horizontal velocity grid lines (m/s)
  ctx.font = '10px ui-monospace, Consolas, monospace';
  ctx.textAlign = 'right';
  for (const tick of [maxAbs, maxAbs * 0.5, 0, -maxAbs * 0.5, -maxAbs]) {
    const y = yOf(tick);
    ctx.strokeStyle = tick === 0 ? 'rgba(148, 163, 184, 0.32)' : 'rgba(148, 163, 184, 0.12)';
    ctx.lineWidth = tick === 0 ? 1.1 : 1;
    ctx.beginPath();
    ctx.moveTo(padL, y);
    ctx.lineTo(w - padR, y);
    ctx.stroke();

    ctx.fillStyle = 'rgba(148, 163, 184, 0.72)';
    ctx.fillText(`${tick >= 0 ? '+' : ''}${tick.toFixed(2)}`, padL - 4, y + 3);
  }

  if (samples.length < 2) {
    ctx.fillStyle = 'rgba(148, 163, 184, 0.55)';
    ctx.textAlign = 'center';
    ctx.fillText('等待遥测帧绘制轮速对比曲线 (单位: m/s)...', padL + pw * 0.5, padT + ph * 0.5);
    return;
  }

  const t0 = samples[0].t;
  const t1 = samples[samples.length - 1].t;
  const xOf = (i: number) => padL + (i / Math.max(1, samples.length - 1)) * pw;

  // Time axis labels
  ctx.fillStyle = 'rgba(148, 163, 184, 0.68)';
  ctx.textAlign = 'left';
  ctx.fillText(`t=${t0.toFixed(1)}s`, padL, h - 4);
  ctx.textAlign = 'right';
  ctx.fillText(`t=${t1.toFixed(1)}s (同一时间轴 · m/s)`, w - padR, h - 4);

  const plotCurve = (
    pick: (s: TelemetrySample) => number,
    color: string,
    dashed: boolean,
    width: number
  ) => {
    ctx.save();
    ctx.strokeStyle = color;
    ctx.lineWidth = width;
    if (dashed) ctx.setLineDash([5, 3]);
    ctx.beginPath();
    samples.forEach((s, i) => {
      const x = xOf(i);
      const y = yOf(pick(s));
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    });
    ctx.stroke();
    ctx.restore();
  };

  if (filter === 'all' || filter === 'left') {
    plotCurve((s) => s.vTargetL, 'rgba(34, 211, 238, 0.88)', true, 1.5);
    plotCurve((s) => s.vMeasL, '#06b6d4', false, 2.1);
  }
  if (filter === 'all' || filter === 'right') {
    plotCurve((s) => s.vTargetR, 'rgba(251, 191, 36, 0.88)', true, 1.5);
    plotCurve((s) => s.vMeasR, '#f59e0b', false, 2.1);
  }
}

function drawFaultStopTimeline(c: HTMLCanvasElement | null, samples: TelemetrySample[]) {
  const ready = prepCanvas(c);
  if (!ready) return;
  const { ctx, w, h } = ready;

  const padL = 74;
  const padR = 10;
  const padT = 6;
  const padB = 16;
  const pw = Math.max(40, w - padL - padR);
  const availH = Math.max(60, h - padT - padB);
  const gap = 5;
  const trackH = (availH - gap * 3) / 4;

  const tracks = [
    { title: '雷达计数', sub: 'lid_scans', y0: padT },
    { title: '故障报码', sub: 'fs 十六进制', y0: padT + (trackH + gap) * 1 },
    { title: '运行状态', sub: 'run (1→0)', y0: padT + (trackH + gap) * 2 },
    { title: '双轮实测', sub: 'v_L/R (m/s)', y0: padT + (trackH + gap) * 3 },
  ];

  // Track backgrounds & labels
  ctx.font = '10px ui-sans-serif, system-ui, sans-serif';
  tracks.forEach((tr) => {
    ctx.fillStyle = 'rgba(15, 23, 42, 0.72)';
    ctx.fillRect(padL, tr.y0, pw, trackH);
    ctx.strokeStyle = 'rgba(51, 65, 85, 0.65)';
    ctx.lineWidth = 1;
    ctx.strokeRect(padL, tr.y0, pw, trackH);

    ctx.fillStyle = '#cbd5e1';
    ctx.textAlign = 'right';
    ctx.fillText(tr.title, padL - 6, tr.y0 + trackH * 0.46);
    ctx.fillStyle = '#64748b';
    ctx.font = '9px ui-monospace, Consolas, monospace';
    ctx.fillText(tr.sub, padL - 6, tr.y0 + trackH * 0.84);
    ctx.font = '10px ui-sans-serif, system-ui, sans-serif';
  });

  if (samples.length < 2) {
    ctx.fillStyle = 'rgba(148, 163, 184, 0.55)';
    ctx.textAlign = 'center';
    ctx.fillText('等待遥测帧对齐故障停车 4 轨时序...', padL + pw * 0.5, padT + availH * 0.5);
    return;
  }

  const n = samples.length;
  const xOf = (i: number) => padL + (i / Math.max(1, n - 1)) * pw;

  // Track 1: LiDAR scan counter + red shading where stalled
  let minScan = samples[0].lidScans;
  let maxScan = samples[0].lidScans;
  for (const s of samples) {
    minScan = Math.min(minScan, s.lidScans);
    maxScan = Math.max(maxScan, s.lidScans);
  }
  const scanSpan = Math.max(5, maxScan - minScan);
  const tr0 = tracks[0];
  samples.forEach((s, i) => {
    if (s.lidStalled && i > 0) {
      const xPrev = xOf(i - 1);
      const xCur = xOf(i);
      ctx.fillStyle = 'rgba(244, 63, 94, 0.25)';
      ctx.fillRect(xPrev, tr0.y0 + 1, Math.max(2, xCur - xPrev), trackH - 2);
    }
  });
  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 1.7;
  ctx.beginPath();
  samples.forEach((s, i) => {
    const x = xOf(i);
    const y = tr0.y0 + trackH - 3 - ((s.lidScans - minScan) / scanSpan) * (trackH - 6);
    if (i === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  });
  ctx.stroke();

  // Track 2: Fault bitmap fs (green bar when 0x00, rose block + hex tag when != 0)
  const tr1 = tracks[1];
  let firstFaultIdx = -1;
  samples.forEach((s, i) => {
    const x0 = i === 0 ? padL : (xOf(i - 1) + xOf(i)) * 0.5;
    const x1 = i === n - 1 ? padL + pw : (xOf(i) + xOf(i + 1)) * 0.5;
    ctx.fillStyle = s.fs !== 0 ? 'rgba(244, 63, 94, 0.55)' : 'rgba(16, 185, 129, 0.18)';
    ctx.fillRect(x0, tr1.y0 + 2, Math.max(1.5, x1 - x0), trackH - 4);
    if (s.fs !== 0 && firstFaultIdx < 0) firstFaultIdx = i;
  });
  ctx.font = 'bold 9px ui-monospace, Consolas, monospace';
  if (firstFaultIdx >= 0) {
    const fx = Math.min(padL + pw - 68, Math.max(padL + 4, xOf(firstFaultIdx) + 3));
    ctx.fillStyle = '#fecdd3';
    ctx.textAlign = 'left';
    ctx.fillText(`fs=${samples[firstFaultIdx].fsHex}`, fx, tr1.y0 + trackH * 0.68);
  } else {
    ctx.fillStyle = '#6ee7b7';
    ctx.textAlign = 'left';
    ctx.fillText('fs=0x00 (无故障)', padL + 6, tr1.y0 + trackH * 0.68);
  }

  // Track 3: run step wave (1 -> 0)
  const tr2 = tracks[2];
  let dropIdx = -1;
  ctx.strokeStyle = '#a78bfa';
  ctx.lineWidth = 1.9;
  ctx.beginPath();
  samples.forEach((s, i) => {
    const x = xOf(i);
    const y = s.run === 1 ? tr2.y0 + 4 : tr2.y0 + trackH - 4;
    if (i === 0) {
      ctx.moveTo(x, y);
    } else {
      const prevY = samples[i - 1].run === 1 ? tr2.y0 + 4 : tr2.y0 + trackH - 4;
      ctx.lineTo(x, prevY);
      ctx.lineTo(x, y);
      if (samples[i - 1].run === 1 && s.run === 0) dropIdx = i;
    }
  });
  ctx.stroke();

  // Track 4: Left & Right measured wheel speed drop (m/s)
  const tr3 = tracks[3];
  let maxW = 0.5;
  for (const s of samples) {
    maxW = Math.max(maxW, Math.abs(s.vMeasL), Math.abs(s.vMeasR));
  }
  const yWheel = (v: number) => tr3.y0 + trackH - 3 - (Math.min(maxW, Math.abs(v)) / maxW) * (trackH - 6);
  for (const [pick, col] of [
    [(s: TelemetrySample) => s.vMeasL, '#22d3ee'],
    [(s: TelemetrySample) => s.vMeasR, '#fbbf24'],
  ] as const) {
    ctx.strokeStyle = col;
    ctx.lineWidth = 1.6;
    ctx.beginPath();
    samples.forEach((s, i) => {
      const x = xOf(i);
      const y = yWheel(pick(s));
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    });
    ctx.stroke();
  }

  // Vertical cross-track alignment dashed marker on fault or run 1->0 edge
  const alignIdx = firstFaultIdx >= 0 ? firstFaultIdx : dropIdx;
  if (alignIdx >= 0) {
    const ax = xOf(alignIdx);
    ctx.save();
    ctx.strokeStyle = 'rgba(251, 113, 133, 0.92)';
    ctx.lineWidth = 1.3;
    ctx.setLineDash([4, 3]);
    ctx.beginPath();
    ctx.moveTo(ax, padT);
    ctx.lineTo(ax, padT + availH);
    ctx.stroke();
    ctx.restore();
  }

  // Shared bottom time axis
  ctx.fillStyle = 'rgba(148, 163, 184, 0.7)';
  ctx.font = '10px ui-monospace, Consolas, monospace';
  ctx.textAlign = 'left';
  ctx.fillText(`t=${samples[0].t.toFixed(1)}s`, padL, h - 3);
  ctx.textAlign = 'right';
  ctx.fillText(`t=${samples[n - 1].t.toFixed(1)}s (4轨严格对齐同一时间轴)`, w - padR, h - 3);
}

function drawKnobSparkline(c: HTMLCanvasElement | null, samples: TelemetrySample[]) {
  const ready = prepCanvas(c);
  if (!ready) return;
  const { ctx, w, h } = ready;

  ctx.fillStyle = 'rgba(15, 23, 42, 0.65)';
  ctx.fillRect(0, 0, w, h);

  if (samples.length < 2) {
    ctx.fillStyle = 'rgba(148, 163, 184, 0.5)';
    ctx.font = '10px ui-sans-serif, system-ui, sans-serif';
    ctx.textAlign = 'center';
    ctx.fillText('转动旋钮时同步记录 raw 与限速比例曲线', w * 0.5, h * 0.5 + 3);
    return;
  }

  const xOf = (i: number) => 6 + (i / Math.max(1, samples.length - 1)) * (w - 12);
  const yRaw = (raw: number) => h - 5 - (Math.max(0, Math.min(4095, raw)) / 4095) * (h - 10);
  const yPct = (pm: number) => h - 5 - (Math.max(0, Math.min(1000, pm)) / 1000) * (h - 10);

  ctx.strokeStyle = 'rgba(56, 189, 248, 0.85)';
  ctx.lineWidth = 1.6;
  ctx.beginPath();
  samples.forEach((s, i) => {
    const x = xOf(i);
    const y = yRaw(s.knobRaw);
    if (i === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  });
  ctx.stroke();

  ctx.save();
  ctx.strokeStyle = '#34d399';
  ctx.lineWidth = 1.5;
  ctx.setLineDash([4, 3]);
  ctx.beginPath();
  samples.forEach((s, i) => {
    const x = xOf(i);
    const y = yPct(s.knobPermille);
    if (i === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  });
  ctx.stroke();
  ctx.restore();
}

export const ProductShowcasePanel: React.FC = () => {
  const ui = useRoverUi();
  const stm32MapRef = useRef<HTMLCanvasElement | null>(null);
  const hostMapRef = useRef<HTMLCanvasElement | null>(null);
  const wheelChartRef = useRef<HTMLCanvasElement | null>(null);
  const faultChartRef = useRef<HTMLCanvasElement | null>(null);
  const knobChartRef = useRef<HTMLCanvasElement | null>(null);
  const [wheelFilter, setWheelFilter] = useState<WheelFilter>('all');

  useEffect(() => {
    if (!ui.showcaseOpen) return;
    let raf = 0;
    const renderAll = () => {
      const f = roverStore.ui.latestFrame;
      const pose = f ? f.true_pose || f.pose : null;
      drawMiniMap(
        stm32MapRef.current,
        roverStore.stm32MapGrid,
        'rgba(52, 211, 153, 0.92)',
        'rgba(16, 185, 129, 0.18)',
        pose,
        f?.path
      );
      drawMiniMap(
        hostMapRef.current,
        roverStore.hostMapGrid,
        'rgba(251, 113, 133, 0.90)',
        'rgba(14, 116, 144, 0.22)',
        pose,
        undefined
      );
      drawWheelCompareChart(wheelChartRef.current, roverStore.telemetry, wheelFilter);
      drawFaultStopTimeline(faultChartRef.current, roverStore.telemetry);
      drawKnobSparkline(knobChartRef.current, roverStore.telemetry);
      raf = requestAnimationFrame(renderAll);
    };
    raf = requestAnimationFrame(renderAll);
    return () => cancelAnimationFrame(raf);
  }, [ui.showcaseOpen, ui.showcaseFull, wheelFilter]);

  const [benchRequested, setBenchRequested] = useState(false);
  const [wheelsRaised, setWheelsRaised] = useState(false);
  const benchDuty = ui.latestFrame?.bench_duty;
  const benchActive = (benchDuty ?? -1) >= 0;
  const canUseBench = ui.showcaseOpen && ui.mode === 'live' && ui.wsConnected && ui.serialConnected &&
    typeof benchDuty === 'number';

  useEffect(() => {
    if (!canUseBench || !benchRequested) return;
    let confirmed = false;
    const ackDeadline = performance.now() + 2300;
    const timer = window.setInterval(() => {
      const active = (roverStore.ui.latestFrame?.bench_duty ?? -1) >= 0;
      if ((!active && (confirmed || performance.now() > ackDeadline)) ||
          document.visibilityState !== 'visible') {
        setBenchRequested(false);
        return;
      }
      confirmed ||= active;
      roverStore.send({ action: 'raw_cmd', cmd: 'Y2' });
    }, 300);
    return () => {
      window.clearInterval(timer);
      roverStore.send({ action: 'raw_cmd', cmd: 'Y0' });
    };
  }, [benchRequested, canUseBench]);

  useEffect(() => {
    if (!canUseBench) {
      setBenchRequested(false);
      setWheelsRaised(false);
    }
  }, [canUseBench]);

  if (!ui.showcaseOpen) return null;

  const f = ui.latestFrame;
  const lastSample =
    roverStore.telemetry.length > 0 ? roverStore.telemetry[roverStore.telemetry.length - 1] : null;

  const stm32MapOcc = f?.map_occ ?? 0;
  const stm32PathLen =
    typeof f?.path_len === 'number' ? f.path_len : Array.isArray(f?.path) ? f.path.length : 0;

  const vTargetL = lastSample?.vTargetL ?? 0;
  const vTargetR = lastSample?.vTargetR ?? 0;
  const vMeasL = lastSample?.vMeasL ?? 0;
  const vMeasR = lastSample?.vMeasR ?? 0;

  const knobRaw = ui.knobState.raw;
  const knobPermille = ui.knobState.permille;
  const knobPct = (knobPermille / 10).toFixed(1);
  const knobMaxMps = (0.74 * (knobPermille / 1000)).toFixed(2);

  const fm = ui.faultMilestones;
  const liveConnected = ui.mode === 'live' && ui.serialConnected;
  const canInject = ui.mode === 'sim' || (liveConnected && typeof f?.lidar_cut === 'number');
  const isMockOrSim = ui.mode === 'sim' || (ui.mode === 'live' && ui.serialPort === 'MOCK-ROVER');

  const requestReadback = (cmd: 'B' | 'D') => {
    roverStore.send({ action: 'raw_cmd', cmd });
  };

  const toggleKnobEnable = () => {
    roverStore.send({ action: 'raw_cmd', cmd: 'K' });
  };

  const setDemoKnob = (raw: number) => {
    if (ui.mode === 'sim') {
      roverStore.send({ action: 'sim_set_knob', raw, enabled: true });
    } else if (ui.serialPort === 'MOCK-ROVER') {
      roverStore.send({ action: 'raw_cmd', cmd: `KNOB ${raw}` });
    }
  };

  return (
    <section
      className={`${
        ui.showcaseFull ? 'fixed inset-0 top-14 z-40' : 'h-[52%] min-h-[340px] border-t-2 border-cyan-500/40'
      } bg-[#070c16]/98 backdrop-blur-xl flex flex-col shrink-0 shadow-2xl`}
    >
      {/* Showcase Header Bar */}
      <div className="h-10 px-4 bg-slate-950/95 border-b border-slate-800/90 flex items-center justify-between shrink-0">
        <div className="flex items-center gap-2.5">
          <span className="px-2 py-0.5 rounded-md bg-cyan-500/20 border border-cyan-400/40 text-cyan-300 font-bold text-xs">
            拍摄与验收专项展示台
          </span>
          <span className="text-xs text-slate-300 font-medium">
            车载 OGM/A* 数据与地图溯源 · 左右轮目标/实测轮速对比 · 故障停车 4 轨时序 · 电位器读数与限速比例
          </span>
        </div>

        <div className="flex items-center gap-2">
          <button
            onClick={() => roverStore.updateUi({ showcaseFull: !ui.showcaseFull })}
            className="flex items-center gap-1 px-2.5 py-1 rounded-lg bg-slate-900 hover:bg-slate-800 border border-slate-700 text-xs text-slate-200 cursor-pointer transition"
          >
            {ui.showcaseFull ? <Minimize2 className="w-3.5 h-3.5" /> : <Maximize2 className="w-3.5 h-3.5" />}
            <span>{ui.showcaseFull ? '半屏对照沙盘' : '全屏放大特写'}</span>
          </button>
          <button
            onClick={() => roverStore.updateUi({ showcaseOpen: false })}
            className="flex items-center gap-1 px-2.5 py-1 rounded-lg bg-slate-800 hover:bg-slate-700 text-xs text-slate-300 cursor-pointer transition"
          >
            <ChevronDown className="w-3.5 h-3.5" />
            <span>收起面板</span>
          </button>
        </div>
      </div>

      {/* 4-Panel Grid */}
      <div className="flex-1 p-3 grid grid-cols-12 gap-3 min-h-0 overflow-y-auto">
        {/* ==================== ITEM 1: 车载建图和规划数据区 ==================== */}
        <div className="col-span-12 lg:col-span-6 bg-slate-900/80 border border-slate-800 rounded-2xl p-3 flex flex-col gap-2 min-h-[240px]">
          <div className="flex items-center justify-between gap-2 flex-wrap">
            <div className="flex items-center gap-1.5 text-xs font-bold text-slate-100">
              <MapIcon className="w-4 h-4 text-cyan-400" />
              <span>1. 车载建图与 A* 规划数据区（严格区分地图数据来源）</span>
            </div>
            <div className="flex items-center gap-1 text-[11px]">
              <span className="text-slate-400">主沙盘图层:</span>
              {(
                [
                  ['auto', '自动融合'],
                  ['stm32', '仅STM32回读'],
                  ['host', '仅上位机绘制'],
                ] as const
              ).map(([modeKey, label]) => (
                <button
                  key={modeKey}
                  onClick={() => roverStore.updateUi({ arenaMapLayer: modeKey })}
                  className={`px-2 py-0.5 rounded-md border cursor-pointer transition ${
                    ui.arenaMapLayer === modeKey
                      ? 'bg-cyan-500/25 border-cyan-400/50 text-cyan-200 font-semibold'
                      : 'bg-slate-950 border-slate-800 text-slate-400 hover:text-slate-200'
                  }`}
                >
                  {label}
                </button>
              ))}
            </div>
          </div>

          {/* STM32 Reported Onboard OGM `map` & `path` Telemetry Counters */}
          <div className="grid grid-cols-4 gap-2 font-mono">
            <div className="bg-slate-950/90 border border-emerald-500/35 rounded-xl px-2.5 py-1.5">
              <div className="text-[10px] text-emerald-300">STM32 上报 map 占用格数</div>
              <div className="text-base font-bold text-emerald-200">
                {stm32MapOcc} <span className="text-[11px] font-normal text-slate-400">格 (lo&gt;10)</span>
              </div>
            </div>
            <div className="bg-slate-950/90 border border-cyan-500/35 rounded-xl px-2.5 py-1.5">
              <div className="text-[10px] text-cyan-300">STM32 上报 path 规划节点</div>
              <div className="text-base font-bold text-cyan-200">
                {stm32PathLen} <span className="text-[11px] font-normal text-slate-400">节点 (14cm格)</span>
              </div>
            </div>
            <div className="bg-slate-950/90 border border-slate-800 rounded-xl px-2.5 py-1.5">
              <div className="text-[10px] text-slate-400">STM32 回读缓存格数</div>
              <div className="text-sm font-bold text-slate-200">
                {ui.stm32MapOcc} <span className="text-[10px] font-normal text-slate-400">({ui.stm32MapKind || '待回读'})</span>
              </div>
            </div>
            <div className="bg-slate-950/90 border border-slate-800 rounded-xl px-2.5 py-1.5">
              <div className="text-[10px] text-slate-400">上位机实时绘制格数</div>
              <div className="text-sm font-bold text-rose-300">
                {ui.hostMapOcc} <span className="text-[10px] font-normal text-slate-400">(36束 L 帧)</span>
              </div>
            </div>
          </div>

          {/* Dual Side-by-Side Maps with Explicit Source Attribution */}
          <div className="flex-1 grid grid-cols-2 gap-2.5 min-h-[135px]">
            {/* Left: STM32 Onboard Readback Map */}
            <div className="bg-slate-950/90 border border-emerald-500/40 rounded-xl p-2 flex flex-col min-h-0">
              <div className="flex items-center justify-between gap-1 mb-1">
                <span className="text-[11px] font-bold text-emerald-300 truncate">
                  来源 A：STM32 板载 OGM 回读地图
                </span>
                <div className="flex items-center gap-1 shrink-0">
                  <button
                    onClick={() => requestReadback('B')}
                    title="通过蓝牙发送 B 回读 STM32 板载 48x48 (10cm) 墙体地图"
                    className="px-1.5 py-0.5 rounded bg-emerald-500/20 hover:bg-emerald-500/30 border border-emerald-400/40 text-[10px] font-mono text-emerald-200 cursor-pointer"
                  >
                    发B回读
                  </button>
                  <button
                    onClick={() => requestReadback('D')}
                    title="通过 USB VCP 发送 D 回读 STM32 板载 96x96 (5cm) 完整 OGM"
                    className="px-1.5 py-0.5 rounded bg-slate-800 hover:bg-slate-700 border border-slate-700 text-[10px] font-mono text-slate-300 cursor-pointer"
                  >
                    发D全图
                  </button>
                </div>
              </div>
              <canvas ref={stm32MapRef} className="w-full flex-1 min-h-[92px] rounded-lg block" />
              <div className="flex items-center justify-between text-[10px] text-slate-400 mt-1 font-mono">
                <span>协议: {ui.stm32MapKind || (ui.mode === 'sim' ? 'C-Sim 板载直出' : '等待 B/D 回读')}</span>
                <span>{ui.stm32MapTs ? `更新于 ${ui.stm32MapTs}` : '车载决策真值地图'}</span>
              </div>
            </div>

            {/* Right: Host PC Real-time Drawn Map */}
            <div className="bg-slate-950/90 border border-rose-500/35 rounded-xl p-2 flex flex-col min-h-0">
              <div className="flex items-center justify-between gap-1 mb-1">
                <span className="text-[11px] font-bold text-rose-300 truncate">
                  来源 B：上位机实时绘制地图 (PC端)
                </span>
                <span className="px-1.5 py-0.5 rounded bg-rose-500/15 border border-rose-400/30 text-[10px] font-mono text-rose-200 shrink-0">
                  被动可视化
                </span>
              </div>
              <canvas ref={hostMapRef} className="w-full flex-1 min-h-[92px] rounded-lg block" />
              <div className="flex items-center justify-between text-[10px] text-slate-400 mt-1 font-mono">
                <span>输入: L &lt;72 hex&gt; 36束帧 + 遥测位姿</span>
                <span>不参与 STM32 规划</span>
              </div>
            </div>
          </div>
        </div>

        {/* ==================== ITEM 2: 左右轮目标与实测轮速对比图 ==================== */}
        <div className="col-span-12 lg:col-span-6 bg-slate-900/80 border border-slate-800 rounded-2xl p-3 flex flex-col gap-2 min-h-[240px]">
          <div className="flex items-center justify-between gap-2 flex-wrap">
            <div className="flex items-center gap-1.5 text-xs font-bold text-slate-100">
              <Activity className="w-4 h-4 text-amber-400" />
              <span>2. 左右轮目标与实测轮速对比图（同一时间轴 · 单位 m/s）</span>
            </div>
            <div className="flex items-center gap-1 text-[11px]">
              {(
                [
                  ['all', '四线同屏'],
                  ['left', '仅左轮'],
                  ['right', '仅右轮'],
                ] as const
              ).map(([k, label]) => (
                <button
                  key={k}
                  onClick={() => setWheelFilter(k)}
                  className={`px-2 py-0.5 rounded-md border cursor-pointer transition ${
                    wheelFilter === k
                      ? 'bg-amber-500/20 border-amber-400/50 text-amber-200 font-semibold'
                      : 'bg-slate-950 border-slate-800 text-slate-400 hover:text-slate-200'
                  }`}
                >
                  {label}
                </button>
              ))}
            </div>
          </div>

          {/* Real-time 4-value readout */}
          <div className="grid grid-cols-4 gap-2 font-mono text-xs">
            <div className="bg-slate-950/90 border border-cyan-500/30 rounded-xl px-2.5 py-1">
              <div className="text-[10px] text-cyan-300">左目标 (青虚线)</div>
              <div className="font-bold text-cyan-200">{vTargetL.toFixed(2)} m/s</div>
            </div>
            <div className="bg-slate-950/90 border border-cyan-400/50 rounded-xl px-2.5 py-1">
              <div className="text-[10px] text-cyan-200">左实测 (青实线)</div>
              <div className="font-bold text-cyan-300">{vMeasL.toFixed(2)} m/s</div>
            </div>
            <div className="bg-slate-950/90 border border-amber-500/30 rounded-xl px-2.5 py-1">
              <div className="text-[10px] text-amber-300">右目标 (黄虚线)</div>
              <div className="font-bold text-amber-200">{vTargetR.toFixed(2)} m/s</div>
            </div>
            <div className="bg-slate-950/90 border border-amber-400/50 rounded-xl px-2.5 py-1">
              <div className="text-[10px] text-amber-200">右实测 (黄实线)</div>
              <div className="font-bold text-amber-300">{vMeasR.toFixed(2)} m/s</div>
            </div>
          </div>

          {/* Synchronized 4-curve Canvas */}
          <div className="flex-1 bg-slate-950/90 border border-slate-800/90 rounded-xl p-1.5 min-h-[115px] flex">
            <canvas ref={wheelChartRef} className="w-full h-full block" />
          </div>

          {/* Explicit Conversion Legend */}
          <div className="bg-slate-950/80 border border-slate-800/80 rounded-lg px-2.5 py-1.5 text-[11px] text-slate-300 flex flex-wrap items-center justify-between gap-x-4 gap-y-1 font-mono">
            <span>
              <strong className="text-cyan-300">--- 左目标</strong> = cmd.v − 0.08·cmd.ω &nbsp;|&nbsp;
              <strong className="text-amber-300">--- 右目标</strong> = cmd.v + 0.08·cmd.ω{' '}
              <span className="text-slate-400">(由车体指令 cmd 换算, 轮距 B=0.16m)</span>
            </span>
            <span>
              <strong className="text-cyan-400">─── 左实测</strong> = Δwd_L / Δt &nbsp;|&nbsp;
              <strong className="text-amber-400">─── 右实测</strong> = Δwd_R / Δt{' '}
              <span className="text-slate-400">(由轮位移 wd 微分换算)</span>
            </span>
          </div>
        </div>

        {/* ==================== ITEM 3: 故障停车过程 (4轨时间对齐) ==================== */}
        <div className="col-span-12 lg:col-span-7 bg-slate-900/80 border border-slate-800 rounded-2xl p-3 flex flex-col gap-2 min-h-[230px]">
          <div className="flex items-center justify-between gap-2 flex-wrap">
            <div className="flex items-center gap-1.5 text-xs font-bold text-slate-100">
              <ShieldAlert className="w-4 h-4 text-rose-400" />
              <span>3. 雷达断连急停（扫描计数、故障码、驱动状态、实测轮速）</span>
            </div>
            <div className="flex items-center gap-1.5 text-[11px]">
              <span
                className={`px-2 py-0.5 rounded-md font-mono font-bold border ${
                  (f?.fs ?? 0) !== 0 || (f?.estop ?? 0) !== 0
                    ? 'bg-rose-500/25 border-rose-400/60 text-rose-200'
                    : 'bg-emerald-500/15 border-emerald-500/35 text-emerald-300'
                }`}
              >
                {decodeFaultBits(f?.fs ?? 0, f?.estop ?? 0)}
              </span>
              {canInject && (
                <>
                  <button
                    onClick={() => roverStore.send({ action: 'set_lidar_demo', cut: true })}
                    disabled={f?.lidar_cut === 1}
                    className="px-2 py-1 rounded-md bg-rose-600 hover:bg-rose-500 text-white font-semibold cursor-pointer disabled:opacity-50"
                  >
                    蓝牙急停 · 模拟雷达断连
                  </button>
                  <button
                    onClick={() => roverStore.send({ action: 'set_lidar_demo', cut: false })}
                    disabled={f?.lidar_cut !== 1}
                    className="px-2 py-1 rounded-md bg-slate-800 hover:bg-slate-700 text-slate-200 cursor-pointer disabled:opacity-50"
                  >
                    恢复雷达
                  </button>
                </>
              )}
            </div>
          </div>

          {liveConnected && !canInject && <p className="text-xs text-amber-200">等待带雷达急停状态的新固件遥测。</p>}
          {f?.lidar_cut === 1 && <p className="text-xs text-rose-200">雷达数据流已停止。恢复雷达后，等待扫描计数恢复，再按「急停 X」解除锁定。</p>}
          {f?.lidar_cut === 0 && f?.estop === 1 && ((f.fs ?? 0) & 0x04) !== 0 && (
            <p className="text-xs text-amber-200">停车已锁定。雷达扫描恢复后，按「急停 X」解除锁定。</p>
          )}

          {ui.mode === 'live' && (
            <div className="rounded-lg border border-slate-700 bg-slate-950 px-2.5 py-1.5 text-xs">
              <div className="flex flex-wrap justify-between gap-1">
                <span>雷达最后收到的 L 帧 · 36 束十六进制数据</span>
                <span>{ui.lastLidarFrame?.ts ?? '等待雷达帧'} · {f?.lid_bytes ?? 0} 字节累计</span>
              </div>
              {ui.lastLidarFrame && <code className="block break-all text-cyan-200">{ui.lastLidarFrame.raw}</code>}
              <div className="font-mono text-slate-200">
                实测 L {vMeasL.toFixed(2)} / R {vMeasR.toFixed(2)} m/s · 寻路 run={f?.run ?? 0}
                {' · 空转 '}{benchActive ? 'ON' : 'OFF'}{' · 急停 es='}{f?.estop ?? 0}
              </div>
            </div>
          )}

          {/* 4-Step Causal Milestone Badges */}
          <div className="grid grid-cols-4 gap-2 font-mono text-[11px]">
            <div
              className={`rounded-xl px-2.5 py-1 border ${
                fm.lidarStallAt
                  ? 'bg-rose-950/60 border-rose-500/50 text-rose-200'
                  : 'bg-slate-950/85 border-slate-800 text-slate-300'
              }`}
            >
              <div className="text-[10px] text-slate-400">① 雷达扫描计数</div>
              <div className="font-bold truncate">
                {fm.lidarStallAt
                  ? `t=${fm.lidarStallAt.t.toFixed(1)}s 停更(#${fm.lidarStallAt.scans})`
                  : `#${f?.lid_scans ?? 0} 圈 (正常递增)`}
              </div>
            </div>
            <div
              className={`rounded-xl px-2.5 py-1 border ${
                fm.faultCodeAt
                  ? 'bg-rose-950/60 border-rose-500/50 text-rose-200'
                  : 'bg-slate-950/85 border-slate-800 text-slate-300'
              }`}
            >
              <div className="text-[10px] text-slate-400">② 故障报码 fs</div>
              <div className="font-bold truncate">
                {fm.faultCodeAt ? `t=${fm.faultCodeAt.t.toFixed(1)}s ${fm.faultCodeAt.fsHex}` : '0x00 无故障'}
              </div>
            </div>
            <div
              className={`rounded-xl px-2.5 py-1 border ${
                fm.runZeroAt
                  ? 'bg-amber-950/50 border-amber-500/45 text-amber-200'
                  : 'bg-slate-950/85 border-slate-800 text-slate-300'
              }`}
            >
              <div className="text-[10px] text-slate-400">③ 驱动状态</div>
              <div className="font-bold truncate">
                {fm.runZeroAt ? `t=${fm.runZeroAt.t.toFixed(1)}s 停止输出` : (benchActive ? '架空空转' : (f?.run === 1 ? '寻路运行' : '待机'))}
              </div>
            </div>
            <div
              className={`rounded-xl px-2.5 py-1 border ${
                fm.wheelsZeroAt
                  ? 'bg-emerald-950/50 border-emerald-500/45 text-emerald-200'
                  : 'bg-slate-950/85 border-slate-800 text-slate-300'
              }`}
            >
              <div className="text-[10px] text-slate-400">④ 左右轮速归零</div>
              <div className="font-bold truncate">
                {fm.wheelsZeroAt
                  ? `t=${fm.wheelsZeroAt.t.toFixed(1)}s 停稳(0 m/s)`
                  : `${vMeasL.toFixed(2)} / ${vMeasR.toFixed(2)} m/s`}
              </div>
            </div>
          </div>

          {/* 4-Track Synchronized Fault-Stop Canvas */}
          <div className="flex-1 bg-slate-950/90 border border-slate-800/90 rounded-xl p-1.5 min-h-[135px] flex">
            <canvas ref={faultChartRef} className="w-full h-full block" />
          </div>
        </div>

        {/* ==================== ITEM 4: 电位器读数和限速比例 ==================== */}
        <div className="col-span-12 lg:col-span-5 bg-slate-900/80 border border-slate-800 rounded-2xl p-3 flex flex-col justify-between gap-2 min-h-[230px]">
          <div className="flex items-center justify-between gap-2 flex-wrap">
            <div className="flex items-center gap-1.5 text-xs font-bold text-slate-100">
              <Gauge className="w-4 h-4 text-emerald-400" />
              <span>4. 电位器 knob 读数与实时限速比例 (PA0 / ADC1_IN0)</span>
            </div>
            <div className="flex items-center gap-1.5">
              <button
                onClick={toggleKnobEnable}
                disabled={benchActive || benchRequested || f?.run === 1 || f?.estop === 1}
                title="发送串口指令 K，切换 STM32 板载电位器限速使能开关"
                className={`flex items-center gap-1 px-2.5 py-0.5 rounded-lg text-[11px] font-mono font-bold border cursor-pointer transition ${
                  ui.knobState.enabled
                    ? 'bg-emerald-500/25 border-emerald-400/60 text-emerald-200'
                    : 'bg-slate-800 border-slate-700 text-slate-300 hover:text-white'
                }`}
              >
                <Sliders className="w-3 h-3" />
                <span>{ui.knobState.enabled ? 'K 限速已生效: ON' : '发 K 启用限速 (当前OFF)'}</span>
              </button>
              <button
                onClick={() => roverStore.send({ action: 'raw_cmd', cmd: '?' })}
                title="发送 ? 立即查询最新 knob 读数"
                className="p-1 rounded-lg bg-slate-800 hover:bg-slate-700 text-slate-300 cursor-pointer"
              >
                <RefreshCw className="w-3.5 h-3.5" />
              </button>
            </div>
          </div>

          {/* Big Synchronized Dual Readout Cards */}
          <div className="grid grid-cols-2 gap-2.5 font-mono">
            <div className="bg-slate-950/90 border border-sky-500/35 rounded-xl p-2.5">
              <div className="text-[11px] text-sky-300 mb-0.5">knob 原始 ADC 读数</div>
              <div className="text-2xl font-extrabold text-sky-200 tracking-tight">
                {knobRaw} <span className="text-xs font-normal text-slate-400">/ 4095</span>
              </div>
              <div className="w-full h-2 bg-slate-800 rounded-full overflow-hidden mt-2">
                <div
                  className="h-full bg-sky-400 transition-all duration-200"
                  style={{ width: `${Math.min(100, (knobRaw / 4095) * 100)}%` }}
                />
              </div>
              <div className="text-[10px] text-slate-400 mt-1">12-bit ADC · 20ms 硬件采样滤波</div>
            </div>

            <div className="bg-slate-950/90 border border-emerald-500/35 rounded-xl p-2.5">
              <div className="text-[11px] text-emerald-300 mb-0.5">当前限速比例 (Permille)</div>
              <div className="text-2xl font-extrabold text-emerald-300 tracking-tight">
                {knobPct}% <span className="text-xs font-normal text-slate-400">({knobPermille}‰)</span>
              </div>
              <div className="w-full h-2 bg-slate-800 rounded-full overflow-hidden mt-2">
                <div
                  className="h-full bg-gradient-to-r from-emerald-400 to-cyan-400 transition-all duration-200"
                  style={{ width: `${Math.min(100, knobPermille / 10)}%` }}
                />
              </div>
              <div className="text-[10px] text-slate-400 mt-1">
                折算轮速上限: <strong className="text-emerald-200">{knobMaxMps} m/s</strong>{' '}
                {ui.knobState.enabled ? '(生效中)' : '(未激活K时为 0.74 m/s)'}
              </div>
            </div>
          </div>

          {/* Optional Offline Rehearsal Slider for Sim / Mock-Rover ONLY */}
          {isMockOrSim && (
            <div className="bg-slate-950/75 border border-slate-800 rounded-xl px-3 py-1.5 flex items-center gap-2.5 text-[11px]">
              <span className="text-slate-400 shrink-0 font-mono">模拟拧旋钮:</span>
              <input
                type="range"
                min={0}
                max={4095}
                value={knobRaw}
                onChange={(e) => setDemoKnob(Number(e.target.value))}
                className="flex-1 accent-emerald-400 cursor-pointer"
              />
              <span className="font-mono text-emerald-300 w-12 text-right">{knobPct}%</span>
            </div>
          )}

          <div className="rounded-xl border border-emerald-500/30 bg-slate-950/90 p-3 text-xs">
            <div className="flex justify-between gap-2">
              <span className="font-semibold text-slate-100">架空双轮调速</span>
              <span className="font-mono text-emerald-300">
                {benchActive ? `PWM ${((benchDuty ?? 0) / 10).toFixed(1)}%` : '已停止'}
              </span>
            </div>
            <p className="my-2 text-slate-300">固定车身并架空两轮，将旋钮回零。启动后转动旋钮观察双轮转速。</p>
            {canUseBench && (
              <div className="flex flex-wrap items-center gap-2">
                <label className="flex items-center gap-1">
                  <input type="checkbox" checked={wheelsRaised} disabled={benchRequested || benchActive}
                    onChange={(e) => setWheelsRaised(e.target.checked)} />
                  两轮已架空
                </label>
                <button
                  disabled={!wheelsRaised || benchRequested || benchActive ||
                    f?.run !== 0 || f?.estop === 1 || knobPermille !== 0 || knobRaw > 82}
                  onClick={() => {
                    setBenchRequested(true);
                    roverStore.send({ action: 'raw_cmd', cmd: 'Y1' });
                  }}
                  className="rounded-md bg-emerald-700 px-2 py-1 text-white disabled:opacity-40"
                >
                  {benchRequested && !benchActive ? '等待主板确认' : '启动双轮空转'}
                </button>
                <button
                  disabled={!benchRequested && !benchActive}
                  onClick={() => {
                    roverStore.send({ action: 'raw_cmd', cmd: 'Y0' });
                    setBenchRequested(false);
                  }}
                  className="rounded-md bg-rose-600 px-2 py-1 text-white disabled:opacity-40"
                >
                  停止空转
                </button>
              </div>
            )}
            {canUseBench && (
              <div className="mt-2 font-mono text-slate-300">
                实测轮速 L {vMeasL.toFixed(2)} / R {vMeasR.toFixed(2)} m/s
              </div>
            )}
          </div>

          {/* Synchronized Knob Trend Sparkline */}
          <div className="h-[52px] bg-slate-950/90 border border-slate-800/90 rounded-xl p-1 flex flex-col">
            <canvas ref={knobChartRef} className="w-full flex-1 block" />
          </div>
        </div>
      </div>
    </section>
  );
};
