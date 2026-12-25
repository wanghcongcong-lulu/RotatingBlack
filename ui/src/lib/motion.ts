import type { Transition, Variants } from 'motion/react';

/** Spring presets — tuned for 60–240 Hz, critically-damped feel with a hint of liquid overshoot. */
export const spring = {
  /** snappy UI feedback (buttons, toggles) */
  snappy: { type: 'spring', stiffness: 520, damping: 34, mass: 0.7 } as Transition,
  /** gliding indicators (nav pill, segmented thumb) — slight jelly overshoot */
  glide: { type: 'spring', stiffness: 380, damping: 30, mass: 0.9 } as Transition,
  /** panels, sheets, modals */
  soft: { type: 'spring', stiffness: 260, damping: 30, mass: 1 } as Transition,
  /** gentle layout reflow for grids */
  layout: { type: 'spring', stiffness: 300, damping: 34, mass: 0.9 } as Transition,
  /** liquid wobble (knobs swelling) */
  jelly: { type: 'spring', stiffness: 600, damping: 18, mass: 0.6 } as Transition,
};

export const ease = {
  out: [0.22, 1, 0.36, 1] as [number, number, number, number],
  inOut: [0.65, 0, 0.35, 1] as [number, number, number, number],
};

export const pageVariants: Variants = {
  initial: { opacity: 0, y: 14, scale: 0.992 },
  animate: { opacity: 1, y: 0, scale: 1, transition: { duration: 0.42, ease: ease.out } },
  exit: { opacity: 0, y: -8, scale: 0.996, transition: { duration: 0.18, ease: ease.inOut } },
};

export const gridContainer: Variants = {
  animate: { transition: { staggerChildren: 0.035, delayChildren: 0.04 } },
};

export const gridItem: Variants = {
  initial: { opacity: 0, y: 18, scale: 0.97 },
  animate: { opacity: 1, y: 0, scale: 1, transition: spring.soft },
  exit: { opacity: 0, scale: 0.94, transition: { duration: 0.16 } },
};
