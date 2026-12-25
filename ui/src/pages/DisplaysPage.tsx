import React, { useEffect, useMemo, useState } from 'react';
import { AnimatePresence, motion } from 'motion/react';
import { Monitor, Star, Square, Images, Volume2, VolumeX, Maximize, Shrink, StretchHorizontal, Gamepad2, AppWindow, Gauge, Play, Pause } from 'lucide-react';
import { useApp } from '../lib/AppContext';
import { spring } from '../lib/motion';
import { Button, Panel, Row, Segmented, Slider, Switch, Thumb } from '../components/ui';
import type { ScaleMode } from '../types';

export const DisplaysPage: React.FC = () => {
  const app = useApp();
  const { monitors, settings } = app;
  const [sel, setSel] = useState(() => (app.targetMonitorId !== 'all' ? app.targetMonitorId : monitors.find((m) => m.isPrimary)?.id ?? monitors[0]?.id));
  const [vol, setVol] = useState(settings.volume);
  useEffect(() => setVol(settings.volume), [settings.volume]);
  useEffect(() => {
    if (!monitors.find((m) => m.id === sel) && monitors[0]) setSel(monitors[0].id);
  }, [monitors, sel]);

  const layout = useMemo(() => {
    if (!monitors.length) return [];
    const minX = Math.min(...monitors.map((m) => m.x));
    const minY = Math.min(...monitors.map((m) => m.y));
    const maxX = Math.max(...monitors.map((m) => m.x + m.width));
    const maxY = Math.max(...monitors.map((m) => m.y + m.height));
    const W = maxX - minX;
    const H = maxY - minY;
    // stage is ~ 100% x 300px; fit with padding, gap between screens
    return monitors.map((m) => ({ m, x: (m.x - minX) / W, y: (m.y - minY) / H, w: m.width / W, h: m.height / H, aspect: W / H }));
  }, [monitors]);

  const aspect = layout[0]?.aspect ?? 16 / 9;
  const stageH = 300;
  const pad = 40;
  const boxH = stageH - pad * 2;
  const boxW = boxH * aspect;

  const mon = monitors.find((m) => m.id === sel);
  const wp = mon?.activeWallpaperId ? app.libraryMap.get(mon.activeWallpaperId) : undefined;

  return (
    <>
      <div className="page-head">
        <div>
          <h1>显示器</h1>
          <p>
            {monitors.length} 块屏幕 · {app.appInfo.desktopMode}
          </p>
        </div>
        <div className="page-head__actions">
          <Button variant="glass" icon={app.pausedAll ? <Play size={15} /> : <Pause size={15} />} onClick={() => void app.togglePauseAll()}>
            {app.pausedAll ? '全部继续' : '全部暂停'}
          </Button>
          <Button variant="glass" icon={<Square size={14} />} disabled={app.activeCount === 0} onClick={() => void app.stopWallpaper('all')}>
            全部停止
          </Button>
        </div>
      </div>

      <div className="stage">
        <div className="stage__grid" />
        <div style={{ position: 'absolute', left: '50%', top: pad, width: boxW, height: boxH, transform: 'translateX(-50%)', maxWidth: 'calc(100% - 60px)' }}>
          {layout.map(({ m, x, y, w, h }, i) => {
            const active = m.activeWallpaperId ? app.libraryMap.get(m.activeWallpaperId) : undefined;
            return (
              <motion.div
                key={m.id}
                className={`screen ${sel === m.id ? 'is-selected' : ''}`}
                style={{ left: `calc(${x * 100}% + 6px)`, top: `calc(${y * 100}% + 6px)`, width: `calc(${w * 100}% - 12px)`, height: `calc(${h * 100}% - 12px)` }}
                initial={{ opacity: 0, y: 20, scale: 0.94 }}
                animate={{ opacity: 1, y: 0, scale: sel === m.id ? 1.02 : 1 }}
                whileHover={{ scale: 1.03 }}
                transition={{ ...spring.soft, delay: i * 0.05 }}
                onClick={() => {
                  setSel(m.id);
                  app.setTargetMonitorId(m.id);
                }}
              >
                <AnimatePresence mode="popLayout">
                  {active ? (
                    <motion.div key={active.id} style={{ position: 'absolute', inset: 0 }} initial={{ opacity: 0 }} animate={{ opacity: m.isPaused || app.pausedAll ? 0.55 : 1 }} exit={{ opacity: 0 }}>
                      <Thumb src={app.thumbUrl(active.thumbnailUrl)} id={active.id} title={active.title} />
                    </motion.div>
                  ) : (
                    <motion.div key="idle" className="screen__idle" initial={{ opacity: 0 }} animate={{ opacity: 1 }}>
                      未设置
                    </motion.div>
                  )}
                </AnimatePresence>
                <div className="screen__label">
                  <span className="badge">
                    {m.isPrimary ? <Star size={10} fill="currentColor" /> : <Monitor size={10} />}
                    {i + 1}
                  </span>
                  <span className="badge">
                    {m.width}×{m.height}
                  </span>
                </div>
              </motion.div>
            );
          })}
        </div>
      </div>

      <div className="display-cols">
        <Panel icon={<Monitor size={17} />} title={mon ? app.monitorLabel(mon.id) : '显示器'} desc={mon?.deviceName}>
          {mon && (
            <>
              <div className="kv">
                <div className="spec">
                  <div className="spec__label">分辨率</div>
                  <div className="spec__value">
                    {mon.width} × {mon.height}
                  </div>
                </div>
                <div className="spec">
                  <div className="spec__label">刷新率 / 缩放</div>
                  <div className="spec__value">
                    {mon.refreshRate ? `${mon.refreshRate} Hz` : '—'} · {Math.round(mon.dpiScale * 100)}%
                  </div>
                </div>
              </div>
              <div className="now-card" style={{ marginTop: 12, background: 'var(--fill)', backdropFilter: 'none' }}>
                <div className="now-card__thumb">
                  {wp ? <Thumb src={app.thumbUrl(wp.thumbnailUrl)} id={wp.id} title={wp.title} /> : <div className="screen__idle"><Monitor size={18} /></div>}
                </div>
                <div className="now-card__body">
                  <div className="now-card__mon">{wp ? (mon.isPaused || app.pausedAll ? '已暂停' : '应用中') : '空闲'}</div>
                  <div className={`now-card__title ${wp ? '' : 'now-card__idle'}`}>{wp?.title ?? '未设置动态壁纸'}</div>
                </div>
              </div>
              <div style={{ display: 'flex', gap: 8, marginTop: 12 }}>
                <Button variant="primary" block icon={<Images size={15} />} onClick={() => app.navigate('library')}>
                  更换壁纸
                </Button>
                {wp && (
                  <Button variant="glass" icon={<Square size={14} />} onClick={() => void app.stopWallpaper(mon.id)}>
                    停止
                  </Button>
                )}
              </div>
            </>
          )}
        </Panel>

        <Panel icon={<Gauge size={17} />} title="播放与性能" desc="对所有屏幕生效">
          <Row icon={settings.muted ? <VolumeX size={15} /> : <Volume2 size={15} />} title="壁纸音量" desc={settings.muted ? '已静音' : `${vol}%`}>
            <Slider value={settings.muted ? 0 : vol} onChange={setVol} onCommit={(v) => void app.saveSettings({ volume: v, muted: false })} label="音量" className="" />
            <Switch checked={!settings.muted} onChange={(on) => void app.saveSettings({ muted: !on })} label="声音" />
          </Row>
          <Row icon={<Maximize size={15} />} title="画面缩放">
            <Segmented<ScaleMode>
              size="sm"
              value={settings.scaleMode}
              onChange={(scaleMode) => void app.saveSettings({ scaleMode })}
              items={[
                { value: 'fill', label: '填充', icon: <Maximize size={12} /> },
                { value: 'fit', label: '适应', icon: <Shrink size={12} /> },
                { value: 'stretch', label: '拉伸', icon: <StretchHorizontal size={12} /> },
              ]}
            />
          </Row>
          <Row title="视频与网页帧率上限" desc="场景同时遵循作品中设置的帧率上限">
            <Segmented value={String(settings.fpsLimit)}
              onChange={(v) => void app.saveSettings({ fpsLimit: Number(v) })}
              items={[15, 24, 30, 60].map(fps => ({ value: String(fps), label: String(fps) }))} />
          </Row>
          <Row title="仅暂停前台窗口所在屏幕" desc="全屏或最大化时，其他显示器继续播放">
            <Switch checked={settings.perDisplayPause} onChange={(perDisplayPause) => void app.saveSettings({ perDisplayPause })} label="分屏暂停" />
          </Row>
          <Row title="使用电池时暂停">
            <Switch checked={settings.pauseOnBattery} onChange={(pauseOnBattery) => void app.saveSettings({ pauseOnBattery })} label="电池暂停" />
          </Row>
          <Row icon={<Gamepad2 size={15} />} title="全屏应用时暂停" desc="玩游戏、看视频时自动让出性能">
            <Switch checked={settings.pauseOnFullscreen} onChange={(pauseOnFullscreen) => void app.saveSettings({ pauseOnFullscreen })} label="全屏时暂停" />
          </Row>
          <Row icon={<AppWindow size={15} />} title="窗口最大化时暂停" desc="桌面被遮挡时停止渲染">
            <Switch checked={settings.pauseOnMaximized} onChange={(pauseOnMaximized) => void app.saveSettings({ pauseOnMaximized })} label="最大化时暂停" />
          </Row>
        </Panel>
      </div>
    </>
  );
};
