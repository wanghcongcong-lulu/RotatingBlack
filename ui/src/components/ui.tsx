import React, { useCallback, useEffect, useId, useLayoutEffect, useRef, useState } from 'react';
import { createPortal } from 'react-dom';
import { AnimatePresence, motion, type HTMLMotionProps } from 'motion/react';
import { Check, ChevronDown, X, AlertTriangle, Info, CheckCircle2, XCircle } from 'lucide-react';
import { Glass, useRefractionEnabled } from '../lib/liquid';
import {
  GlassLayer,
  GlassLens,
  GlassSwap,
  LiquidSlider,
  LiquidSwitch,
  type GlassOptics,
} from '../liquid-glass';
import { spring } from '../lib/motion';
import type { ToastItem } from '../types';
import { createLiquidThumbDataUri } from '../utils/format';

/* Official bilalgursen/liquid-glass optical presets (Pure Black / Pure White monochrome) */
const GLASS_BTN_OPTICS: GlassOptics = {
  borderColor: '#000000',
  borderAlpha: 0.1,
  borderWidth: 0.75,
  saturation: 1.25,
  dark: {
    borderColor: '#ffffff',
    borderAlpha: 0.24,
  },
};

const POPOVER_GLASS_OPTICS: GlassOptics = {
  borderColor: '#000000',
  borderAlpha: 0.09,
  borderWidth: 0.6,
  frostMix: 0.88,
  frostEdge: 1.18,
  saturation: 1.45,
  bendDepth: 0.75,
  bendCurve: 11,
  dark: {
    tint: 0.72,
    tintColor: '#101014',
    borderColor: '#ffffff',
    borderAlpha: 0.24,
  },
};

/* ------------------------------------------------------------------ Button */

type BtnVariant = 'primary' | 'glass' | 'ghost' | 'danger' | 'success';
type BtnSize = 'sm' | 'md' | 'lg';

export interface ButtonProps extends Omit<HTMLMotionProps<'button'>, 'children'> {
  variant?: BtnVariant;
  size?: BtnSize;
  icon?: React.ReactNode;
  loading?: boolean;
  block?: boolean;
  webgl?: boolean;
  children?: React.ReactNode;
}

export const Button = React.forwardRef<HTMLButtonElement, ButtonProps>(function Button(
  { variant = 'glass', size = 'md', icon, loading, block, webgl = false, className = '', children, disabled, ...rest },
  ref
) {
  const glEnabled = webgl && useRefractionEnabled() && variant !== 'ghost' && !disabled && !loading;
  const classes = `btn btn--${variant} btn--${size} ${block ? 'btn--block' : ''} ${!children ? 'btn--icon' : ''} ${className}`;

  if (glEnabled) {
    const {
      whileHover: _wh,
      whileTap: _wt,
      transition: _tr,
      initial: _in,
      animate: _an,
      exit: _ex,
      layout: _ly,
      layoutId: _lid,
      ...nativeRest
    } = rest as Record<string, unknown>;
    return (
      <button
        ref={ref}
        type="button"
        data-glass-host=""
        className={classes}
        disabled={disabled || loading}
        {...(nativeRest as React.ButtonHTMLAttributes<HTMLButtonElement>)}
      >
        <GlassLayer material="tinted" swell pull optics={GLASS_BTN_OPTICS} />
        {loading ? <Spinner size={14} /> : icon ? <GlassSwap>{icon}</GlassSwap> : null}
        {children && (
          <span className="btn__label">
            <GlassSwap>{children}</GlassSwap>
          </span>
        )}
      </button>
    );
  }

  return (
    <motion.button
      ref={ref}
      type="button"
      className={classes}
      whileHover={disabled ? undefined : { y: -1 }}
      whileTap={disabled ? undefined : { scale: 0.96 }}
      transition={spring.snappy}
      disabled={disabled || loading}
      {...rest}
    >
      {loading ? <Spinner size={14} /> : icon}
      {children && <span className="btn__label">{children}</span>}
    </motion.button>
  );
});

export const IconButton: React.FC<ButtonProps & { label: string }> = ({ label, ...rest }) => (
  <Button aria-label={label} title={label} {...rest} />
);

/* ------------------------------------------------------------------ Spinner */

export const Spinner: React.FC<{ size?: number }> = ({ size = 18 }) => (
  <span className="spinner" style={{ width: size, height: size }} aria-label="加载中" />
);

/* ------------------------------------------------------------------ Switch (liquid knob) */

export const Switch: React.FC<{
  checked: boolean;
  onChange: (v: boolean) => void;
  label?: string;
  disabled?: boolean;
}> = ({ checked, onChange, label, disabled }) => {
  const glEnabled = useRefractionEnabled();
  const [pressed, setPressed] = useState(false);

  if (glEnabled) {
    return <LiquidSwitch checked={checked} onChange={onChange} label={label} disabled={disabled} size="md" />;
  }

  return (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      aria-label={label}
      disabled={disabled}
      className={`switch ${checked ? 'is-on' : ''}`}
      onClick={() => onChange(!checked)}
      onPointerDown={() => setPressed(true)}
      onPointerUp={() => setPressed(false)}
      onPointerLeave={() => setPressed(false)}
    >
      <motion.span
        className="switch__knob"
        layout
        transition={spring.jelly}
        animate={{ width: pressed ? 30 : 22, scale: pressed ? 1.08 : 1 }}
        style={{ marginLeft: checked ? 'auto' : 0 }}
      />
    </button>
  );
};

/* ------------------------------------------------------------------ Slider */

export const Slider: React.FC<{
  value: number;
  min?: number;
  max?: number;
  step?: number;
  onChange: (v: number) => void;
  onCommit?: (v: number) => void;
  label?: string;
  className?: string;
}> = ({ value, min = 0, max = 100, step = 1, onChange, onCommit, label, className = '' }) => {
  const glEnabled = useRefractionEnabled();
  const isSm = className.includes('slider--sm');

  if (glEnabled) {
    return (
      <LiquidSlider
        value={value}
        min={min}
        max={max}
        step={step}
        onChange={onChange}
        onCommit={onCommit}
        label={label}
        size={isSm ? 'sm' : 'md'}
        className={className}
      />
    );
  }

  const pct = ((value - min) / (max - min)) * 100;
  return (
    <div className={`slider ${className}`} style={{ ['--pct' as string]: `${pct}%` }}>
      <div className="slider__track">
        <div className="slider__fill" />
      </div>
      <div className="slider__thumb" />
      <input
        type="range"
        aria-label={label}
        min={min}
        max={max}
        step={step}
        value={value}
        onChange={(e) => onChange(Number(e.target.value))}
        onPointerUp={(e) => onCommit?.(Number((e.target as HTMLInputElement).value))}
        onKeyUp={(e) => onCommit?.(Number((e.target as HTMLInputElement).value))}
      />
    </div>
  );
};

/* ------------------------------------------------------------------ Segmented (gliding glass lens) */

export interface SegItem<T extends string> {
  value: T;
  label: React.ReactNode;
  icon?: React.ReactNode;
}

export function Segmented<T extends string>({
  items,
  value,
  onChange,
  webgl = true,
  size = 'md',
  className = '',
  label,
}: {
  items: SegItem<T>[];
  value: T;
  onChange: (v: T) => void;
  webgl?: boolean;
  size?: 'sm' | 'md';
  className?: string;
  label?: string;
}) {
  const group = useId();
  const glEnabled = useRefractionEnabled() && webgl;
  return (
    <div
      className={`seg seg--${size} ${className}`}
      role="tablist"
      aria-label={label}
      data-glass-host={glEnabled ? '' : undefined}
    >
      {glEnabled && <GlassLens value={value} />}
      {items.map((it) => {
        const active = it.value === value;
        return (
          <button
            key={it.value}
            type="button"
            role="tab"
            aria-selected={active}
            className={`seg__item ${active ? 'is-active' : ''}`}
            onClick={() => onChange(it.value)}
          >
            {active &&
              (glEnabled ? (
                <span aria-hidden data-glass-highlight="" className="seg__thumb" />
              ) : (
                <motion.span layoutId={`seg-${group}`} layoutDependency={value} className="seg__thumb" transition={spring.glide} />
              ))}
            <span className="seg__label">
              {it.icon}
              {it.label}
            </span>
          </button>
        );
      })}
    </div>
  );
}

/* ------------------------------------------------------------------ Chips (wrap-able pill group) */

export function ChipGroup<T extends string>({
  items,
  value,
  onChange,
}: {
  items: (SegItem<T> & { count?: number })[];
  value: T;
  onChange: (v: T) => void;
}) {
  const group = useId();
  return (
    <div className="chips" role="tablist">
      {items.map((it) => {
        const active = it.value === value;
        return (
          <motion.button
            key={it.value}
            type="button"
            role="tab"
            aria-selected={active}
            className={`chip ${active ? 'is-active' : ''}`}
            onClick={() => onChange(it.value)}
            whileTap={{ scale: 0.94 }}
            transition={spring.snappy}
          >
            {active && <motion.span layoutId={`chip-${group}`} layoutDependency={value} className="chip__bg" transition={spring.glide} />}
            <span className="chip__label">
              {it.icon}
              {it.label}
              {typeof it.count === 'number' && <span className="chip__count">{it.count}</span>}
            </span>
          </motion.button>
        );
      })}
    </div>
  );
}

/* ------------------------------------------------------------------ Popover / Menu */

interface PopoverProps {
  open: boolean;
  onClose: () => void;
  anchor: React.RefObject<HTMLElement | null>;
  align?: 'start' | 'end';
  width?: number;
  children: React.ReactNode;
  className?: string;
}

export const Popover: React.FC<PopoverProps> = ({ open, onClose, anchor, align = 'end', width = 240, children, className = '' }) => {
  const [pos, setPos] = useState<{ top: number; left: number; origin: string } | null>(null);
  const panelRef = useRef<HTMLDivElement | null>(null);

  useLayoutEffect(() => {
    if (!open || !anchor.current) return;
    const r = anchor.current.getBoundingClientRect();
    const vw = window.innerWidth;
    const vh = window.innerHeight;
    let left = align === 'end' ? r.right - width : r.left;
    left = Math.max(8, Math.min(left, vw - width - 8));
    let top = r.bottom + 8;
    const below = vh - top;
    let origin = align === 'end' ? 'top right' : 'top left';
    if (below < 220 && r.top > below) {
      top = Math.max(8, r.top - 8);
      origin = align === 'end' ? 'bottom right' : 'bottom left';
    }
    setPos({ top, left, origin });
  }, [open, anchor, align, width]);

  useEffect(() => {
    if (!open) return;
    const onDown = (e: PointerEvent) => {
      const t = e.target as Node;
      if (panelRef.current?.contains(t) || anchor.current?.contains(t)) return;
      onClose();
    };
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onClose();
    window.addEventListener('pointerdown', onDown, true);
    window.addEventListener('keydown', onKey);
    window.addEventListener('blur', onClose);
    return () => {
      window.removeEventListener('pointerdown', onDown, true);
      window.removeEventListener('keydown', onKey);
      window.removeEventListener('blur', onClose);
    };
  }, [open, onClose, anchor]);

  const flipUp = pos?.origin.startsWith('bottom');
  const glEnabled = useRefractionEnabled();

  return createPortal(
    <AnimatePresence>
      {open && pos && (
        <div
          className="popover-pos"
          style={{ top: pos.top, left: pos.left, width, transform: flipUp ? 'translateY(-100%)' : undefined }}
        >
          <motion.div
            ref={panelRef}
            data-glass-host={glEnabled ? '' : undefined}
            className={`lg lg--strong popover ${className}`}
            style={{ borderRadius: 20, transformOrigin: pos.origin }}
            initial={{ opacity: 0, y: flipUp ? 8 : -8 }}
            animate={{ opacity: 1, y: 0 }}
            exit={{ opacity: 0, y: flipUp ? 4 : -4, transition: { duration: 0.12 } }}
            transition={spring.snappy}
          >
            {glEnabled && (
              <GlassLayer
                material="clear"
                swell={false}
                pull={false}
                blur={12}
                tint={0.62}
                optics={POPOVER_GLASS_OPTICS}
              />
            )}
            <span className="lg__sheen" aria-hidden />
            <div className="popover__inner">{children}</div>
          </motion.div>
        </div>
      )}
    </AnimatePresence>,
    document.body
  );
};

export const MenuItem: React.FC<{
  icon?: React.ReactNode;
  children: React.ReactNode;
  onClick?: () => void;
  danger?: boolean;
  checked?: boolean;
  hint?: React.ReactNode;
  disabled?: boolean;
}> = ({ icon, children, onClick, danger, checked, hint, disabled }) => (
  <button type="button" className={`menu-item ${danger ? 'is-danger' : ''}`} onClick={onClick} disabled={disabled}>
    <span className="menu-item__icon">{icon}</span>
    <span className="menu-item__label">{children}</span>
    {hint && <span className="menu-item__hint">{hint}</span>}
    {checked && <Check size={14} className="menu-item__check" />}
  </button>
);

export const MenuLabel: React.FC<{ children: React.ReactNode }> = ({ children }) => (
  <div className="menu-label">{children}</div>
);
export const MenuSep = () => <div className="menu-sep" />;

/** Dropdown select built on Popover */
export function Select<T extends string>({
  value,
  items,
  onChange,
  icon,
  width = 200,
  label,
}: {
  value: T;
  items: { value: T; label: string; icon?: React.ReactNode; hint?: string }[];
  onChange: (v: T) => void;
  icon?: React.ReactNode;
  width?: number;
  label?: string;
}) {
  const [open, setOpen] = useState(false);
  const ref = useRef<HTMLButtonElement | null>(null);
  const current = items.find((i) => i.value === value);
  const close = useCallback(() => setOpen(false), []);
  return (
    <>
      <motion.button
        ref={ref}
        type="button"
        className={`select ${open ? 'is-open' : ''}`}
        onClick={() => setOpen((o) => !o)}
        whileTap={{ scale: 0.97 }}
        transition={spring.snappy}
        aria-label={label}
        aria-expanded={open}
      >
        {icon ?? current?.icon}
        <span className="select__label">{current?.label ?? '选择'}</span>
        <ChevronDown size={14} className="select__chev" />
      </motion.button>
      <Popover open={open} onClose={close} anchor={ref} width={width}>
        {label && <MenuLabel>{label}</MenuLabel>}
        {items.map((it) => (
          <MenuItem
            key={it.value}
            icon={it.icon}
            hint={it.hint}
            checked={it.value === value}
            onClick={() => {
              onChange(it.value);
              setOpen(false);
            }}
          >
            {it.label}
          </MenuItem>
        ))}
      </Popover>
    </>
  );
}

/* ------------------------------------------------------------------ Progress */

export const Progress: React.FC<{ value: number; className?: string }> = ({ value, className = '' }) => (
  <div className={`progress ${className}`}>
    <motion.div
      className="progress__bar"
      initial={false}
      animate={{ width: `${Math.max(2, Math.min(100, value))}%` }}
      transition={spring.soft}
    />
  </div>
);

export const ProgressRing: React.FC<{ value: number; size?: number; stroke?: number; children?: React.ReactNode }> = ({
  value,
  size = 36,
  stroke = 3,
  children,
}) => {
  const r = (size - stroke) / 2;
  const c = 2 * Math.PI * r;
  return (
    <span className="ring" style={{ width: size, height: size }}>
      <svg width={size} height={size} viewBox={`0 0 ${size} ${size}`}>
        <circle cx={size / 2} cy={size / 2} r={r} className="ring__track" strokeWidth={stroke} />
        <motion.circle
          cx={size / 2}
          cy={size / 2}
          r={r}
          className="ring__bar"
          strokeWidth={stroke}
          strokeDasharray={c}
          initial={false}
          animate={{ strokeDashoffset: c * (1 - Math.max(0, Math.min(100, value)) / 100) }}
          transition={spring.soft}
        />
      </svg>
      {children && <span className="ring__content">{children}</span>}
    </span>
  );
};

/* ------------------------------------------------------------------ Thumb (with graceful fallback) */

const FALLBACK_PALETTES: [string, string, string][] = [
  ['#0b1026', '#3b5bfd', '#22d3ee'],
  ['#1a0b2e', '#a855f7', '#f472b6'],
  ['#04161a', '#0ea5a4', '#a3e635'],
  ['#1c0f05', '#f97316', '#facc15'],
  ['#0a0f1c', '#64748b', '#e2e8f0'],
];

export function fallbackThumb(id: string, title: string, sub: string) {
  let h = 0;
  for (let i = 0; i < id.length; i++) h = (h * 31 + id.charCodeAt(i)) >>> 0;
  return createLiquidThumbDataUri(title, sub, FALLBACK_PALETTES[h % FALLBACK_PALETTES.length]);
}

export const Thumb: React.FC<{
  src?: string;
  alternatives?: string[];
  priority?: boolean;
  id: string;
  title: string;
  sub?: string;
  className?: string;
  alt?: string;
}> = ({ src, alternatives, priority, id, title, sub = '', className = '', alt }) => {
  // track by URL so a fast (cached) load can never be undone by a later reset
  const [broken, setBroken] = useState<string[]>([]);
  const [loadedSrc, setLoadedSrc] = useState<string | null>(null);
  const candidate = src && !broken.includes(src) ? src : alternatives?.find(url => !broken.includes(url));
  const real = candidate || fallbackThumb(id, title, sub);
  const imgRef = useRef<HTMLImageElement | null>(null);
  useLayoutEffect(() => {
    const el = imgRef.current;
    if (el && el.complete && el.naturalWidth > 0) setLoadedSrc(real);
  }, [real]);
  return (
    <img
      ref={imgRef}
      className={`thumb ${loadedSrc === real ? 'is-loaded' : ''} ${className}`}
      src={real}
      alt={alt ?? title}
      loading={priority ? 'eager' : 'lazy'}
      decoding="async"
      draggable={false}
      onLoad={() => setLoadedSrc(real)}
      onError={() => candidate && setBroken(prev => prev.includes(candidate) ? prev : [...prev, candidate])}
    />
  );
};

/* ------------------------------------------------------------------ Field */

export const TextField = React.forwardRef<
  HTMLInputElement,
  React.InputHTMLAttributes<HTMLInputElement> & { icon?: React.ReactNode; trailing?: React.ReactNode }
>(function TextField({ icon, trailing, className = '', ...rest }, ref) {
  return (
    <label className={`field ${className}`}>
      {icon && <span className="field__icon">{icon}</span>}
      <input ref={ref} {...rest} />
      {trailing}
    </label>
  );
});

/* ------------------------------------------------------------------ Modal (liquid sheet) */

export const Modal: React.FC<{
  open: boolean;
  onClose: () => void;
  children: React.ReactNode;
  width?: number;
  className?: string;
  label?: string;
}> = ({ open, onClose, children, width = 880, className = '', label }) => {
  useEffect(() => {
    if (!open) return;
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onClose();
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [open, onClose]);

  return createPortal(
    <AnimatePresence>
      {open && (
        <motion.div
          className="modal-layer"
          initial={{ opacity: 0 }}
          animate={{ opacity: 1 }}
          exit={{ opacity: 0, transition: { duration: 0.2 } }}
          onPointerDown={(e) => e.target === e.currentTarget && onClose()}
        >
          <Glass
            radius={28}
            refraction={0}
            depth={0.05}
            frost={26}
            variant="strong"
            className={`modal ${className}`}
            style={{ width: `min(${width}px, calc(100vw - 48px))` }}
            initial={{ opacity: 0, scale: 0.92, y: 24 }}
            animate={{ opacity: 1, scale: 1, y: 0 }}
            exit={{ opacity: 0, scale: 0.96, y: 12, transition: { duration: 0.18 } }}
            transition={spring.soft}
            role="dialog"
            aria-modal="true"
            aria-label={label}
          >
            <button type="button" className="modal__close" onClick={onClose} aria-label="关闭">
              <X size={16} />
            </button>
            {children}
          </Glass>
        </motion.div>
      )}
    </AnimatePresence>,
    document.body
  );
};

/* ------------------------------------------------------------------ Confirm dialog */

export const ConfirmDialog: React.FC<{
  open: boolean;
  title: string;
  message: React.ReactNode;
  confirmText?: string;
  danger?: boolean;
  onConfirm: () => void;
  onCancel: () => void;
}> = ({ open, title, message, confirmText = '确定', danger, onConfirm, onCancel }) => (
  <Modal open={open} onClose={onCancel} width={400} className="confirm" label={title}>
    <div className="confirm__body">
      <div className={`confirm__icon ${danger ? 'is-danger' : ''}`}>
        <AlertTriangle size={22} />
      </div>
      <h3>{title}</h3>
      <p>{message}</p>
      <div className="confirm__actions">
        <Button variant="glass" block onClick={onCancel}>
          取消
        </Button>
        <Button variant={danger ? 'danger' : 'primary'} block onClick={onConfirm}>
          {confirmText}
        </Button>
      </div>
    </div>
  </Modal>
);

/* ------------------------------------------------------------------ Toasts */

const TOAST_ICON = {
  info: <Info size={16} />,
  success: <CheckCircle2 size={16} />,
  warning: <AlertTriangle size={16} />,
  error: <XCircle size={16} />,
};

export const Toaster: React.FC<{ toasts: ToastItem[]; onDismiss: (id: string) => void }> = ({ toasts, onDismiss }) =>
  createPortal(
    <div className="toaster">
      <AnimatePresence initial={false}>
        {toasts.map((t) => (
          <motion.div
            key={t.id}
            layout
            initial={{ opacity: 0, y: 24, scale: 0.9 }}
            animate={{ opacity: 1, y: 0, scale: 1 }}
            exit={{ opacity: 0, scale: 0.9, transition: { duration: 0.16 } }}
            transition={spring.soft}
          >
            <Glass radius={999} refraction={36} depth={0.2} variant="strong" className={`toast toast--${t.level}`} onClick={() => onDismiss(t.id)}>
              <span className="toast__icon">{TOAST_ICON[t.level]}</span>
              <span className="toast__msg">{t.message}</span>
            </Glass>
          </motion.div>
        ))}
      </AnimatePresence>
    </div>,
    document.body
  );

/* ------------------------------------------------------------------ Section / Card helpers */

type PanelProps = React.HTMLAttributes<HTMLDivElement> & { title?: React.ReactNode; desc?: React.ReactNode; action?: React.ReactNode; icon?: React.ReactNode };

export const Panel = React.forwardRef<HTMLElement, PanelProps>(function Panel(
  { title, desc, action, icon, className = '', children, ...rest },
  ref
) {
  return (
    <section ref={ref} className={`panel ${className}`} {...rest}>
      {(title || action) && (
        <header className="panel__head">
          {icon && <span className="panel__icon">{icon}</span>}
          <div className="panel__titles">
            {title && <h2>{title}</h2>}
            {desc && <p>{desc}</p>}
          </div>
          {action && <div className="panel__action">{action}</div>}
        </header>
      )}
      {children}
    </section>
  );
});

export const Row: React.FC<{ title: React.ReactNode; desc?: React.ReactNode; children?: React.ReactNode; icon?: React.ReactNode }> = ({
  title,
  desc,
  children,
  icon,
}) => (
  <div className="row">
    {icon && <span className="row__icon">{icon}</span>}
    <div className="row__text">
      <div className="row__title">{title}</div>
      {desc && <div className="row__desc">{desc}</div>}
    </div>
    <div className="row__control">{children}</div>
  </div>
);

export const Empty: React.FC<{ icon: React.ReactNode; title: string; desc?: React.ReactNode; children?: React.ReactNode }> = ({
  icon,
  title,
  desc,
  children,
}) => (
  <motion.div className="empty" initial={{ opacity: 0, y: 10 }} animate={{ opacity: 1, y: 0 }} transition={spring.soft}>
    <div className="empty__icon">{icon}</div>
    <h3>{title}</h3>
    {desc && <p>{desc}</p>}
    {children && <div className="empty__actions">{children}</div>}
  </motion.div>
);
