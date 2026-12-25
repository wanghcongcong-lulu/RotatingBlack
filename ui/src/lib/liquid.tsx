import { forwardRef, useEffect, useRef, useState } from 'react';
import type React from 'react';
import { motion, type HTMLMotionProps } from 'motion/react';
import { GlassLayer, type GlassOptics } from '../liquid-glass';

/**
 * WebGL2 Liquid Glass Surface powered by bilalgursen/liquid-glass (MIT).
 * - Structural chrome (Sidebar, TopBar, Toolbar, Modal, NavPill) uses zero-stall GPU frosted glass
 *   with Fresnel rim lighting so rapid sidebar tab switching stays locked at 120/240 FPS without
 *   synchronous full-DOM Canvas2D snapshots (`dom-snapshot.ts`).
 * - Interactive WebGL2 glass (`webgl={true}` / Popovers / Buttons / Switches / Sliders) renders
 *   via bilalgursen/liquid-glass's single shared WebGL2 GLSL shader with zero SVG feDisplacementMap.
 */

let webgl2Support: boolean | null = null;

export function supportsRefraction(): boolean {
  if (webgl2Support !== null) return webgl2Support;
  if (typeof document === 'undefined') return (webgl2Support = false);
  try {
    const c = document.createElement('canvas');
    webgl2Support = Boolean(c.getContext('webgl2'));
  } catch {
    webgl2Support = false;
  }
  return webgl2Support;
}

let refractionEnabled = true;
const listeners = new Set<() => void>();

export function setRefractionEnabled(v: boolean) {
  refractionEnabled = v;
  listeners.forEach((l) => l());
}

export function useRefractionEnabled() {
  const [, force] = useState(0);
  useEffect(() => {
    const l = () => force((n) => n + 1);
    listeners.add(l);
    return () => {
      listeners.delete(l);
    };
  }, []);
  return refractionEnabled && supportsRefraction();
}

export interface GlassProps extends Omit<HTMLMotionProps<'div'>, 'ref'> {
  /** corner radius in px */
  radius?: number;
  /** refraction hint (used when webgl is enabled) */
  refraction?: number;
  /** rim bevel depth hint */
  depth?: number;
  /** backdrop frost blur in px */
  frost?: number;
  /** chromatic dispersion on the rim */
  dispersion?: boolean;
  /** visual tint variant */
  variant?: 'regular' | 'clear' | 'strong' | 'accent';
  /** mount a WebGL2 GlassLayer (use for focused popovers/interactive pills, not giant layout chrome) */
  webgl?: boolean;
  /** WebGL2 material mode: 'tinted' = 0.2ms pure GPU shader (zero DOM crawl), 'clear' = live backdrop lens */
  webglMaterial?: 'tinted' | 'clear';
  /** enable hover swell & elastic gel pull */
  interactive?: boolean;
  /** clear-glass snapshot slack room (px) for smooth scrolling refraction */
  slack?: number | { x?: number; y?: number; fixedWidth?: boolean };
  /** override clear-glass tint opacity (0..1) */
  tint?: number;
  /** fine-tuned WebGL2 optics override */
  optics?: GlassOptics;
  as?: 'div' | 'aside' | 'header' | 'section' | 'nav';
}

export const Glass = forwardRef<HTMLDivElement, GlassProps>(function Glass(
  {
    radius = 22,
    refraction = 50,
    depth = 0.12,
    frost = 16,
    dispersion = true,
    variant = 'regular',
    webgl = false,
    webglMaterial = 'tinted',
    interactive = false,
    slack = 0,
    tint,
    optics,
    className = '',
    style,
    children,
    as = 'div',
    ...rest
  },
  forwardedRef
) {
  const glOn = useRefractionEnabled() && webgl && refraction > 0;
  const Comp = motion[as] as typeof motion.div;

  const backdrop = glOn
    ? undefined
    : `blur(${Math.max(10, frost + 6)}px) saturate(180%) brightness(1.03)`;

  const mergedOptics: GlassOptics = {
    refraction: Math.max(0.65, Math.min(1.4, refraction / 48)),
    dispersion: dispersion ? 0.14 : 0,
    saturation: 1.45,
    bevel: Math.max(0.7, Math.min(1.3, depth * 6.5)),
    borderColor: '#000000',
    borderAlpha: 0.085,
    borderWidth: 0.6,
    dark: {
      tintColor: '#0c0c0f',
      borderColor: '#ffffff',
      borderAlpha: 0.2,
    },
    cursorLight: true,
    shadowFlush: !interactive,
    ...optics,
  };

  return (
    <Comp
      ref={forwardedRef}
      data-glass-host={glOn ? '' : undefined}
      className={`lg lg--${variant} ${className}`}
      style={{
        borderRadius: radius,
        backdropFilter: backdrop,
        WebkitBackdropFilter: backdrop,
        ...style,
      }}
      {...rest}
    >
      {glOn && (
        <GlassLayer
          material={webglMaterial}
          tint={tint ?? (variant === 'strong' ? 0.62 : variant === 'clear' ? 0.24 : 0.42)}
          blur={webglMaterial === 'clear' ? Math.max(6, frost) : 0}
          slack={slack}
          swell={interactive}
          pull={interactive}
          optics={mergedOptics}
        />
      )}
      <span className="lg__sheen" aria-hidden />
      {children as React.ReactNode}
    </Comp>
  );
});

/** Small hook: subtle cursor-follow specular highlight. Writes CSS vars only (no React renders). */
export function useSpecular<T extends HTMLElement>() {
  const ref = useRef<T | null>(null);
  useEffect(() => {
    const el = ref.current;
    if (!el) return;
    let raf = 0;
    const onMove = (e: PointerEvent) => {
      cancelAnimationFrame(raf);
      raf = requestAnimationFrame(() => {
        const r = el.getBoundingClientRect();
        el.style.setProperty('--mx', `${((e.clientX - r.left) / r.width) * 100}%`);
        el.style.setProperty('--my', `${((e.clientY - r.top) / r.height) * 100}%`);
      });
    };
    el.addEventListener('pointermove', onMove);
    return () => {
      cancelAnimationFrame(raf);
      el.removeEventListener('pointermove', onMove);
    };
  }, []);
  return ref;
}

export default Glass;
