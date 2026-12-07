import React, { useEffect, useRef, useState } from 'react';
import {
  ARENA_M,
  CELL_M,
  MAP_H,
  MAP_OX,
  MAP_OY,
  MAP_RES,
  MAP_W,
  cellToWorld,
  roverStore,
  useRoverUi,
} from '../store/roverStore';

const VIEW_MIN = -0.28;
const VIEW_MAX = 3.78;
const VIEW_SPAN = VIEW_MAX - VIEW_MIN;

export const LidarArena2D: React.FC = () => {
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const containerRef = useRef<HTMLDivElement | null>(null);
  const ui = useRoverUi();
  const [hoverInfo, setHoverInfo] = useState<{
    row: number;
    col: number;
    wx: number;
    wy: number;
    wallHit?: { kind: 'v' | 'h'; x: number; y: number; px1: number; py1: number; px2: number; py2: number };
  } | null>(null);

  const hoverRef = useRef(hoverInfo);
  hoverRef.current = hoverInfo;
  const uiRef = useRef(ui);
  uiRef.current = ui;

  const getTransform = (width: number, height: number) => {
    const pad = 26;
    const size = Math.max(120, Math.min(width - pad * 2, height - pad * 2));
    const ox = (width - size) * 0.5;
    const oy = (height - size) * 0.5;
    const scale = size / VIEW_SPAN;
    const toPx = (wx: number, wy: number): [number, number] => [
      ox + (wx - VIEW_MIN) * scale,
      oy + (VIEW_MAX - wy) * scale,
    ];
    const toWorld = (px: number, py: number): [number, number] => [
      VIEW_MIN + (px - ox) / scale,
      VIEW_MAX - (py - oy) / scale,
    ];
    return { size, ox, oy, scale, toPx, toWorld };
  };

  useEffect(() => {
    let rafId = 0;

    const render = (now: number) => {
      const canvas = canvasRef.current;
      const parent = containerRef.current;
      if (!canvas || !parent) {
        rafId = requestAnimationFrame(render);
        return;
      }

      const dpr = window.devicePixelRatio || 1;
      const rect = parent.getBoundingClientRect();
      const w = Math.floor(rect.width);
      const h = Math.floor(rect.height);
      if (canvas.width !== Math.floor(w * dpr) || canvas.height !== Math.floor(h * dpr)) {
        canvas.width = Math.floor(w * dpr);
        canvas.height = Math.floor(h * dpr);
      }

      const ctx = canvas.getContext('2d');
      if (!ctx) {
        rafId = requestAnimationFrame(render);
        return;
      }

      ctx.save();
      ctx.scale(dpr, dpr);

      // Background subtle radial atmosphere
      ctx.fillStyle = '#060a12';
      ctx.fillRect(0, 0, w, h);
      const bgGrad = ctx.createRadialGradient(w * 0.5, h * 0.5, 40, w * 0.5, h * 0.5, Math.max(w, h) * 0.65);
      bgGrad.addColorStop(0, 'rgba(14, 30, 56, 0.48)');
      bgGrad.addColorStop(1, 'rgba(6, 10, 18, 0.0)');
      ctx.fillStyle = bgGrad;
      ctx.fillRect(0, 0, w, h);

      const { scale, toPx } = getTransform(w, h);
      const state = uiRef.current;
      const frame = state.latestFrame;

      // 1. Occupancy Grid Map (96 x 96 @ 5 cm)
      const cellPx = Math.max(1.2, MAP_RES * scale);
      const grid = roverStore.mapGrid;
      for (let gy = 0; gy < MAP_H; gy++) {
        const wy = MAP_OY + (gy + 1) * MAP_RES;
        if (wy < VIEW_MIN || wy - MAP_RES > VIEW_MAX) continue;
        for (let gx = 0; gx < MAP_W; gx++) {
          const v = grid[gy * MAP_W + gx];
          if (v === 0) continue;
          const wx = MAP_OX + gx * MAP_RES;
          if (wx < VIEW_MIN || wx + MAP_RES > VIEW_MAX) continue;
          const [px, py] = toPx(wx, wy);
          if (v === 3) {
            ctx.fillStyle = 'rgba(251, 113, 133, 0.88)';
            ctx.fillRect(px, py, cellPx + 0.4, cellPx + 0.4);
          } else if (v === 2) {
            ctx.fillStyle = 'rgba(14, 116, 144, 0.20)';
            ctx.fillRect(px, py, cellPx + 0.3, cellPx + 0.3);
          } else if (v === 1) {
            ctx.fillStyle = 'rgba(14, 116, 144, 0.10)';
            ctx.fillRect(px, py, cellPx + 0.3, cellPx + 0.3);
          }
        }
      }

      // 2. 5x5 Arena Grid (0.00 .. 3.50 m, 0.70 m cells)
      const [ax0, ay0] = toPx(0, ARENA_M);
      const arenaPx = ARENA_M * scale;
      ctx.strokeStyle = 'rgba(56, 189, 248, 0.25)';
      ctx.lineWidth = 1.5;
      ctx.strokeRect(ax0, ay0, arenaPx, arenaPx);

      ctx.font = '600 11px ui-monospace, SFMono-Regular, Menlo, Consolas, monospace';
      for (let i = 0; i <= 5; i++) {
        const m = i * CELL_M;
        const [vx, vyTop] = toPx(m, ARENA_M);
        const [, vyBot] = toPx(m, 0);
        ctx.strokeStyle = i === 0 || i === 5 ? 'rgba(56, 189, 248, 0.32)' : 'rgba(148, 163, 184, 0.13)';
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(vx, vyTop);
        ctx.lineTo(vx, vyBot);
        ctx.stroke();

        const [hxLeft, hy] = toPx(0, m);
        const [hxRight] = toPx(ARENA_M, m);
        ctx.beginPath();
        ctx.moveTo(hxLeft, hy);
        ctx.lineTo(hxRight, hy);
        ctx.stroke();

        // Axis ruler labels
        ctx.fillStyle = 'rgba(148, 163, 184, 0.55)';
        ctx.textAlign = 'center';
        ctx.fillText(`${m.toFixed(1)}m`, vx, vyBot + 15);
        ctx.textAlign = 'right';
        ctx.fillText(`${m.toFixed(1)}`, hxLeft - 7, hy + 4);
      }

      // Cell coordinate labels (row, col)
      ctx.textAlign = 'left';
      for (let r = 0; r < 5; r++) {
        for (let c = 0; c < 5; c++) {
          const wx = c * CELL_M;
          const wy = (5 - r) * CELL_M;
          const [cx, cy] = toPx(wx, wy);
          const isHover = hoverRef.current && hoverRef.current.row === r && hoverRef.current.col === c;
          if (isHover && !state.wallEditMode) {
            ctx.fillStyle = 'rgba(34, 211, 238, 0.08)';
            ctx.fillRect(cx + 1, cy + 1, CELL_M * scale - 2, CELL_M * scale - 2);
          }
          ctx.fillStyle = isHover ? 'rgba(103, 232, 249, 0.92)' : 'rgba(148, 163, 184, 0.38)';
          ctx.font = '500 10.5px ui-monospace, Consolas, monospace';
          ctx.fillText(`(${r},${c})`, cx + 6, cy + 15);
        }
      }

      // 3. Sim Ground-Truth Maze Walls (optional overlay)
      if (state.showTruthWalls && (state.mode === 'sim' || state.mode === 'replay') && roverStore.mazeSegments.length > 0) {
        ctx.save();
        ctx.strokeStyle = 'rgba(148, 163, 184, 0.34)';
        ctx.lineWidth = 3;
        ctx.lineCap = 'round';
        for (const [x1, y1, x2, y2] of roverStore.mazeSegments) {
          const [p1x, p1y] = toPx(x1, y1);
          const [p2x, p2y] = toPx(x2, y2);
          ctx.beginPath();
          ctx.moveTo(p1x, p1y);
          ctx.lineTo(p2x, p2y);
          ctx.stroke();
        }
        ctx.restore();
      }

      // Wall editor hover highlight
      if (state.wallEditMode && hoverRef.current?.wallHit) {
        const wh = hoverRef.current.wallHit;
        ctx.save();
        ctx.strokeStyle = 'rgba(250, 204, 21, 0.95)';
        ctx.lineWidth = 5;
        ctx.lineCap = 'round';
        ctx.beginPath();
        ctx.moveTo(wh.px1, wh.py1);
        ctx.lineTo(wh.px2, wh.py2);
        ctx.stroke();
        ctx.restore();
      }

      // 4. Reference C-Sim Ghost Trajectory
      if (roverStore.referencePath.length > 1) {
        ctx.save();
        ctx.strokeStyle = 'rgba(192, 132, 252, 0.55)';
        ctx.lineWidth = 2.2;
        ctx.setLineDash([6, 5]);
        ctx.beginPath();
        roverStore.referencePath.forEach(([wx, wy], i) => {
          const [px, py] = toPx(wx, wy);
          if (i === 0) ctx.moveTo(px, py);
          else ctx.lineTo(px, py);
        });
        ctx.stroke();
        ctx.restore();
      }

      // 5. Real-Time LiDAR Scan Cone, Laser Beams & Afterglow Point Cloud
      const activePose = frame ? frame.true_pose || frame.pose : cellToWorld(state.startCell[0], state.startCell[1]).concat([0]) as [number, number, number];
      const [rx, ry, rth] = activePose;
      const [rpx, rpy] = toPx(rx, ry);

      if (state.showLaserRays) {
        const rays = roverStore.liveRays;
        const rMode = roverStore.liveRayMode;

        if ((rMode === 'full72' || rMode === 'live36') && rays.length >= 12) {
          // Visibility polygon fill
          const n = rays.length;
          const coneGrad = ctx.createRadialGradient(rpx, rpy, 4, rpx, rpy, 2.2 * scale);
          coneGrad.addColorStop(0, 'rgba(34, 211, 238, 0.22)');
          coneGrad.addColorStop(0.55, 'rgba(34, 211, 238, 0.08)');
          coneGrad.addColorStop(1, 'rgba(34, 211, 238, 0.01)');

          ctx.save();
          ctx.fillStyle = coneGrad;
          ctx.beginPath();
          ctx.moveTo(rpx, rpy);
          for (let i = 0; i <= n; i++) {
            const idx = i % n;
            const dist = Math.min(rays[idx], 3.9);
            const ang = rth + (idx * Math.PI * 2) / n;
            const [hx, hy] = toPx(rx + dist * Math.cos(ang), ry + dist * Math.sin(ang));
            ctx.lineTo(hx, hy);
          }
          ctx.closePath();
          ctx.fill();

          // Individual laser beams + rotating sweep highlight
          const sweepAngle = ((now * 0.0045) % (Math.PI * 2));
          for (let i = 0; i < n; i++) {
            const dist = Math.min(rays[i], 3.9);
            const relAng = (i * Math.PI * 2) / n;
            const ang = rth + relAng;
            const [hx, hy] = toPx(rx + dist * Math.cos(ang), ry + dist * Math.sin(ang));
            let diff = Math.abs(relAng - sweepAngle);
            if (diff > Math.PI) diff = Math.PI * 2 - diff;
            const boost = diff < 0.38 ? (1 - diff / 0.38) * 0.42 : 0;
            ctx.strokeStyle = `rgba(56, 189, 248, ${(0.16 + boost).toFixed(2)})`;
            ctx.lineWidth = boost > 0.1 ? 1.4 : 0.85;
            ctx.beginPath();
            ctx.moveTo(rpx, rpy);
            ctx.lineTo(hx, hy);
            ctx.stroke();
          }
          ctx.restore();
        } else if (rMode === 'view12' && rays.length === 12) {
          // 12-sector stationary probe ring
          ctx.save();
          for (let b = 0; b < 12; b++) {
            const dist = Math.min(rays[b], 3.5);
            if (dist >= 3.45) continue;
            const a0 = rth + ((-180 + b * 30) * Math.PI) / 180;
            const a1 = rth + ((-150 + b * 30) * Math.PI) / 180;
            ctx.fillStyle = 'rgba(34, 211, 238, 0.13)';
            ctx.strokeStyle = 'rgba(34, 211, 238, 0.65)';
            ctx.lineWidth = 1.5;
            ctx.beginPath();
            ctx.moveTo(rpx, rpy);
            ctx.arc(rpx, rpy, dist * scale, -a1, -a0);
            ctx.closePath();
            ctx.fill();
            ctx.stroke();
          }
          ctx.restore();
        } else if (frame) {
          // Fallback 3-sector live sonar cones (front / left / right) for unmodified firmware
          const sectors: { dist: number; a0: number; a1: number; color: string }[] = [
            { dist: frame.front, a0: -0.42, a1: 0.42, color: frame.front < 0.30 ? '244, 63, 94' : '34, 211, 238' },
            { dist: frame.left, a0: 0.42, a1: 1.48, color: '56, 189, 248' },
            { dist: frame.right, a0: -1.48, a1: -0.42, color: '56, 189, 248' },
          ];
          ctx.save();
          for (const s of sectors) {
            const d = Math.min(s.dist, 2.5);
            if (d <= 0.02) continue;
            ctx.fillStyle = `rgba(${s.color}, 0.14)`;
            ctx.strokeStyle = `rgba(${s.color}, 0.75)`;
            ctx.lineWidth = 1.6;
            ctx.beginPath();
            ctx.moveTo(rpx, rpy);
            ctx.arc(rpx, rpy, d * scale, -(rth + s.a1), -(rth + s.a0));
            ctx.closePath();
            ctx.fill();
            ctx.stroke();
          }
          ctx.restore();
        }

        // Laser hit afterglow particles (850 ms exponential decay)
        const hits = roverStore.laserHits;
        const lifeMs = 880;
        for (let i = hits.length - 1; i >= 0; i--) {
          const age = now - hits[i].bornMs;
          if (age > lifeMs) {
            hits.splice(0, i + 1);
            break;
          }
          const alpha = Math.pow(1 - age / lifeMs, 1.7);
          const [hx, hy] = toPx(hits[i].x, hits[i].y);
          ctx.fillStyle = age < 90 ? `rgba(224, 242, 254, ${alpha.toFixed(2)})` : `rgba(34, 211, 238, ${(alpha * 0.85).toFixed(2)})`;
          const rad = age < 90 ? 2.5 : 1.8;
          ctx.beginPath();
          ctx.arc(hx, hy, rad, 0, Math.PI * 2);
          ctx.fill();
        }
      }

      // 0.25m Front Safety Braking Arc
      {
        const warn = frame && frame.front < 0.30;
        ctx.save();
        ctx.strokeStyle = warn ? 'rgba(244, 63, 94, 0.92)' : 'rgba(56, 189, 248, 0.40)';
        ctx.lineWidth = warn ? 2.4 : 1.3;
        ctx.setLineDash([3, 3]);
        ctx.beginPath();
        ctx.arc(rpx, rpy, 0.25 * scale, -(rth + 0.42), -(rth - 0.42));
        ctx.stroke();
        ctx.restore();
      }

      // 6. Planned A* Path (animated streaming dashes)
      if (frame?.path && frame.path.length > 1) {
        ctx.save();
        ctx.strokeStyle = 'rgba(250, 204, 21, 0.88)';
        ctx.lineWidth = 2.6;
        ctx.setLineDash([8, 6]);
        ctx.lineDashOffset = -(now * 0.035);
        ctx.beginPath();
        const startIdx = Math.min(frame.path_idx ?? 0, frame.path.length - 1);
        ctx.moveTo(rpx, rpy);
        for (let i = startIdx; i < frame.path.length; i++) {
          const [px, py] = toPx(frame.path[i][0], frame.path[i][1]);
          ctx.lineTo(px, py);
        }
        ctx.stroke();
        ctx.restore();
      }

      // 7. Historical Motion Trail
      if (roverStore.trail.length > 1) {
        ctx.save();
        ctx.strokeStyle = 'rgba(16, 185, 129, 0.82)';
        ctx.lineWidth = 2.4;
        ctx.lineJoin = 'round';
        ctx.beginPath();
        roverStore.trail.forEach(([tx, ty], i) => {
          const [px, py] = toPx(tx, ty);
          if (i === 0) ctx.moveTo(px, py);
          else ctx.lineTo(px, py);
        });
        ctx.stroke();
        ctx.restore();
      }

      // 8. Start Marker (S) & Pulsing Goal Beacon (E)
      const [sx, sy] = cellToWorld(state.startCell[0], state.startCell[1]);
      const [gx, gy] = cellToWorld(state.goalCell[0], state.goalCell[1]);
      const [spx, spy] = toPx(sx, sy);
      const [gpx, gpy] = toPx(gx, gy);

      // Start badge
      ctx.save();
      ctx.strokeStyle = 'rgba(16, 185, 129, 0.9)';
      ctx.fillStyle = 'rgba(16, 185, 129, 0.18)';
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.arc(spx, spy, 11, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();
      ctx.fillStyle = '#34d399';
      ctx.font = 'bold 11px ui-sans-serif, system-ui';
      ctx.textAlign = 'center';
      ctx.fillText('S', spx, spy + 4);
      ctx.restore();

      // Goal pulsing beacon
      const pulse = (now % 1600) / 1600;
      ctx.save();
      ctx.strokeStyle = `rgba(245, 158, 11, ${(1 - pulse) * 0.75})`;
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.arc(gpx, gpy, 11 + pulse * 18, 0, Math.PI * 2);
      ctx.stroke();

      ctx.strokeStyle = '#fbbf24';
      ctx.fillStyle = 'rgba(245, 158, 11, 0.24)';
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.arc(gpx, gpy, 11, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();
      ctx.fillStyle = '#fde68a';
      ctx.font = 'bold 11px ui-sans-serif, system-ui';
      ctx.textAlign = 'center';
      ctx.fillText('E', gpx, gpy + 4);
      ctx.restore();

      // 9. Estimated Pose Ghost (when Sim has both true_pose and est pose)
      if (frame?.true_pose && frame.pose) {
        const dist = Math.hypot(frame.true_pose[0] - frame.pose[0], frame.true_pose[1] - frame.pose[1]);
        if (dist > 0.02) {
          const [epx, epy] = toPx(frame.pose[0], frame.pose[1]);
          ctx.save();
          ctx.translate(epx, epy);
          ctx.rotate(-frame.pose[2]);
          ctx.strokeStyle = 'rgba(250, 204, 21, 0.45)';
          ctx.setLineDash([3, 3]);
          ctx.lineWidth = 1.4;
          ctx.beginPath();
          ctx.arc(0, 0, 0.11 * scale, 0, Math.PI * 2);
          ctx.stroke();
          ctx.restore();
        }
      }

      // 10. Rover Body (0.11 m radius chassis + dual wheels + spinning LiDAR turret)
      const bodyR = Math.max(9, 0.11 * scale);
      ctx.save();
      ctx.translate(rpx, rpy);
      ctx.rotate(-rth);

      // Outer halo
      const halo = ctx.createRadialGradient(0, 0, bodyR * 0.4, 0, 0, bodyR * 1.9);
      halo.addColorStop(0, 'rgba(34, 211, 238, 0.35)');
      halo.addColorStop(1, 'rgba(34, 211, 238, 0)');
      ctx.fillStyle = halo;
      ctx.beginPath();
      ctx.arc(0, 0, bodyR * 1.9, 0, Math.PI * 2);
      ctx.fill();

      // Left & right tyres
      ctx.fillStyle = '#1e293b';
      ctx.strokeStyle = '#64748b';
      ctx.lineWidth = 1;
      ctx.fillRect(-bodyR * 0.55, -bodyR * 1.05, bodyR * 1.1, bodyR * 0.32);
      ctx.fillRect(-bodyR * 0.55, bodyR * 0.73, bodyR * 1.1, bodyR * 0.32);

      // Chassis disc
      ctx.fillStyle = '#0f172a';
      ctx.strokeStyle = '#38bdf8';
      ctx.lineWidth = 2.2;
      ctx.beginPath();
      ctx.arc(0, 0, bodyR, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();

      // Heading arrow
      ctx.strokeStyle = '#e0f2fe';
      ctx.lineWidth = 2.2;
      ctx.beginPath();
      ctx.moveTo(-bodyR * 0.2, 0);
      ctx.lineTo(bodyR * 1.15, 0);
      ctx.lineTo(bodyR * 0.65, -bodyR * 0.4);
      ctx.moveTo(bodyR * 1.15, 0);
      ctx.lineTo(bodyR * 0.65, bodyR * 0.4);
      ctx.stroke();

      // LiDAR turret dome
      ctx.fillStyle = '#22d3ee';
      ctx.beginPath();
      ctx.arc(-bodyR * 0.1, 0, bodyR * 0.34, 0, Math.PI * 2);
      ctx.fill();

      ctx.restore();
      ctx.restore();

      rafId = requestAnimationFrame(render);
    };

    rafId = requestAnimationFrame(render);
    return () => cancelAnimationFrame(rafId);
  }, []);

  const locatePointer = (e: React.MouseEvent<HTMLCanvasElement>) => {
    const canvas = canvasRef.current;
    if (!canvas) return null;
    const rect = canvas.getBoundingClientRect();
    const px = e.clientX - rect.left;
    const py = e.clientY - rect.top;
    const { toWorld, toPx } = getTransform(rect.width, rect.height);
    const [wx, wy] = toWorld(px, py);
    if (wx < 0 || wx > ARENA_M || wy < 0 || wy > ARENA_M) return null;

    const col = Math.max(0, Math.min(4, Math.floor(wx / CELL_M)));
    const cy = Math.max(0, Math.min(4, Math.floor(wy / CELL_M)));
    const row = 4 - cy;

    // Detect internal grid wall proximity for wall editor
    let wallHit:
      | { kind: 'v' | 'h'; x: number; y: number; px1: number; py1: number; px2: number; py2: number }
      | undefined;
    const nearVx = Math.round(wx / CELL_M);
    const nearHy = Math.round(wy / CELL_M);
    const dxV = Math.abs(wx - nearVx * CELL_M);
    const dyH = Math.abs(wy - nearHy * CELL_M);

    if (dxV < 0.11 && nearVx >= 1 && nearVx <= 4) {
      const [px1, py1] = toPx(nearVx * CELL_M, cy * CELL_M);
      const [px2, py2] = toPx(nearVx * CELL_M, (cy + 1) * CELL_M);
      wallHit = { kind: 'v', x: nearVx, y: cy, px1, py1, px2, py2 };
    } else if (dyH < 0.11 && nearHy >= 1 && nearHy <= 4) {
      const [px1, py1] = toPx(col * CELL_M, nearHy * CELL_M);
      const [px2, py2] = toPx((col + 1) * CELL_M, nearHy * CELL_M);
      wallHit = { kind: 'h', x: col, y: nearHy, px1, py1, px2, py2 };
    }

    return { row, col, wx, wy, wallHit };
  };

  const handleMouseMove = (e: React.MouseEvent<HTMLCanvasElement>) => {
    setHoverInfo(locatePointer(e));
  };

  const handleClick = (e: React.MouseEvent<HTMLCanvasElement>) => {
    const info = locatePointer(e);
    if (!info) return;
    if (ui.wallEditMode && ui.mode === 'sim' && info.wallHit) {
      roverStore.send({
        action: 'sim_toggle_wall',
        kind: info.wallHit.kind,
        x: info.wallHit.x,
        y: info.wallHit.y,
      });
      return;
    }
    roverStore.updateUi({ startCell: [info.row, info.col] });
  };

  const handleContextMenu = (e: React.MouseEvent<HTMLCanvasElement>) => {
    e.preventDefault();
    const info = locatePointer(e);
    if (!info) return;
    roverStore.updateUi({ goalCell: [info.row, info.col] });
  };

  const frame = ui.latestFrame;
  const pose = frame?.pose || [0.35, 0.35, 0];
  const [curRow, curCol] = [
    Math.max(0, Math.min(4, 4 - Math.floor(pose[1] / CELL_M))),
    Math.max(0, Math.min(4, Math.floor(pose[0] / CELL_M))),
  ];

  return (
    <div ref={containerRef} className="relative w-full h-full select-none overflow-hidden">
      <canvas
        ref={canvasRef}
        onMouseMove={handleMouseMove}
        onMouseLeave={() => setHoverInfo(null)}
        onClick={handleClick}
        onContextMenu={handleContextMenu}
        className={`w-full h-full block ${ui.wallEditMode ? 'cursor-pointer' : 'cursor-crosshair'}`}
      />

      {/* Top-left floating HUD overlay */}
      <div className="absolute top-3 left-3 flex flex-col gap-1.5 pointer-events-none">
        <div className="bg-slate-950/80 backdrop-blur-md border border-slate-800/90 rounded-xl px-3.5 py-2 shadow-xl">
          <div className="flex items-center gap-3 text-xs">
            <span className="text-slate-400">当前格位</span>
            <span className="font-mono font-bold text-cyan-300 text-sm">
              ({curRow},{curCol})
            </span>
            <span className="text-slate-600">|</span>
            <span className="font-mono text-slate-200">
              x={pose[0].toFixed(2)}m · y={pose[1].toFixed(2)}m · θ={((pose[2] * 180) / Math.PI).toFixed(1)}°
            </span>
          </div>
          <div className="flex items-center gap-3 mt-1 text-[11px] text-slate-400">
            <span className="flex items-center gap-1">
              <i className="w-2 h-2 rounded-full bg-emerald-400 inline-block" /> 左键设起点 S
            </span>
            <span className="flex items-center gap-1">
              <i className="w-2 h-2 rounded-full bg-amber-400 inline-block" /> 右键设终点 E
            </span>
            <span className="flex items-center gap-1">
              <i className="w-2 h-2 rounded-full bg-rose-400 inline-block" /> 已建墙体 {frame?.map_occ ?? 0} 格
            </span>
          </div>
        </div>

        {hoverInfo && (
          <div className="bg-slate-900/85 backdrop-blur border border-cyan-500/30 rounded-lg px-2.5 py-1 text-[11px] font-mono text-cyan-200 w-fit">
            {ui.wallEditMode && hoverInfo.wallHit
              ? `点击切换墙体 [${hoverInfo.wallHit.kind.toUpperCase()} ${hoverInfo.wallHit.x},${hoverInfo.wallHit.y}]`
              : `格 (${hoverInfo.row},${hoverInfo.col}) · 格心 (${cellToWorld(hoverInfo.row, hoverInfo.col).join(', ')})m`}
          </div>
        )}
      </div>

      {/* Bottom-left layer toggles */}
      <div className="absolute bottom-3 left-3 flex items-center gap-1.5 bg-slate-950/80 backdrop-blur-md border border-slate-800 rounded-xl p-1.5 text-xs">
        <button
          onClick={() => roverStore.updateUi({ showLaserRays: !ui.showLaserRays })}
          className={`px-2.5 py-1 rounded-lg transition cursor-pointer ${
            ui.showLaserRays ? 'bg-cyan-500/20 text-cyan-300 border border-cyan-500/40' : 'text-slate-400 hover:text-slate-200'
          }`}
        >
          激光束与余辉
        </button>
        {(ui.mode === 'sim' || ui.mode === 'replay') && (
          <button
            onClick={() => roverStore.updateUi({ showTruthWalls: !ui.showTruthWalls })}
            className={`px-2.5 py-1 rounded-lg transition cursor-pointer ${
              ui.showTruthWalls ? 'bg-slate-700/70 text-slate-200 border border-slate-600' : 'text-slate-400 hover:text-slate-200'
            }`}
          >
            真值迷宫墙
          </button>
        )}
        <button
          onClick={() => roverStore.updateUi({ showPpiScope: !ui.showPpiScope })}
          className={`px-2.5 py-1 rounded-lg transition cursor-pointer ${
            ui.showPpiScope ? 'bg-indigo-500/20 text-indigo-300 border border-indigo-500/40' : 'text-slate-400 hover:text-slate-200'
          }`}
        >
          极坐标雷达盘
        </button>
      </div>
    </div>
  );
};
