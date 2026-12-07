import { useSyncExternalStore } from 'react';

export type DataSourceMode = 'sim' | 'live' | 'replay';
export type ViewDimensionMode = '2d' | '3d'; // Reserved seam for future Three.js 3D view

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
  front: number;
  left: number;
  right: number;
  min_wall?: number;
  gz: number;
  gpk: number;
  wd: [number, number];
  hz: number;
  map_occ: number;
  replans?: number;
  collisions?: number;
  path?: [number, number][];
  path_idx?: number;
  rays?: number[];
  ray_mode?: 'full72' | 'live36' | 'view12' | 'sectors3';
  fs: number;
  fs_hex: string;
  rst: string;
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

export const MAP_W = 96;
export const MAP_H = 96;
export const MAP_OX = -0.65;
export const MAP_OY = -0.65;
export const MAP_RES = 0.05;
export const ARENA_M = 3.50;
export const CELL_M = 0.70;

export function cellToWorld(row: number, col: number): [number, number] {
  const c = Math.max(0, Math.min(4, Math.round(col)));
  const r = Math.max(0, Math.min(4, Math.round(row)));
  return [Number(((c + 0.5) * CELL_M).toFixed(2)), Number(((4 - r + 0.5) * CELL_M).toFixed(2))];
}

export function worldToCell(x: number, y: number): [number, number] {
  const col = Math.max(0, Math.min(4, Math.floor(x / CELL_M)));
  const cy = Math.max(0, Math.min(4, Math.floor(y / CELL_M)));
  return [4 - cy, col];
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

/**
 * Shared real-time world state bus designed so both the 2D tactical canvas and
 * a future Three.js 3D renderer consume the exact same geometry buffers.
 */
class RoverWorldStore {
  // High-frequency Canvas buffers (mutated in-place for 60 FPS zero-GC rendering)
  mapGrid = new Uint8Array(MAP_W * MAP_H);
  mazeSegments: [number, number, number, number][] = [];
  laserHits: LaserHit[] = [];
  trail: [number, number][] = [];
  referencePath: [number, number][] = [];
  liveRays: number[] = [];
  liveRayMode: 'full72' | 'live36' | 'view12' | 'sectors3' = 'sectors3';
  telemetry: TelemetrySample[] = [];
  terminalLines: { dir: 'tx' | 'rx'; line: string; ts: string }[] = [];

  // UI reactive snapshot (notifies React components)
  ui = {
    wsConnected: false,
    mode: 'sim' as DataSourceMode,
    viewDimension: '2d' as ViewDimensionMode,
    serialConnected: false,
    serialPort: 'COM7',
    serialBaud: 9600,
    startSetSinceConnect: false,
    ports: [] as { port: string; desc: string }[],
    sessions: [] as { name: string; size_kb: number; mtime: string }[],
    simSeed: 1,
    simSpeed: 1.0,
    showTruthWalls: true,
    showLaserRays: true,
    showPpiScope: true,
    wallEditMode: false,
    startCell: [4, 0] as [number, number],
    goalCell: [0, 4] as [number, number],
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
    latestFrame: null as RoverFrame | null,
    drawerOpen: false,
    drawerTab: 'sim' as 'sim' | 'acceptance' | 'terminal',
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

  clearTrailAndHits() {
    this.trail = [];
    this.laserHits = [];
    this.telemetry = [];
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
    if (this.laserHits.length > 1200) {
      this.laserHits.splice(0, this.laserHits.length - 1200);
    }
  }

  private handleServerMessage(msg: any) {
    switch (msg.type) {
      case 'status': {
        this.updateUi({
          mode: msg.mode,
          serialConnected: msg.serial_connected,
          serialPort: msg.serial_port,
          serialBaud: msg.serial_baud,
          startSetSinceConnect: msg.start_set_since_connect,
          simSeed: msg.sim_seed,
          simSpeed: msg.sim_speed,
          guard: msg.guard,
          ports: msg.ports || [],
          sessions: msg.sessions || [],
        });
        break;
      }
      case 'maze': {
        this.mazeSegments = msg.segments || [];
        this.clearTrailAndHits();
        this.emitUi(true);
        break;
      }
      case 'map': {
        if (typeof msg.rle === 'string') {
          decodeMapRle(msg.rle, this.mapGrid);
        }
        break;
      }
      case 'lidar36': {
        if (Array.isArray(msg.rays)) {
          this.liveRays = msg.rays;
          this.liveRayMode = 'live36';
          const pose = this.ui.latestFrame?.pose;
          if (pose) this.pushLaserHits(pose, msg.rays);
        }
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
        if (msg.stage === 'waiting' && msg.step === 1 && String(msg.cmd || '').startsWith('S ')) {
          this.clearTrailAndHits();
          this.mapGrid.fill(0);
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
          this.trail = [];
          this.laserHits = [];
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
        const p = frame.true_pose || frame.pose;
        if (p) {
          const last = this.trail[this.trail.length - 1];
          if (!last || Math.hypot(p[0] - last[0], p[1] - last[1]) >= 0.025) {
            if (last && Math.hypot(p[0] - last[0], p[1] - last[1]) > 0.9) {
              this.trail = [];
            }
            this.trail.push([p[0], p[1]]);
            if (this.trail.length > 1500) this.trail.shift();
          }
        }
        if (Array.isArray(frame.rays) && frame.rays.length > 0) {
          this.liveRays = frame.rays;
          this.liveRayMode = 'full72';
          this.pushLaserHits(p || frame.pose, frame.rays);
        }
        this.telemetry.push({
          t: frame.t,
          gz: frame.gz,
          gpk: frame.gpk,
          hz: frame.hz,
          wdL: frame.wd[0],
          wdR: frame.wd[1],
        });
        if (this.telemetry.length > 180) this.telemetry.shift();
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
