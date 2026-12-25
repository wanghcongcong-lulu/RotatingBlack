/**
 * WebGL2 Liquid Glass Switch & Slider
 * Ported from https://github.com/bilalgursen/liquid-glass (MIT)
 * Tuned to crisp macOS desktop proportions (46x24px switch, 18x11px/24x14px slider thumb).
 */
import React, { useId, useRef, type PointerEvent } from 'react';
import { drawTrack, scaleOptics } from './controls/glass/draw';
import {
  PRESS,
  pressedLens,
  saturate,
  sliderOptics,
  stepSpring,
  type Spring,
} from './controls/glass/physics';
import { useGlassCanvas } from './controls/glass/useGlassCanvas';
import { useElementSize, useSyncedState, type Theme } from './controls/shared';

/* ============================================================================
 * LiquidSwitch — WebGL2 refracting glass droplet knob (desktop 46x24px at md)
 * ========================================================================== */

const SW_TRACK = { w: 108, h: 60 };
const SW_KNOB = { w: 58, h: 48 };
const SW_PAD = (SW_TRACK.h - SW_KNOB.h) / 2;
const SW_MARGIN = { x: 30, top: 28, bottom: 52 };
const SW_HEIGHTS = { sm: 22, md: 26, lg: 30 };
const FLICK = { speed: 0.11, window: 80 };

export interface LiquidSwitchProps {
  checked: boolean;
  onChange: (checked: boolean) => void;
  label?: string;
  theme?: Theme;
  color?: string;
  size?: 'sm' | 'md' | 'lg';
  disabled?: boolean;
}

export const LiquidSwitch: React.FC<LiquidSwitchProps> = ({
  checked,
  onChange,
  label,
  color,
  size = 'md',
  disabled = false,
}) => {
  const id = useId();
  const [on, setOn] = useSyncedState(checked, onChange);
  const unit = SW_HEIGHTS[size] / SW_TRACK.h;
  const w = Math.round(SW_TRACK.w * unit);
  const h = Math.round(SW_TRACK.h * unit);
  const travel = SW_TRACK.w - SW_KNOB.w - SW_PAD * 2;
  const lensScale = 1.32;

  const sim = useRef({
    pos: { x: on ? 1 : 0, v: 0 } as Spring,
    press: { x: 0, v: 0 } as Spring,
    pressed: false,
    dragPos: null as number | null,
  });

  const drag = useRef<{
    id: number;
    startX: number;
    startPos: number;
    moved: boolean;
    trail: { x: number; t: number }[];
  } | null>(null);

  const { canvasRef } = useGlassCanvas({
    width: (SW_TRACK.w + SW_MARGIN.x * 2) * unit,
    height: (SW_TRACK.h + SW_MARGIN.top + SW_MARGIN.bottom) * unit,
    unit,
    cursorLight: true,
    step(dt, reduced) {
      const s = sim.current;
      const target = s.dragPos ?? (on ? 1 : 0);
      if (reduced) {
        s.pos = { x: target, v: 0 };
        s.press = { x: s.pressed ? 1 : 0, v: 0 };
        return false;
      }
      const travelling = s.dragPos === null && Math.abs(s.pos.x - target) > 0.08;
      const a =
        s.dragPos !== null
          ? stepSpring(s.pos, target, 40, 1, dt)
          : stepSpring(s.pos, target, 15, 0.72, dt);
      const b = stepSpring(s.press, s.pressed || travelling ? 1 : 0, PRESS.omega, PRESS.zeta, dt);
      return a || b;
    },
    draw(bg, _fg, tokens, themeName) {
      const s = sim.current;
      const isDark = themeName === 'dark';
      const fillOpacity = saturate(s.pos.x);
      drawTrack(bg, {
        x: SW_MARGIN.x * unit,
        y: (SW_MARGIN.top + SW_TRACK.h / 2) * unit,
        length: w,
        height: h,
        fillEnd: (SW_MARGIN.x + SW_TRACK.w) * unit,
        track: isDark ? '#34343c' : '#d4d4d8',
        accent: color ?? tokens.accent,
        fillOpacity,
        rimColor: isDark ? 'rgba(255, 255, 255, 0.22)' : 'rgba(0, 0, 0, 0.12)',
      });
      const k = (SW_KNOB.h * lensScale) / 120;
      const o = { ...scaleOptics(sliderOptics, k), refraction: 22, cornerRadius: 999 };
      const lens = pressedLens(
        s.press.x,
        SW_KNOB,
        { w: SW_KNOB.w * lensScale, h: SW_KNOB.h * lensScale },
        1,
        o
      );
      // In pure-black dark mode, ON track is crisp white (#f4f4f5) so knob shifts to obsidian glass for razor-sharp contrast!
      const darkOn = isDark && fillOpacity > 0.5;
      return {
        ...lens,
        x: SW_MARGIN.x + SW_PAD + SW_KNOB.w / 2 + s.pos.x * travel,
        y: SW_MARGIN.top + SW_TRACK.h / 2,
        stretchX: 1,
        stretchY: 1,
        shiftX: 0,
        frostCenter: darkOn ? '#18181c' : '#ffffff',
        frostEdge: darkOn ? '#09090b' : '#e4e4e7',
      };
    },
  });

  const localX = (e: PointerEvent<HTMLButtonElement>) =>
    e.clientX - e.currentTarget.getBoundingClientRect().left;

  const onPointerDown = (e: PointerEvent<HTMLButtonElement>) => {
    if (disabled || e.button !== 0 || drag.current) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    sim.current.pressed = true;
    drag.current = {
      id: e.pointerId,
      startX: localX(e),
      startPos: on ? 1 : 0,
      moved: false,
      trail: [{ x: localX(e), t: e.timeStamp }],
    };
  };

  const onPointerMove = (e: PointerEvent<HTMLButtonElement>) => {
    const d = drag.current;
    if (!d || e.pointerId !== d.id) return;
    d.trail.push({ x: localX(e), t: e.timeStamp });
    while (d.trail.length > 2 && e.timeStamp - d.trail[0].t > FLICK.window) d.trail.shift();
    const dx = localX(e) - d.startX;
    if (!d.moved && Math.abs(dx) < 3) return;
    d.moved = true;
    sim.current.dragPos = saturate(d.startPos + dx / (travel * unit));
  };

  const onPointerUp = (e: PointerEvent<HTMLButtonElement>) => {
    const d = drag.current;
    if (d && e.pointerId !== d.id) return;
    drag.current = null;
    const s = sim.current;
    s.pressed = false;
    if (!d) return;
    if (e.type === 'pointercancel') {
      s.dragPos = null;
      return;
    }
    const first = d.trail[0];
    const span = e.timeStamp - first.t;
    const speed = span > 0 && span <= FLICK.window * 2 ? (localX(e) - first.x) / span : 0;
    const next = !d.moved
      ? !on
      : Math.abs(speed) >= FLICK.speed
        ? speed > 0
        : (s.dragPos ?? 0) > 0.5;
    s.dragPos = null;
    setOn(next);
  };

  const onKeyDown = (e: React.KeyboardEvent<HTMLButtonElement>) => {
    if (disabled) return;
    if (e.key === ' ' || e.key === 'Enter') {
      e.preventDefault();
      setOn(!on);
    }
  };

  return (
    <button
      id={id}
      type="button"
      role="switch"
      aria-checked={on}
      aria-label={label}
      disabled={disabled}
      onPointerDown={onPointerDown}
      onPointerMove={onPointerMove}
      onPointerUp={onPointerUp}
      onPointerCancel={onPointerUp}
      onKeyDown={onKeyDown}
      className="lg-switch-host"
      style={{ width: w, height: h }}
    >
      <canvas
        ref={canvasRef}
        aria-hidden
        style={{
          position: 'absolute',
          left: -SW_MARGIN.x * unit,
          top: -SW_MARGIN.top * unit,
          width: (SW_TRACK.w + SW_MARGIN.x * 2) * unit,
          height: (SW_TRACK.h + SW_MARGIN.top + SW_MARGIN.bottom) * unit,
          pointerEvents: 'none',
          maxWidth: 'none',
        }}
      />
    </button>
  );
};

/* ============================================================================
 * LiquidSlider — WebGL2 magnifying refracting glass lens thumb (compact desktop)
 * ========================================================================== */

const SL_TRACK = 24;
const SL_LENS = { w: 138, h: 78 };
const SL_REST = { w: 92, h: 52 };
const SL_PRESS_LEAD = 10;
const SL_MARGIN = { x: 42, top: 48, bottom: 96 };
const SL_HEIGHTS = { sm: 5, md: 7, lg: 10 };

export interface LiquidSliderProps {
  value: number;
  min?: number;
  max?: number;
  step?: number;
  onChange: (value: number) => void;
  onCommit?: (value: number) => void;
  label?: string;
  color?: string;
  size?: 'sm' | 'md' | 'lg';
  className?: string;
}

export const LiquidSlider: React.FC<LiquidSliderProps> = ({
  value,
  min = 0,
  max = 100,
  step = 1,
  onChange,
  onCommit,
  label,
  color,
  size = 'md',
  className = '',
}) => {
  const [current, setCurrent] = useSyncedState(value, onChange);
  const [areaRef, { width: areaW }] = useElementSize<HTMLDivElement>();

  const unit = SL_HEIGHTS[size] / SL_TRACK;
  const effectiveW = Math.max(areaW, 60);
  const length = Math.max(effectiveW / unit, 1);
  const areaH = Math.max(20, Math.round(SL_REST.h * unit + 8));
  const fraction = max > min ? saturate((current - min) / (max - min)) : 0;

  const sim = useRef({
    value: { x: fraction, v: 0 } as Spring,
    press: { x: 0, v: 0 } as Spring,
    stretch: 0,
    pressed: false,
  });

  const drag = useRef<{ id: number; startX: number; startFrac: number } | null>(null);
  const lastVal = useRef(current);
  lastVal.current = current;

  const optics = {
    ...sliderOptics,
    refraction: 26,
    dispersion: 0.1,
    rimIntensity: 0.55,
    magnification: 0,
  };

  const { canvasRef } = useGlassCanvas({
    width: effectiveW + SL_MARGIN.x * 2 * unit,
    height: (SL_MARGIN.top + SL_MARGIN.bottom) * unit,
    unit,
    cursorLight: true,
    step(dt, reduced) {
      const s = sim.current;
      const pressTarget = s.pressed ? 1 : 0;
      if (reduced) {
        s.value = { x: fraction, v: 0 };
        s.press = { x: pressTarget, v: 0 };
        s.stretch = 0;
        return false;
      }
      const moving = stepSpring(s.value, fraction, 30, 1, dt);
      const speed = s.value.v * length;
      const stretch = Math.max(-0.04, Math.min(0.04, speed * 9e-5));
      s.stretch += (stretch - s.stretch) * Math.min(1, dt * 18);
      const pressing = stepSpring(s.press, pressTarget, PRESS.omega, PRESS.zeta, dt);
      return moving || pressing || Math.abs(s.stretch) > 1e-4;
    },
    draw(bg, _fg, tokens, themeName) {
      const s = sim.current;
      const isDark = themeName === 'dark';
      drawTrack(bg, {
        x: SL_MARGIN.x * unit,
        y: SL_MARGIN.top * unit,
        length: effectiveW,
        height: SL_TRACK * unit,
        fillEnd: (SL_MARGIN.x + s.value.x * length) * unit,
        track: isDark ? '#323238' : '#dcdce0',
        accent: color ?? tokens.accent,
        rimColor: isDark ? 'rgba(255, 255, 255, 0.14)' : 'rgba(0, 0, 0, 0.08)',
      });
      const lens = pressedLens(s.press.x, SL_REST, SL_LENS, 1, optics);
      const pc = saturate(s.press.x);
      const inset = lens.hx * (1 - 0.4 * pc);
      const x = Math.min(length - inset, Math.max(inset, s.value.x * length - SL_PRESS_LEAD * pc));
      return {
        ...lens,
        x: SL_MARGIN.x + x,
        y: SL_MARGIN.top,
        stretchX: 1 + Math.abs(s.stretch),
        stretchY: 1 - Math.abs(s.stretch) * 0.45,
        shiftX: s.stretch * -48,
        frostCenter: '#ffffff',
        frostEdge: '#e4e4e7',
      };
    },
  });

  const updateFromClientX = (clientX: number) => {
    const el = areaRef.current;
    if (!el) return;
    const rect = el.getBoundingClientRect();
    const frac = saturate((clientX - rect.left) / Math.max(rect.width, 1));
    const raw = min + frac * (max - min);
    const snapped = Math.min(max, Math.max(min, Math.round(raw / step) * step));
    lastVal.current = snapped;
    setCurrent(snapped);
  };

  const onPointerDown = (e: PointerEvent<HTMLDivElement>) => {
    if (e.button !== 0 || drag.current) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    sim.current.pressed = true;
    drag.current = { id: e.pointerId, startX: e.clientX, startFrac: fraction };
    updateFromClientX(e.clientX);
  };

  const onPointerMove = (e: PointerEvent<HTMLDivElement>) => {
    if (!drag.current || e.pointerId !== drag.current.id) return;
    updateFromClientX(e.clientX);
  };

  const onPointerUp = (e: PointerEvent<HTMLDivElement>) => {
    if (drag.current && e.pointerId !== drag.current.id) return;
    const wasDragging = Boolean(drag.current);
    drag.current = null;
    sim.current.pressed = false;
    if (wasDragging) {
      onCommit?.(lastVal.current);
    }
  };

  return (
    <div
      ref={areaRef}
      className={`lg-slider-host ${className}`}
      style={{ height: areaH }}
      onPointerDown={onPointerDown}
      onPointerMove={onPointerMove}
      onPointerUp={onPointerUp}
      onPointerCancel={onPointerUp}
    >
      <canvas
        ref={canvasRef}
        aria-hidden
        style={{
          position: 'absolute',
          left: -SL_MARGIN.x * unit,
          top: areaH / 2 - SL_MARGIN.top * unit,
          width: effectiveW + SL_MARGIN.x * 2 * unit,
          height: (SL_MARGIN.top + SL_MARGIN.bottom) * unit,
          pointerEvents: 'none',
          maxWidth: 'none',
        }}
      />
      <input
        type="range"
        aria-label={label}
        min={min}
        max={max}
        step={step}
        value={current}
        onChange={(e) => setCurrent(Number(e.target.value))}
        onKeyUp={(e) => onCommit?.(Number((e.target as HTMLInputElement).value))}
        className="lg-slider-sr"
      />
    </div>
  );
};
