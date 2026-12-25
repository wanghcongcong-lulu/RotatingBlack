/// <reference types="vite/client" />
import React, { useEffect, useState } from 'react';
import { AnimatePresence, motion } from 'motion/react';

/**
 * Full-screen macOS Liquid Glass startup splash animation (2s minimum, waits for initialization).
 * Plays bespoke ./splash.mp4 (+ ./splash-poster.png) when available, and seamlessly
 * falls back to the GPU Liquid Glass lens animation if video is absent or fails to load.
 * Never blocks background bridge initialization.
 */
const HAS_BUNDLED_SPLASH_VIDEO =
  Object.keys(import.meta.glob('/public/splash.mp4', { eager: false })).length > 0;

export const SplashScreen: React.FC<{ ready: boolean; onFinished: () => void }> = ({ ready, onFinished }) => {
  const [introPlayed, setIntroPlayed] = useState(false);
  const [phase, setPhase] = useState<'active' | 'exiting' | 'done'>('active');
  const [videoReady, setVideoReady] = useState(false);
  const [videoFailed, setVideoFailed] = useState(!HAS_BUNDLED_SPLASH_VIDEO);

  useEffect(() => {
    const intro = window.setTimeout(() => setIntroPlayed(true), 1620);
    return () => window.clearTimeout(intro);
  }, []);

  useEffect(() => {
    if (!introPlayed || !ready) return;
    setPhase('exiting');
    const done = window.setTimeout(() => {
      setPhase('done');
      onFinished();
    }, 380);
    return () => window.clearTimeout(done);
  }, [introPlayed, ready, onFinished]);

  if (phase === 'done') return null;

  return (
    <AnimatePresence>
      {phase === 'active' && (
        <motion.div
          key="wcc-splash"
          className="splash"
          role="presentation"
          aria-label="Rotating Black 启动中"
          initial={{ opacity: 1 }}
          animate={{ opacity: 1 }}
          exit={{ opacity: 0, scale: 1.03, filter: 'blur(10px)' }}
          transition={{ duration: 0.38, ease: [0.22, 1, 0.36, 1] }}
        >
          {!videoFailed && (
            <video
              className={`splash__video ${videoReady ? 'is-ready' : ''}`}
              src="./splash.mp4"
              poster="./splash-poster.png"
              autoPlay
              muted
              playsInline
              preload="auto"
              onLoadedData={() => setVideoReady(true)}
              onError={() => setVideoFailed(true)}
            />
          )}

          {(!videoReady || videoFailed) && (
            <div className="splash__stage">
              <motion.div
                className="splash__lens"
                initial={{ opacity: 0, scale: 0.78, y: 12 }}
                animate={{ opacity: 1, scale: 1, y: 0 }}
                transition={{ duration: 0.65, ease: [0.22, 1, 0.36, 1] }}
              >
                <img
                  src="./icon-512.png"
                  alt="Rotating Black"
                  className="splash__icon"
                  draggable={false}
                />
                <span className="splash__sweep" aria-hidden />
                <span className="splash__rim" aria-hidden />
              </motion.div>

              <motion.h1
                className="splash__title"
                initial={{ opacity: 0, y: 12, letterSpacing: '0.08em' }}
                animate={{ opacity: 1, y: 0, letterSpacing: '-0.025em' }}
                transition={{ delay: 0.24, duration: 0.62, ease: [0.22, 1, 0.36, 1] }}
              >
                Rotating Black
              </motion.h1>

              <motion.p
                className="splash__sub"
                initial={{ opacity: 0, y: 8 }}
                animate={{ opacity: 1, y: 0 }}
                transition={{ delay: 0.42, duration: 0.52, ease: [0.22, 1, 0.36, 1] }}
              >
                {introPlayed && !ready ? '正在加载壁纸库和设置…' : '极简液态壁纸 · 开发者：爱运动的Cc'}
              </motion.p>

              <motion.div
                className="splash__bar"
                initial={{ opacity: 0 }}
                animate={{ opacity: 1 }}
                transition={{ delay: 0.3, duration: 0.3 }}
              >
                <motion.span
                  className="splash__bar-fill"
                  initial={{ scaleX: 0 }}
                  animate={{ scaleX: 1 }}
                  transition={{ delay: 0.2, duration: 1.4, ease: [0.22, 1, 0.36, 1] }}
                />
              </motion.div>
            </div>
          )}
        </motion.div>
      )}
    </AnimatePresence>
  );
};
