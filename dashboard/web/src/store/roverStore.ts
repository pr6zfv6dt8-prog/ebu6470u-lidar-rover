import { useSyncExternalStore } from 'react';

export type DataSourceMode = 'sim' | 'live' | 'replay';
export type ViewDimensionMode = '2d' | '3d' | 'split';
export type Camera3DPreset = 'orbit' | 'chase' | 'fpv';
export type ArenaMapLayerMode = 'auto' | 'host' | 'stm32';

export function decodeFaultBits(fs: number, estop = 0): string {
  if (fs === 0 && estop === 0) return '0x00 正常 (OK)';
  const parts: string[] = [];
  if ((fs & 0x01) || estop) parts.push('ESTOP急停(b0)');
  if (fs & 0x02) parts.push('IMU故障(b1)');
  if (fs & 0x04) parts.push('LIDAR断流/停更(b2)');
  if (fs & 0x08) parts.push('MISSION无路(b3)');
  if (fs & 0x10) parts.push('KNOB_ADC异常(b4)');
  return `0x${fs.toString(16).padStart(2, '0')} [${parts.join('+') || 'FAULT'}]`;
}

export interface GuardConfig {
  enabled: boolean;
  timeout_s: number;
  min_front_m: number;
  stop_on_fault: boolean;
  yaw_limit_enabled: boolean;
  max_yaw_deg: number;
}

export interface RoverFrame {
  t: number;
  state: string;
  run: number;
  source: DataSourceMode;
  pose: [number, number, number];
  true_pose?: [number, number, number];
  odom?: [number, number, number];
  goal: [number, number];
  start: [number, number];
  cmd: [number, number];
  vel?: [number, number];
  front: number;
  left: number;
  right: number;
  min_wall?: number;
  gz: number;
  gpk: number;
  wd: [number, number];
  hz: number;
  map_occ: number;
  path_len?: number;
  gd?: number;
  scan_pts?: number;
  lid_scans?: number;
  lid_bytes?: number;
  imu_samples?: number;
  imu_errors?: number;
  estop?: number;
  wd_delta?: [number, number];
  wheel_target?: [number, number];
  wheel_meas?: [number, number];
  lidar_cut?: number | null;
  bench_duty?: number | null;
  knob_raw?: number;
  knob_permille?: number;
  knob_enabled?: boolean;
  replans?: number;
  collisions?: number;
  path?: [number, number][];
  path_idx?: number;
  rays?: number[];
  ray_mode?: 'full72' | 'live36' | 'view12' | 'sectors3';
  fs: number;
  fs_hex: string;
  rst: string;
  exit_time_s?: number;
  return_time_s?: number;
}

export interface LaserHit {
  x: number;
  y: number;
  bornMs: number;
}

export interface TelemetrySample {
  t: number;
  gz: number;
  gpk: number;
  hz: number;
  wdL: number;
  wdR: number;
  vTargetL: number;
  vTargetR: number;
  vMeasL: number;
  vMeasR: number;
  lidScans: number;
  lidDelta: number;
  lidStalled: boolean;
  fs: number;
  fsHex: string;
  run: number;
  knobRaw: number;
  knobPermille: number;
  mapOcc: number;
  pathLen: number;
}

export interface FaultStopMilestones {
  lidarStallAt: { t: number; scans: number } | null;
  faultCodeAt: { t: number; fs: number; fsHex: string; label: string } | null;
  runZeroAt: { t: number } | null;
  wheelsZeroAt: { t: number; peakBeforeMps: number } | null;
}

export interface HandshakeStatus {
  stage: 'idle' | 'waiting' | 'running' | 'stopped' | 'error';
  step?: number;
  total?: number;
  cmd?: string;
  detail: string;
}

export interface ReplayInfo {
  name: string;
  total: number;
  index: number;
  playing: boolean;
}

export interface RunMetrics {
  elapsedS: number;
  exitTimeS: number;
  returnTimeS: number;
  distanceM: number;
  exploredPct: number;
  speedMps: number;
  goalRemainM: number;
  collisions: number;
  replans: number;
}

export interface CompletionSummary {
  startCell: [number, number];
  goalCell: [number, number];
  elapsedS: number;
  exitTimeS: number;
  returnTimeS: number;
  distanceM: number;
  exploredPct: number;
  replans: number;
  collisions: number;
  finalPose: [number, number, number];
  mode: DataSourceMode;
}

export const MAP_W = 96;
export const MAP_H = 96;
export const MAP_OX = -0.65;
export const MAP_OY = -0.65;
export const MAP_RES = 0.05;
export const ARENA_M = 3.50;
export const CELL_M = 0.70;

export function cellToWorld(cx: number, cy: number): [number, number] {
  const x = Math.max(0, Math.min(4, Math.round(cx)));
  const y = Math.max(0, Math.min(4, Math.round(cy)));
  return [Number(((x + 0.5) * CELL_M).toFixed(2)), Number(((y + 0.5) * CELL_M).toFixed(2))];
}

export function worldToCell(x: number, y: number): [number, number] {
  const cx = Math.max(0, Math.min(4, Math.floor(x / CELL_M)));
  const cy = Math.max(0, Math.min(4, Math.floor(y / CELL_M)));
  return [cx, cy];
}

export function decodeMapRle(rle: string, target: Uint8Array): void {
  let idx = 0;
  let num = 0;
  for (let i = 0; i < rle.length && idx < target.length; i++) {
    const code = rle.charCodeAt(i);
    if (code >= 48 && code <= 57) {
      num = num * 10 + (code - 48);
    } else {
      const count = num > 0 ? num : 1;
      num = 0;
      const ch = rle[i];
      const val = ch === 'O' ? 3 : ch === 'F' ? 2 : ch === 'f' ? 1 : 0;
      const end = Math.min(target.length, idx + count);
      target.fill(val, idx, end);
      idx = end;
    }
  }
}

export function computeArenaExploredPct(grid: Uint8Array): number {
  // Arena [0, 3.50] x [0, 3.50] corresponds to gx, gy in [13, 82] (70 x 70 = 4900 cells)
  const g0 = Math.round((0 - MAP_OX) / MAP_RES); // 13
  const g1 = Math.round((ARENA_M - MAP_OX) / MAP_RES); // 83
  let known = 0;
  let total = 0;
  for (let gy = g0; gy < g1; gy++) {
    const rowOff = gy * MAP_W;
    for (let gx = g0; gx < g1; gx++) {
      total++;
      if (grid[rowOff + gx] !== 0) known++;
    }
  }
  return total > 0 ? Number(((known / total) * 100).toFixed(1)) : 0;
}

/**
 * Shared real-time world state bus consumed simultaneously by both the 2D tactical
 * canvas and the Three.js 3D hardware-accelerated renderer.
 */
class RoverWorldStore {
  // High-frequency buffers (mutated in-place for 60 FPS zero-GC rendering)
  mapGrid = new Uint8Array(MAP_W * MAP_H);
  hostMapGrid = new Uint8Array(MAP_W * MAP_H);
  stm32MapGrid = new Uint8Array(MAP_W * MAP_H);
  mapVersion = 0;
  mazeSegments: [number, number, number, number][] = [];
  mazeVersion = 0;
  laserHits: LaserHit[] = [];
  trail: [number, number][] = [];
  referencePath: [number, number][] = [];
  liveRays: number[] = [];
  liveRayMode: 'full72' | 'live36' | 'view12' | 'sectors3' = 'sectors3';
  telemetry: TelemetrySample[] = [];
  terminalLines: { dir: 'tx' | 'rx'; line: string; ts: string }[] = [];

  canvas2d: HTMLCanvasElement | null = null;
  canvas3d: HTMLCanvasElement | null = null;

  private travelAccumM = 0;
  private lastPoseForDist: [number, number] | null = null;
  private wasRunning = false;
  private legStartTimeS: number | null = null;
  private prevSampleT: number | null = null;
  private prevSampleImu: number | null = null;
  private prevSampleWd: [number, number] | null = null;
  private prevLidScans: number | null = null;
  private lidStallStreak = 0;
  private peakWheelSpeedMps = 0;
  private prevRunFlag = 0;
  private benchStartedMs: number | null = null;
  private prevFsVal = 0;
  private seenLidar36InSession = false;

  // 1 Hz Live-mode dead-reckoning smoothing state (zero effect on physical rover)
  private smoothPose: [number, number, number] = [0.35, 0.35, 0];
  private smoothInit = false;
  private lastFrameRecvMs = 0;
  private lastSmoothStepMs = 0;

  // UI reactive snapshot
  ui = {
    wsConnected: false,
    mode: 'sim' as DataSourceMode,
    viewDimension: 'split' as ViewDimensionMode,
    camera3dPreset: 'chase' as Camera3DPreset,
    zenMode: false,
    serialConnected: false,
    serialPort: 'COM7',
    serialBaud: 9600,
    startSetSinceConnect: false,
    autoMapOnDone: true,
    autoMapLivePoll: false,
    autoReturnOnDone: true,
    legLabel: 'idle' as 'idle' | 'outbound' | 'return',
    telemetrySilenceS: 0,
    ports: [] as { port: string; desc: string }[],
    sessions: [] as { name: string; size_kb: number; mtime: string }[],
    simSeed: 1,
    simSpeed: 1.0,
    showTruthWalls: true,
    showLaserRays: true,
    showPpiScope: true,
    wallEditMode: false,
    startCell: [0, 0] as [number, number],
    startHeadingDeg: 0 as number,
    goalCell: [4, 4] as [number, number],
    guard: {
      enabled: true,
      timeout_s: 45,
      min_front_m: 0.14,
      stop_on_fault: true,
      yaw_limit_enabled: false,
      max_yaw_deg: 35,
    } as GuardConfig,
    guardAlert: null as { reason: string; ts: string } | null,
    handshake: {
      stage: 'idle',
      detail: '就绪 · 左键选起点，右键选终点',
    } as HandshakeStatus,
    replay: {
      name: '',
      total: 0,
      index: 0,
      playing: false,
    } as ReplayInfo,
    metrics: {
      elapsedS: 0,
      exitTimeS: 0,
      returnTimeS: 0,
      distanceM: 0,
      exploredPct: 0,
      speedMps: 0,
      goalRemainM: 3.96,
      collisions: 0,
      replans: 0,
    } as RunMetrics,
    completionSummary: null as CompletionSummary | null,
    latestFrame: null as RoverFrame | null,
    lastLidarFrame: null as { raw: string; ts: string } | null,
    drawerOpen: false,
    drawerTab: 'sim' as 'sim' | 'acceptance' | 'terminal',
    showcaseOpen: false,
    showcaseFull: false,
    arenaMapLayer: 'auto' as ArenaMapLayerMode,
    activeMapSource: 'host_l36' as 'host_l36' | 'stm32_mb48' | 'stm32_map96' | 'sim_onboard',
    hostMapOcc: 0,
    stm32MapOcc: 0,
    stm32MapKind: null as string | null,
    stm32MapTs: null as string | null,
    knobState: {
      enabled: false,
      raw: 0,
      permille: 1000,
    },
    faultMilestones: {
      lidarStallAt: null,
      faultCodeAt: null,
      runZeroAt: null,
      wheelsZeroAt: null,
    } as FaultStopMilestones,
  };

  private listeners = new Set<() => void>();
  private ws: WebSocket | null = null;
  private lastUiNotifyMs = 0;
  private pendingNotify = false;

  subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  };

  getSnapshot = () => this.ui;

  private emitUi(immediate = false) {
    const now = performance.now();
    if (immediate || now - this.lastUiNotifyMs >= 55) {
      this.lastUiNotifyMs = now;
      this.pendingNotify = false;
      this.ui = { ...this.ui };
      this.listeners.forEach((fn) => fn());
    } else if (!this.pendingNotify) {
      this.pendingNotify = true;
      setTimeout(() => this.emitUi(true), 55);
    }
  }

  updateUi(patch: Partial<typeof this.ui>) {
    Object.assign(this.ui, patch);
    this.emitUi(true);
  }

  connect() {
    if (this.ws && (this.ws.readyState === WebSocket.OPEN || this.ws.readyState === WebSocket.CONNECTING)) {
      return;
    }
    const proto = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    const wsUrl = `${proto}//${window.location.host}/ws`;
    const ws = new WebSocket(wsUrl);
    this.ws = ws;

    ws.onopen = () => {
      this.updateUi({ wsConnected: true });
    };

    ws.onclose = () => {
      this.updateUi({ wsConnected: false });
      setTimeout(() => this.connect(), 1500);
    };

    ws.onmessage = (ev) => {
      try {
        const msg = JSON.parse(ev.data);
        this.handleServerMessage(msg);
      } catch {
        // ignore malformed packets
      }
    };
  }

  send(payload: Record<string, unknown>) {
    if (this.ws && this.ws.readyState === WebSocket.OPEN) {
      this.ws.send(JSON.stringify(payload));
    }
  }

  clearTrailAndHits(resetDistance = true) {
    this.trail = [];
    this.laserHits = [];
    this.telemetry = [];
    this.smoothInit = false;
    this.prevSampleT = null;
    this.prevSampleImu = null;
    this.prevSampleWd = null;
    this.prevLidScans = null;
    this.lidStallStreak = 0;
    this.peakWheelSpeedMps = 0;
    this.prevRunFlag = 0;
    this.benchStartedMs = null;
    this.prevFsVal = 0;
    this.seenLidar36InSession = false;
    if (resetDistance) {
      this.travelAccumM = 0;
      this.lastPoseForDist = null;
      this.legStartTimeS = null;
      this.ui.faultMilestones = {
        lidarStallAt: null,
        faultCodeAt: null,
        runZeroAt: null,
        wheelsZeroAt: null,
      };
      this.ui.metrics = {
        ...this.ui.metrics,
        elapsedS: 0,
        exitTimeS: 0,
        returnTimeS: 0,
        distanceM: 0,
      };
    }
  }

  /**
   * Returns 60 FPS interpolated pose for Live 1 Hz telemetry (dead-reckoning between
   * packets + gentle error correction on packet arrival). In 50 Hz Sim/Replay returns exact pose.
   */
  getDisplayPose(nowMs: number): [number, number, number] {
    const f = this.ui.latestFrame;
    if (!f) {
      const [sx, sy] = cellToWorld(this.ui.startCell[0], this.ui.startCell[1]);
      return [sx, sy, 0];
    }
    const raw: [number, number, number] = f.true_pose || f.pose;
    if (this.ui.mode !== 'live') {
      this.smoothPose = [raw[0], raw[1], raw[2]];
      this.smoothInit = true;
      return raw;
    }

    if (!this.smoothInit || Math.hypot(raw[0] - this.smoothPose[0], raw[1] - this.smoothPose[1]) > 0.75) {
      this.smoothPose = [raw[0], raw[1], raw[2]];
      this.smoothInit = true;
      this.lastSmoothStepMs = nowMs;
      return this.smoothPose;
    }

    const dt = Math.min(0.05, Math.max(0, (nowMs - this.lastSmoothStepMs) / 1000));
    this.lastSmoothStepMs = nowMs;

    // Soft-bounded dead-reckoning (asymptotically capped at 0.35s) prevents overshoot & snap-back on turns/stops
    const ageS = Math.max(0, (nowMs - this.lastFrameRecvMs) / 1000);
    const v = f.run === 1 && ageS < 1.25 ? f.cmd[0] : 0;
    const w = f.run === 1 && ageS < 1.25 ? f.cmd[1] : 0;

    const predDt = f.run === 1 ? 0.35 * (1 - Math.exp(-ageS / 0.35)) : 0;
    const predTh = raw[2] + w * predDt;
    const midTh = raw[2] + 0.5 * w * predDt;
    const targetX = raw[0] + v * Math.cos(midTh) * predDt;
    const targetY = raw[1] + v * Math.sin(midTh) * predDt;

    // Smooth critically-damped chase toward predicted pose
    const posAlpha = 1 - Math.exp(-4.8 * dt);
    const yawAlpha = 1 - Math.exp(-5.8 * dt);
    const dTh = Math.atan2(Math.sin(predTh - this.smoothPose[2]), Math.cos(predTh - this.smoothPose[2]));
    const nextX = this.smoothPose[0] + (targetX - this.smoothPose[0]) * posAlpha;
    const nextY = this.smoothPose[1] + (targetY - this.smoothPose[1]) * posAlpha;
    const nextTh = Math.atan2(
      Math.sin(this.smoothPose[2] + dTh * yawAlpha),
      Math.cos(this.smoothPose[2] + dTh * yawAlpha)
    );
    this.smoothPose = [nextX, nextY, nextTh];

    // Continuously grow smooth trail directly behind the interpolated rover in Live mode
    const lastTr = this.trail[this.trail.length - 1];
    if (!lastTr) {
      this.trail.push([nextX, nextY]);
    } else {
      const segD = Math.hypot(nextX - lastTr[0], nextY - lastTr[1]);
      if (segD >= 0.025 && segD < 0.75) {
        this.trail.push([nextX, nextY]);
        if (this.trail.length > 1600) this.trail.shift();
      }
    }
    return this.smoothPose;
  }

  exportScreenshotPng(): boolean {
    const view = this.ui.viewDimension;
    const c2 = this.canvas2d;
    const c3 = this.canvas3d;
    const sources: { canvas: HTMLCanvasElement; title: string }[] = [];

    if ((view === '3d' || view === 'split') && c3 && c3.width > 0) {
      sources.push({ canvas: c3, title: `3D 立体激光视图 (${this.ui.camera3dPreset.toUpperCase()})` });
    }
    if ((view === '2d' || view === 'split') && c2 && c2.width > 0) {
      sources.push({ canvas: c2, title: '2D 战术栅格与 A* 沙盘' });
    }
    if (sources.length === 0) return false;

    const gap = sources.length > 1 ? 16 : 0;
    const headerH = 54;
    const totalW = sources.reduce((acc, s) => acc + s.canvas.width, 0) + gap * (sources.length - 1);
    const maxH = Math.max(...sources.map((s) => s.canvas.height));

    const out = document.createElement('canvas');
    out.width = totalW;
    out.height = maxH + headerH;
    const ctx = out.getContext('2d');
    if (!ctx) return false;

    ctx.fillStyle = '#060a12';
    ctx.fillRect(0, 0, out.width, out.height);

    // Header banner watermark for reports / slides
    ctx.fillStyle = '#0f172a';
    ctx.fillRect(0, 0, out.width, headerH - 2);
    ctx.fillStyle = '#22d3ee';
    ctx.fillRect(0, headerH - 2, out.width, 2);

    ctx.fillStyle = '#f1f5f9';
    ctx.font = 'bold 20px ui-sans-serif, system-ui, "Microsoft YaHei", sans-serif';
    ctx.fillText('EBU6470U · STM32F446RE 全嵌入式激光雷达迷宫导航', 20, 33);

    const m = this.ui.metrics;
    const summaryText = `模式: ${this.ui.mode.toUpperCase()}  |  起点(${this.ui.startCell.join(',')})→终点(${this.ui.goalCell.join(',')})  |  耗时 ${m.elapsedS.toFixed(1)}s  |  里程 ${m.distanceM.toFixed(2)}m  |  探索率 ${m.exploredPct.toFixed(1)}%`;
    ctx.fillStyle = '#94a3b8';
    ctx.font = '15px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'right';
    ctx.fillText(summaryText, out.width - 20, 33);
    ctx.textAlign = 'left';

    let xCursor = 0;
    for (const s of sources) {
      ctx.drawImage(s.canvas, xCursor, headerH);
      ctx.fillStyle = 'rgba(15, 23, 42, 0.78)';
      ctx.fillRect(xCursor + 14, headerH + 14, 250, 30);
      ctx.fillStyle = '#67e8f9';
      ctx.font = 'bold 14px ui-sans-serif, system-ui, sans-serif';
      ctx.fillText(s.title, xCursor + 24, headerH + 34);
      xCursor += s.canvas.width + gap;
    }

    const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
    const link = document.createElement('a');
    link.download = `EBU6470U_LiDAR_Rover_${view.toUpperCase()}_${stamp}.png`;
    link.href = out.toDataURL('image/png');
    link.click();
    return true;
  }

  private pushLaserHits(pose: [number, number, number], rays: number[], maxRange = 3.82) {
    const now = performance.now();
    const n = rays.length;
    const [rx, ry, rth] = pose;
    for (let i = 0; i < n; i++) {
      const r = rays[i];
      if (r <= 0.05 || r >= maxRange) continue;
      const a = rth + (i * Math.PI * 2) / n;
      this.laserHits.push({
        x: rx + r * Math.cos(a),
        y: ry + r * Math.sin(a),
        bornMs: now,
      });
    }
    if (this.laserHits.length > 1300) {
      this.laserHits.splice(0, this.laserHits.length - 1300);
    }
  }

  private handleServerMessage(msg: any) {
    switch (msg.type) {
      case 'status': {
        this.updateUi({
          mode: msg.mode,
          lastLidarFrame: msg.mode === 'live' && msg.serial_connected ? this.ui.lastLidarFrame : null,
          serialConnected: msg.serial_connected,
          serialPort: msg.serial_port,
          serialBaud: msg.serial_baud,
          startSetSinceConnect: msg.start_set_since_connect,
          autoMapOnDone: msg.auto_map_on_done ?? true,
          autoMapLivePoll: msg.auto_map_live_poll ?? false,
          autoReturnOnDone: msg.auto_return_on_done ?? true,
          legLabel: msg.leg_label ?? 'idle',
          telemetrySilenceS: msg.telemetry_silence_s ?? 0,
          simSeed: msg.sim_seed,
          simSpeed: msg.sim_speed,
          guard: msg.guard,
          ports: msg.ports || [],
          sessions: msg.sessions || [],
        });
        break;
      }
      case 'telemetry_silence': {
        this.updateUi({ telemetrySilenceS: Number(msg.silence_s || 0) });
        break;
      }
      case 'maze': {
        this.mazeSegments = msg.segments || [];
        this.mazeVersion++;
        this.clearTrailAndHits();
        this.ui.completionSummary = null;
        this.emitUi(true);
        break;
      }
      case 'map': {
        if (typeof msg.rle === 'string') {
          decodeMapRle(msg.rle, this.mapGrid);
          const src = (msg.map_source as typeof this.ui.activeMapSource) || (this.ui.mode === 'sim' ? 'sim_onboard' : 'host_l36');
          this.ui.activeMapSource = src;

          if (typeof msg.host_rle === 'string') {
            decodeMapRle(msg.host_rle, this.hostMapGrid);
            this.ui.hostMapOcc = Number(msg.host_occ ?? 0);
          } else if (this.ui.mode !== 'sim' && this.seenLidar36InSession && this.ui.latestFrame?.state !== 'DONE') {
            // Backward-compatible classification for older archived live .jsonl sessions
            decodeMapRle(msg.rle, this.hostMapGrid);
            this.ui.hostMapOcc = Number(msg.occ ?? 0);
          }

          if (typeof msg.stm32_rle === 'string') {
            decodeMapRle(msg.stm32_rle, this.stm32MapGrid);
            this.ui.stm32MapOcc = Number(msg.stm32_occ ?? 0);
            if (msg.stm32_kind) this.ui.stm32MapKind = String(msg.stm32_kind);
            if (msg.stm32_ts) this.ui.stm32MapTs = String(msg.stm32_ts);
          } else if (this.ui.mode === 'sim' || (this.ui.latestFrame?.state === 'DONE' && Number(msg.occ ?? 0) > 80)) {
            // C-Sim onboard OGM or post-DONE B/D readback in older archived .jsonl sessions
            decodeMapRle(msg.rle, this.stm32MapGrid);
            this.ui.stm32MapOcc = Number(msg.occ ?? 0);
            this.ui.stm32MapKind = this.ui.mode === 'sim' ? 'SIM_OGM96' : 'MB48';
          }

          this.mapVersion++;
          this.ui.metrics = {
            ...this.ui.metrics,
            exploredPct: computeArenaExploredPct(this.mapGrid),
          };
          this.emitUi(false);
        }
        break;
      }
      case 'lidar36': {
        if (typeof msg.raw === 'string' && typeof msg.ts === 'string') {
          this.updateUi({ lastLidarFrame: { raw: msg.raw, ts: msg.ts } });
        }
        if (Array.isArray(msg.rays)) {
          this.seenLidar36InSession = true;
          this.liveRays = msg.rays;
          this.liveRayMode = 'live36';
          const pose = this.getDisplayPose(performance.now());
          this.pushLaserHits(pose, msg.rays);
        }
        break;
      }
      case 'knob_state': {
        const raw = Number(msg.raw ?? this.ui.knobState.raw);
        const permille = Number(msg.permille ?? this.ui.knobState.permille);
        const enabled = Boolean(msg.enabled ?? this.ui.knobState.enabled);
        this.ui.knobState = { enabled, raw, permille };
        if (this.ui.latestFrame) {
          this.ui.latestFrame = {
            ...this.ui.latestFrame,
            knob_raw: raw,
            knob_permille: permille,
            knob_enabled: enabled,
          };
        }
        if (this.telemetry.length > 0) {
          const last = this.telemetry[this.telemetry.length - 1];
          last.knobRaw = raw;
          last.knobPermille = permille;
        }
        this.emitUi(true);
        break;
      }
      case 'fault_event': {
        const fs = Number(msg.fs ?? 0);
        const fsHex = String(msg.fs_hex || `0x${fs.toString(16).padStart(2, '0')}`);
        const curT = this.benchStartedMs === null
          ? (this.ui.latestFrame?.t ?? 0)
          : (performance.now() - this.benchStartedMs) / 1000;
        if (fs !== 0) {
          this.ui.faultMilestones = {
            ...this.ui.faultMilestones,
            faultCodeAt: {
              t: curT,
              fs,
              fsHex,
              label: decodeFaultBits(fs),
            },
          };
        }
        this.emitUi(true);
        break;
      }
      case 'view12': {
        if (Array.isArray(msg.sectors)) {
          this.liveRays = msg.sectors;
          this.liveRayMode = 'view12';
        }
        break;
      }
      case 'reference_path': {
        this.referencePath = msg.points || [];
        this.emitUi(true);
        break;
      }
      case 'handshake': {
        if (msg.stage === 'waiting' && msg.step === 1) {
          const isFresh = String(msg.cmd || '').startsWith('S ');
          this.ui.completionSummary = null;
          if (isFresh) {
            this.clearTrailAndHits(true);
            this.mapGrid.fill(0);
            this.hostMapGrid.fill(0);
            this.stm32MapGrid.fill(0);
            this.ui.hostMapOcc = 0;
            this.ui.stm32MapOcc = 0;
            this.ui.stm32MapKind = null;
            this.ui.stm32MapTs = null;
            this.mapVersion++;
          } else if (this.ui.legLabel !== 'return') {
            this.clearTrailAndHits(true);
          }
        }
        this.updateUi({ handshake: msg });
        break;
      }
      case 'guard_alert': {
        this.updateUi({ guardAlert: { reason: msg.reason, ts: msg.ts } });
        break;
      }
      case 'replay_info': {
        if (msg.index === 0) {
          this.clearTrailAndHits(true);
          this.mapGrid.fill(0);
          this.hostMapGrid.fill(0);
          this.stm32MapGrid.fill(0);
          this.ui.hostMapOcc = 0;
          this.ui.stm32MapOcc = 0;
          this.ui.stm32MapKind = null;
          this.ui.stm32MapTs = null;
          this.mapVersion++;
          this.ui.completionSummary = null;
        }
        this.updateUi({
          replay: {
            name: msg.name,
            total: msg.total,
            index: msg.index,
            playing: msg.playing,
          },
        });
        break;
      }
      case 'terminal': {
        const ts = new Date().toLocaleTimeString('zh-CN', { hour12: false });
        this.terminalLines.push({ dir: msg.dir, line: msg.line, ts });
        if (this.terminalLines.length > 250) {
          this.terminalLines.splice(0, this.terminalLines.length - 250);
        }
        if (this.ui.drawerOpen && this.ui.drawerTab === 'terminal') {
          this.emitUi(false);
        }
        break;
      }
      case 'frame': {
        const frame = msg as RoverFrame;
        this.lastFrameRecvMs = performance.now();
        if (this.ui.telemetrySilenceS > 0) {
          this.ui.telemetrySilenceS = 0;
        }
        const p = frame.true_pose || frame.pose;
        if (p) {
          if (this.lastPoseForDist) {
            const stepD = Math.hypot(p[0] - this.lastPoseForDist[0], p[1] - this.lastPoseForDist[1]);
            if (stepD < 0.6) {
              this.travelAccumM += stepD;
            } else {
              this.trail = [];
              this.travelAccumM = 0;
            }
          }
          this.lastPoseForDist = [p[0], p[1]];

          // In Live mode trail is grown smoothly inside getDisplayPose(); only seed initial point here
          if (this.ui.mode !== 'live' || this.trail.length === 0) {
            const last = this.trail[this.trail.length - 1];
            if (!last || Math.hypot(p[0] - last[0], p[1] - last[1]) >= 0.025) {
              this.trail.push([p[0], p[1]]);
              if (this.trail.length > 1600) this.trail.shift();
            }
          }
        }
        if (Array.isArray(frame.rays) && frame.rays.length > 0) {
          this.liveRays = frame.rays;
          this.liveRayMode = 'full72';
          this.pushLaserHits(p || frame.pose, frame.rays);
        }

        // Sync potentiometer knob state from telemetry frame
        const knobRaw = Number(frame.knob_raw ?? this.ui.knobState.raw ?? 0);
        const knobPermille = Number(frame.knob_permille ?? this.ui.knobState.permille ?? 1000);
        const knobEnabled =
          typeof frame.knob_enabled === 'boolean' ? frame.knob_enabled : this.ui.knobState.enabled;
        this.ui.knobState = { enabled: knobEnabled, raw: knobRaw, permille: knobPermille };

        // Authoritative Left / Right Target & Measured Wheel Speeds (m/s)
        // Wheelbase B = 0.160 m => v_L = v - 0.08*w, v_R = v + 0.08*w
        let vTargetL = 0;
        let vTargetR = 0;
        if (Array.isArray(frame.wheel_target) && frame.wheel_target.length === 2) {
          vTargetL = frame.wheel_target[0];
          vTargetR = frame.wheel_target[1];
        } else if (frame.run === 1 && (frame.fs ?? 0) === 0 && (frame.estop ?? 0) === 0) {
          const cap = 0.74 * (knobEnabled ? knobPermille / 1000 : 1);
          vTargetL = Math.max(-cap, Math.min(cap, frame.cmd[0] - 0.08 * frame.cmd[1]));
          vTargetR = Math.max(-cap, Math.min(cap, frame.cmd[0] + 0.08 * frame.cmd[1]));
        }

        let vMeasL = 0;
        let vMeasR = 0;
        if (Array.isArray(frame.wheel_meas) && frame.wheel_meas.length === 2) {
          vMeasL = frame.wheel_meas[0];
          vMeasR = frame.wheel_meas[1];
        } else if (Array.isArray(frame.wd_delta) && frame.wd_delta.length === 2) {
          let dtHw = 1.0;
          if (
            typeof frame.imu_samples === 'number' &&
            this.prevSampleImu !== null &&
            frame.imu_samples - this.prevSampleImu >= 30 &&
            frame.imu_samples - this.prevSampleImu <= 300
          ) {
            dtHw = (frame.imu_samples - this.prevSampleImu) * 0.01;
          } else if (this.prevSampleT !== null && frame.t > this.prevSampleT + 0.25) {
            dtHw = Math.min(2.5, frame.t - this.prevSampleT);
          }
          vMeasL = frame.wd_delta[0] / dtHw;
          vMeasR = frame.wd_delta[1] / dtHw;
        } else if (
          this.prevSampleWd !== null &&
          this.prevSampleT !== null &&
          frame.t > this.prevSampleT + 1e-4
        ) {
          const dtS = frame.t - this.prevSampleT;
          vMeasL = (frame.wd[0] - this.prevSampleWd[0]) / dtS;
          vMeasR = (frame.wd[1] - this.prevSampleWd[1]) / dtS;
        } else if (Array.isArray(frame.vel) && frame.vel.length === 2) {
          vMeasL = frame.vel[0] - 0.08 * frame.vel[1];
          vMeasR = frame.vel[0] + 0.08 * frame.vel[1];
        }

        if (typeof frame.imu_samples === 'number') this.prevSampleImu = frame.imu_samples;
        this.prevSampleT = frame.t;
        this.prevSampleWd = [frame.wd[0], frame.wd[1]];

        // LiDAR scan counter & stall detection + Fault-stop 4-step causal milestone tracker
        const benchActive = (frame.bench_duty ?? -1) >= 0;
        const activeFlag = (frame.run === 1 || benchActive) ? 1 : 0;
        if (benchActive && this.prevRunFlag === 0) this.benchStartedMs = performance.now();
        if (frame.run === 1) this.benchStartedMs = null;
        const sampleTime = this.benchStartedMs === null ? frame.t : (performance.now() - this.benchStartedMs) / 1000;
        const lidScans = Number(frame.lid_scans ?? 0);
        const lidDelta =
          this.prevLidScans !== null && lidScans >= this.prevLidScans ? lidScans - this.prevLidScans : 0;
        if (this.prevLidScans !== null && lidScans === this.prevLidScans && (activeFlag === 1 || (frame.fs ?? 0) !== 0)) {
          this.lidStallStreak += 1;
        } else if (lidDelta > 0) {
          this.lidStallStreak = 0;
        }
        this.prevLidScans = lidScans;
        const lidStalled = this.lidStallStreak >= (this.ui.mode === 'sim' ? 5 : 1) && ((frame.fs & 0x04) !== 0 || this.lidStallStreak >= 2);

        const maxWheelAbs = Math.max(Math.abs(vMeasL), Math.abs(vMeasR));
        if (activeFlag === 1 && maxWheelAbs > this.peakWheelSpeedMps) {
          this.peakWheelSpeedMps = maxWheelAbs;
        }

        const fm = { ...this.ui.faultMilestones };
        if (lidStalled && !fm.lidarStallAt) {
          fm.lidarStallAt = { t: sampleTime, scans: lidScans };
        }
        const curFs = Number(frame.fs ?? 0);
        const curEstop = Number(frame.estop ?? 0);
        if ((curFs !== 0 || curEstop !== 0) && (this.prevFsVal === 0 || !fm.faultCodeAt)) {
          fm.faultCodeAt = {
            t: sampleTime,
            fs: curFs,
            fsHex: frame.fs_hex || `0x${curFs.toString(16).padStart(2, '0')}`,
            label: decodeFaultBits(curFs, curEstop),
          };
        }
        if (this.prevRunFlag === 1 && activeFlag === 0) {
          fm.runZeroAt = { t: sampleTime };
        }
        if (
          (fm.runZeroAt || fm.faultCodeAt) &&
          !fm.wheelsZeroAt &&
          activeFlag === 0 &&
          maxWheelAbs <= 0.025 &&
          this.peakWheelSpeedMps > 0.04
        ) {
          fm.wheelsZeroAt = { t: sampleTime, peakBeforeMps: this.peakWheelSpeedMps };
        }
        if (curFs === 0 && curEstop === 0 && activeFlag === 1 && this.prevRunFlag === 0) {
          // Starting a clean active run clears old fault stop milestones
          fm.lidarStallAt = null;
          fm.faultCodeAt = null;
          fm.runZeroAt = null;
          fm.wheelsZeroAt = null;
          this.peakWheelSpeedMps = maxWheelAbs;
        }
        this.ui.faultMilestones = fm;
        this.prevRunFlag = activeFlag;
        this.prevFsVal = curFs;

        const pathLen =
          typeof frame.path_len === 'number'
            ? frame.path_len
            : Array.isArray(frame.path)
              ? frame.path.length
              : 0;

        this.telemetry.push({
          t: sampleTime,
          gz: frame.gz,
          gpk: frame.gpk,
          hz: frame.hz,
          wdL: frame.wd[0],
          wdR: frame.wd[1],
          vTargetL: Number(vTargetL.toFixed(3)),
          vTargetR: Number(vTargetR.toFixed(3)),
          vMeasL: Number(vMeasL.toFixed(3)),
          vMeasR: Number(vMeasR.toFixed(3)),
          lidScans,
          lidDelta,
          lidStalled,
          fs: curFs,
          fsHex: frame.fs_hex || '0x00',
          run: activeFlag,
          knobRaw,
          knobPermille,
          mapOcc: frame.map_occ ?? 0,
          pathLen,
        });
        if (this.telemetry.length > 240) this.telemetry.shift();

        // Update mission KPIs
        if (frame.run === 1 && this.legStartTimeS === null) {
          this.legStartTimeS = frame.t;
        }
        const elapsed =
          this.legStartTimeS !== null && frame.t >= this.legStartTimeS
            ? frame.t - this.legStartTimeS
            : frame.t;
        const gx = frame.goal?.[0] ?? cellToWorld(this.ui.goalCell[0], this.ui.goalCell[1])[0];
        const gy = frame.goal?.[1] ?? cellToWorld(this.ui.goalCell[0], this.ui.goalCell[1])[1];
        const poseXY = p || frame.pose;
        const remainM = Math.hypot(gx - poseXY[0], gy - poseXY[1]);
        const speed = frame.vel ? Math.abs(frame.vel[0]) : Math.abs(frame.cmd[0]);

        // Compute authoritative outbound (et) and return (rt) timers from STM32/C-Sim,
        // falling back to live elapsed clock while the active leg is still in progress.
        const fwExit = Number(frame.exit_time_s ?? 0);
        const fwRet = Number(frame.return_time_s ?? 0);
        let exitTimeS = fwExit > 0 ? fwExit : this.ui.metrics.exitTimeS;
        let returnTimeS = fwRet > 0 ? fwRet : this.ui.metrics.returnTimeS;
        if (frame.state === 'TO_EXIT' && frame.run === 1 && fwExit <= 0) {
          exitTimeS = Math.max(0, elapsed);
          returnTimeS = 0;
        } else if (frame.state === 'RETURN' && frame.run === 1 && fwRet <= 0) {
          if (exitTimeS <= 0) exitTimeS = this.ui.metrics.exitTimeS;
          returnTimeS = Math.max(0, elapsed - exitTimeS);
        }
        const totalDisplayS =
          fwExit > 0 && fwRet > 0
            ? fwExit + fwRet
            : Math.max(0, elapsed, exitTimeS + returnTimeS);

        this.ui.metrics = {
          elapsedS: Number(totalDisplayS.toFixed(1)),
          exitTimeS: Number(exitTimeS.toFixed(1)),
          returnTimeS: Number(returnTimeS.toFixed(1)),
          distanceM: Number(this.travelAccumM.toFixed(2)),
          exploredPct: this.ui.metrics.exploredPct,
          speedMps: Number(speed.toFixed(2)),
          goalRemainM: Number(remainM.toFixed(2)),
          collisions: frame.collisions ?? 0,
          replans: frame.replans ?? 0,
        };

        // Detect transition into DONE to trigger arrival summary card (skip premature card while auto-return is pending)
        const isNowDone = frame.state === 'DONE' && (frame.run === 0 || this.ui.mode === 'live');
        const waitingAutoReturn =
          this.ui.autoReturnOnDone && this.ui.legLabel === 'outbound' && fwRet <= 0;
        if (
          isNowDone &&
          !waitingAutoReturn &&
          ((this.wasRunning && this.travelAccumM > 0.12) || (fwExit > 0 && fwRet > 0 && !this.ui.completionSummary))
        ) {
          this.ui.completionSummary = {
            startCell: worldToCell(frame.start[0], frame.start[1]),
            goalCell: worldToCell(gx, gy),
            elapsedS: this.ui.metrics.elapsedS,
            exitTimeS: this.ui.metrics.exitTimeS,
            returnTimeS: this.ui.metrics.returnTimeS,
            distanceM: this.ui.metrics.distanceM,
            exploredPct: this.ui.metrics.exploredPct,
            replans: this.ui.metrics.replans,
            collisions: this.ui.metrics.collisions,
            finalPose: frame.pose,
            mode: this.ui.mode,
          };
          const legDesc =
            this.ui.metrics.returnTimeS > 0
              ? `往返完成 · 去程 ${this.ui.metrics.exitTimeS.toFixed(1)}s / 回程 ${this.ui.metrics.returnTimeS.toFixed(1)}s`
              : `已抵达目标格 (${worldToCell(gx, gy).join(',')}) · 用时 ${this.ui.metrics.elapsedS.toFixed(1)}s`;
          this.ui.handshake = {
            stage: 'idle',
            detail: legDesc,
          };
        }
        this.wasRunning = frame.run === 1 && frame.state !== 'DONE';
        this.ui.latestFrame = frame;
        this.emitUi(false);
        break;
      }
    }
  }
}

export const roverStore = new RoverWorldStore();

export function useRoverUi() {
  return useSyncExternalStore(roverStore.subscribe, roverStore.getSnapshot);
}
