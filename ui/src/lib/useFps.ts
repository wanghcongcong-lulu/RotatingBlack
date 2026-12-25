import { useEffect, useState } from 'react';

/**
 * Lightweight requestAnimationFrame FPS monitor.
 * Samples frames continuously and updates React state only once every 500ms
 * so it adds near-zero overhead even at 240Hz.
 */
export function useFps(sampleIntervalMs = 500, enabled = true): number {
  const [fps, setFps] = useState<number>(0);

  useEffect(() => {
    if (!enabled) return;
    let rafId = 0;
    let frames = 0;
    let lastTime = performance.now();

    const tick = (now: number) => {
      frames += 1;
      const elapsed = now - lastTime;
      if (elapsed >= sampleIntervalMs) {
        const measured = Math.round((frames * 1000) / elapsed);
        setFps(measured);
        frames = 0;
        lastTime = now;
      }
      rafId = window.requestAnimationFrame(tick);
    };

    rafId = window.requestAnimationFrame(tick);
    return () => window.cancelAnimationFrame(rafId);
  }, [sampleIntervalMs, enabled]);

  return fps;
}
