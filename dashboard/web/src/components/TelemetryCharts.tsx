import React, { useEffect, useRef } from 'react';
import { roverStore, useRoverUi } from '../store/roverStore';

export const TelemetryCharts: React.FC = () => {
  const gyroRef = useRef<HTMLCanvasElement | null>(null);
  const wheelRef = useRef<HTMLCanvasElement | null>(null);
  const hzRef = useRef<HTMLCanvasElement | null>(null);
  const ui = useRoverUi();

  useEffect(() => {
    let timerId = 0;
    let lastKey = '';

    const paint = () => {
      const data = roverStore.telemetry;
      const last = data[data.length - 1];
      const key = `${data.length}:${last?.t ?? -1}:${last?.gz ?? 0}:${last?.hz ?? 0}:${gyroRef.current?.clientWidth ?? 0}`;
      if (key !== lastKey) {
        lastKey = key;
        drawGyro(gyroRef.current, data);
        drawWheels(wheelRef.current, data);
        drawHz(hzRef.current, data);
      }
    };

    const prep = (c: HTMLCanvasElement | null): CanvasRenderingContext2D | null => {
      if (!c) return null;
      const dpr = window.devicePixelRatio || 1;
      const w = c.clientWidth || 280;
      const h = c.clientHeight || 62;
      if (c.width !== Math.floor(w * dpr) || c.height !== Math.floor(h * dpr)) {
        c.width = Math.floor(w * dpr);
        c.height = Math.floor(h * dpr);
      }
      const ctx = c.getContext('2d');
      if (!ctx) return null;
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.clearRect(0, 0, w, h);
      return ctx;
    };

    const drawGyro = (c: HTMLCanvasElement | null, samples: typeof roverStore.telemetry) => {
      const ctx = prep(c);
      if (!ctx || !c) return;
      const w = c.clientWidth;
      const h = c.clientHeight;
      const maxAbs = 270;
      const yOf = (v: number) => h / 2 - (Math.max(-maxAbs, Math.min(maxAbs, v)) / maxAbs) * (h * 0.44);

      // +/- 250 dps saturation warning lines
      ctx.strokeStyle = 'rgba(244, 63, 94, 0.42)';
      ctx.lineWidth = 1;
      ctx.setLineDash([4, 4]);
      for (const lim of [250, -250]) {
        const y = yOf(lim);
        ctx.beginPath();
        ctx.moveTo(0, y);
        ctx.lineTo(w, y);
        ctx.stroke();
      }
      ctx.setLineDash([]);
      ctx.strokeStyle = 'rgba(148, 163, 184, 0.15)';
      ctx.beginPath();
      ctx.moveTo(0, h / 2);
      ctx.lineTo(w, h / 2);
      ctx.stroke();

      if (samples.length < 2) return;
      ctx.strokeStyle = '#22d3ee';
      ctx.lineWidth = 1.6;
      ctx.beginPath();
      samples.forEach((s, i) => {
        const x = (i / Math.max(1, samples.length - 1)) * w;
        const y = yOf(s.gz);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      });
      ctx.stroke();
    };

    const drawWheels = (c: HTMLCanvasElement | null, samples: typeof roverStore.telemetry) => {
      const ctx = prep(c);
      if (!ctx || !c || samples.length < 2) return;
      const w = c.clientWidth;
      const h = c.clientHeight;
      let minV = 0;
      let maxV = 0.5;
      for (const s of samples) {
        minV = Math.min(minV, s.wdL, s.wdR);
        maxV = Math.max(maxV, s.wdL, s.wdR);
      }
      const span = Math.max(0.2, maxV - minV);
      const yOf = (v: number) => h - 6 - ((v - minV) / span) * (h - 12);

      const plot = (pick: (s: (typeof samples)[0]) => number, color: string) => {
        ctx.strokeStyle = color;
        ctx.lineWidth = 1.7;
        ctx.beginPath();
        samples.forEach((s, i) => {
          const x = (i / (samples.length - 1)) * w;
          const y = yOf(pick(s));
          if (i === 0) ctx.moveTo(x, y);
          else ctx.lineTo(x, y);
        });
        ctx.stroke();
      };
      plot((s) => s.wdL, '#38bdf8');
      plot((s) => s.wdR, '#fbbf24');
    };

    const drawHz = (c: HTMLCanvasElement | null, samples: typeof roverStore.telemetry) => {
      const ctx = prep(c);
      if (!ctx || !c || samples.length < 2) return;
      const w = c.clientWidth;
      const h = c.clientHeight;
      let maxHz = 100;
      for (const s of samples) maxHz = Math.max(maxHz, s.hz);
      const yOf = (v: number) => h - 5 - (Math.min(v, maxHz) / maxHz) * (h - 10);

      ctx.fillStyle = 'rgba(16, 185, 129, 0.14)';
      ctx.beginPath();
      ctx.moveTo(0, h - 5);
      samples.forEach((s, i) => {
        const x = (i / (samples.length - 1)) * w;
        ctx.lineTo(x, yOf(s.hz));
      });
      ctx.lineTo(w, h - 5);
      ctx.closePath();
      ctx.fill();

      ctx.strokeStyle = '#34d399';
      ctx.lineWidth = 1.6;
      ctx.beginPath();
      samples.forEach((s, i) => {
        const x = (i / (samples.length - 1)) * w;
        const y = yOf(s.hz);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      });
      ctx.stroke();
    };

    paint();
    timerId = window.setInterval(paint, 80);
    return () => window.clearInterval(timerId);
  }, []);

  const f = ui.latestFrame;
  const wdL = f?.wd?.[0] ?? 0;
  const wdR = f?.wd?.[1] ?? 0;
  const saturated = (f?.gpk ?? 0) >= 245;

  return (
    <div className="flex flex-col gap-2.5">
      {/* 1. Gyroscope & Saturation Line */}
      <div className="bg-slate-900/70 border border-slate-800/90 rounded-xl p-2.5">
        <div className="flex items-center justify-between text-[11px] mb-1">
          <span className="text-slate-300 font-medium">陀螺角速度 gz / 峰值 gpk</span>
          <span className={`font-mono ${saturated ? 'text-rose-400 font-bold' : 'text-cyan-300'}`}>
            {f ? `${f.gz.toFixed(1)}°/s · 峰 ${f.gpk.toFixed(1)}°/s` : '--'}
          </span>
        </div>
        <canvas ref={gyroRef} className="w-full h-[56px] block" />
        <div className="flex justify-between text-[10px] text-slate-500 mt-0.5">
          <span>红虚线: ±250 °/s 量程上限</span>
          {saturated && <span className="text-rose-400 font-semibold">触及饱和区!</span>}
        </div>
      </div>

      {/* 2. Left vs Right Wheel Displacement */}
      <div className="bg-slate-900/70 border border-slate-800/90 rounded-xl p-2.5">
        <div className="flex items-center justify-between text-[11px] mb-1">
          <span className="text-slate-300 font-medium">双轮累计位移 wd (蓝L / 黄R)</span>
          <span className="font-mono text-xs text-slate-200">
            {wdL.toFixed(2)}m / {wdR.toFixed(2)}m{' '}
            <span className="text-slate-400">(Δ{(wdR - wdL).toFixed(2)})</span>
          </span>
        </div>
        <canvas ref={wheelRef} className="w-full h-[50px] block" />
      </div>

      {/* 3. Control Loop Health Hz */}
      <div className="bg-slate-900/70 border border-slate-800/90 rounded-xl p-2.5">
        <div className="flex items-center justify-between text-[11px] mb-1">
          <span className="text-slate-300 font-medium">主循环频率 hz & 指令 cmd</span>
          <span className={`font-mono ${(f?.hz ?? 999) < 25 ? 'text-amber-400 font-bold' : 'text-emerald-300'}`}>
            {f ? `${f.hz} Hz · v=${f.cmd[0].toFixed(2)} ω=${f.cmd[1].toFixed(2)}` : '--'}
          </span>
        </div>
        <canvas ref={hzRef} className="w-full h-[46px] block" />
      </div>
    </div>
  );
};
