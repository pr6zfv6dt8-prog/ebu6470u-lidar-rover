import React, { useEffect, useRef } from 'react';
import { roverStore, useRoverUi } from '../store/roverStore';

export const RadarPpiScope: React.FC = () => {
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const ui = useRoverUi();
  const uiRef = useRef(ui);
  uiRef.current = ui;

  useEffect(() => {
    let raf = 0;
    const size = 188;

    const draw = (now: number) => {
      const canvas = canvasRef.current;
      if (!canvas) {
        raf = requestAnimationFrame(draw);
        return;
      }
      const dpr = window.devicePixelRatio || 1;
      if (canvas.width !== size * dpr) {
        canvas.width = size * dpr;
        canvas.height = size * dpr;
      }
      const ctx = canvas.getContext('2d');
      if (!ctx) {
        raf = requestAnimationFrame(draw);
        return;
      }

      ctx.save();
      ctx.scale(dpr, dpr);
      ctx.clearRect(0, 0, size, size);

      const cx = size / 2;
      const cy = size / 2;
      const maxR = size / 2 - 12;
      const maxMeters = 2.0;

      // Polar range rings (0.5m, 1.0m, 1.5m, 2.0m)
      ctx.fillStyle = 'rgba(7, 13, 25, 0.88)';
      ctx.beginPath();
      ctx.arc(cx, cy, maxR, 0, Math.PI * 2);
      ctx.fill();

      for (let m = 0.5; m <= maxMeters; m += 0.5) {
        const r = (m / maxMeters) * maxR;
        ctx.strokeStyle = m === 0.5 ? 'rgba(244, 63, 94, 0.25)' : 'rgba(56, 189, 248, 0.18)';
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.arc(cx, cy, r, 0, Math.PI * 2);
        ctx.stroke();
      }

      // Crosshairs (UP = robot forward +x, LEFT = +y, RIGHT = -y)
      ctx.strokeStyle = 'rgba(148, 163, 184, 0.16)';
      ctx.beginPath();
      ctx.moveTo(cx, cy - maxR);
      ctx.lineTo(cx, cy + maxR);
      ctx.moveTo(cx - maxR, cy);
      ctx.lineTo(cx + maxR, cy);
      ctx.stroke();

      // Rotating radar sweep line
      const sweep = (now * 0.004) % (Math.PI * 2);
      const sx = cx - Math.sin(sweep) * maxR;
      const sy = cy - Math.cos(sweep) * maxR;
      ctx.strokeStyle = 'rgba(34, 211, 238, 0.45)';
      ctx.lineWidth = 1.4;
      ctx.beginPath();
      ctx.moveTo(cx, cy);
      ctx.lineTo(sx, sy);
      ctx.stroke();

      // Plot body-frame rays (angle 0 = UP on screen)
      const rays = roverStore.liveRays;
      const mode = roverStore.liveRayMode;
      const frame = uiRef.current.latestFrame;

      if ((mode === 'full72' || mode === 'live36') && rays.length >= 12) {
        const n = rays.length;
        ctx.fillStyle = 'rgba(34, 211, 238, 0.16)';
        ctx.strokeStyle = 'rgba(103, 232, 249, 0.85)';
        ctx.lineWidth = 1.3;
        ctx.beginPath();
        for (let i = 0; i <= n; i++) {
          const idx = i % n;
          const dist = Math.min(rays[idx], maxMeters);
          const a = (idx * Math.PI * 2) / n; // CCW from forward
          const px = cx - Math.sin(a) * ((dist / maxMeters) * maxR);
          const py = cy - Math.cos(a) * ((dist / maxMeters) * maxR);
          if (i === 0) ctx.moveTo(px, py);
          else ctx.lineTo(px, py);
        }
        ctx.closePath();
        ctx.fill();
        ctx.stroke();
      } else if (frame) {
        // 3-way sector arcs in body frame
        const drawArc = (d: number, a0: number, a1: number, col: string) => {
          const r = (Math.min(d, maxMeters) / maxMeters) * maxR;
          ctx.strokeStyle = col;
          ctx.lineWidth = 2.4;
          ctx.beginPath();
          // Screen angle: forward (a=0) is -PI/2; CCW body angle a maps to -PI/2 - a
          ctx.arc(cx, cy, r, -Math.PI / 2 - a1, -Math.PI / 2 - a0);
          ctx.stroke();
        };
        drawArc(frame.front, -0.42, 0.42, frame.front < 0.30 ? '#fb7185' : '#22d3ee');
        drawArc(frame.left, 0.45, 1.45, '#38bdf8');
        drawArc(frame.right, -1.45, -0.45, '#38bdf8');
      }

      // Rover nose triangle at center
      ctx.fillStyle = '#38bdf8';
      ctx.beginPath();
      ctx.moveTo(cx, cy - 6);
      ctx.lineTo(cx - 4.5, cy + 4.5);
      ctx.lineTo(cx + 4.5, cy + 4.5);
      ctx.closePath();
      ctx.fill();

      ctx.restore();
      raf = requestAnimationFrame(draw);
    };

    raf = requestAnimationFrame(draw);
    return () => cancelAnimationFrame(raf);
  }, []);

  if (!ui.showPpiScope) return null;
  const f = ui.latestFrame;

  return (
    <div className="absolute top-3 right-3 bg-slate-950/85 backdrop-blur-md border border-slate-800/90 rounded-2xl p-2.5 shadow-2xl w-[210px]">
      <div className="flex items-center justify-between text-[11px] px-1 mb-1">
        <span className="font-semibold text-cyan-300 tracking-wide">车体雷达盘 · 2.0m</span>
        <span className="font-mono text-[10px] text-slate-400">
          {roverStore.liveRayMode === 'full72'
            ? '72束·50Hz'
            : roverStore.liveRayMode === 'live36'
              ? '36束·实时'
              : roverStore.liveRayMode === 'view12'
                ? '12扇区'
                : '3扇区'}
        </span>
      </div>
      <div className="flex justify-center">
        <canvas ref={canvasRef} className="w-[188px] h-[188px]" />
      </div>
      <div className="grid grid-cols-3 gap-1 mt-1.5 text-center font-mono text-[11px]">
        <div className="bg-slate-900/90 rounded-lg py-1">
          <div className="text-[9px] text-slate-400">左 LEFT</div>
          <div className="text-sky-300 font-semibold">{f ? `${f.left.toFixed(2)}m` : '--'}</div>
        </div>
        <div className="bg-slate-900/90 rounded-lg py-1 border border-cyan-500/20">
          <div className="text-[9px] text-slate-400">前 FRONT</div>
          <div className={`font-semibold ${f && f.front < 0.30 ? 'text-rose-400' : 'text-cyan-300'}`}>
            {f ? `${f.front.toFixed(2)}m` : '--'}
          </div>
        </div>
        <div className="bg-slate-900/90 rounded-lg py-1">
          <div className="text-[9px] text-slate-400">右 RIGHT</div>
          <div className="text-sky-300 font-semibold">{f ? `${f.right.toFixed(2)}m` : '--'}</div>
        </div>
      </div>
    </div>
  );
};
