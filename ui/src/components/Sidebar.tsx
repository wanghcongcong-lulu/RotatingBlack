import React, { useEffect, useState } from 'react';
import { AnimatePresence, motion } from 'motion/react';
import {
  Compass,
  WandSparkles,
  Images,
  Heart,
  History,
  Download,
  Repeat,
  MonitorSmartphone,
  Settings2,
  Pause,
  Play,
  SkipForward,
  Square,
  Volume2,
  VolumeX,
  PanelLeftClose,
  PanelLeftOpen,
  ImageOff,
} from 'lucide-react';
import { spring } from '../lib/motion';
import { useApp } from '../lib/AppContext';
import { isDynamicItem } from '../lib/useStoreCatalog';
import { Slider, Thumb } from './ui';
import type { NavPage } from '../types';

type NavGroup = 'browse' | 'personal' | 'manage';
const NAV: { id: NavPage; label: string; icon: React.ReactNode; group: NavGroup }[] = [
  { id: 'discover', label: '发现', icon: <Compass size={19} />, group: 'browse' },
  { id: 'library', label: '我的壁纸', icon: <Images size={19} />, group: 'browse' },
  { id: 'studio', label: '创作中心', icon: <WandSparkles size={19} />, group: 'browse' },
  { id: 'favorites', label: '收藏夹', icon: <Heart size={19} />, group: 'personal' },
  { id: 'recent', label: '最近使用', icon: <History size={19} />, group: 'personal' },
  { id: 'downloads', label: '下载管理', icon: <Download size={19} />, group: 'personal' },
  { id: 'playlist', label: '轮播计划', icon: <Repeat size={19} />, group: 'manage' },
  { id: 'displays', label: '显示器', icon: <MonitorSmartphone size={19} />, group: 'manage' },
  { id: 'settings', label: '设置', icon: <Settings2 size={19} />, group: 'manage' },
];

export const Sidebar: React.FC = () => {
  const app = useApp();
  const { page, navigate, library, monitors, sidebarCollapsed: collapsed, setSidebarCollapsed, downloadStats } = app;

  // auto-collapse on narrow windows
  const [narrow, setNarrow] = useState(() => window.innerWidth < 1080);
  useEffect(() => {
    const on = () => setNarrow(window.innerWidth < 1080);
    window.addEventListener('resize', on);
    return () => window.removeEventListener('resize', on);
  }, []);
  const isCollapsed = collapsed || narrow;

  const badges: Partial<Record<NavPage, { n: number; accent?: boolean }>> = {
    library: { n: library.length },
    favorites: { n: app.favorites.length },
    downloads: downloadStats.active ? { n: downloadStats.active, accent: true }
      : downloadStats.failed ? { n: downloadStats.failed } : undefined,
    displays: monitors.length > 1 ? { n: monitors.length } : undefined,
  };

  const renderGroup = (group: NavGroup) =>
    NAV.filter((n) => n.group === group).map((n) => {
      const active = page === n.id;
      const b = badges[n.id];
      return (
        <motion.button
          key={n.id}
          type="button"
          className={`nav__item ${active ? 'is-active' : ''}`}
          onClick={() => navigate(n.id)}
          whileTap={{ scale: 0.96 }}
          transition={spring.snappy}
          title={isCollapsed ? n.label : undefined}
          aria-label={n.label}
          aria-current={active ? 'page' : undefined}
        >
          {active && (
            <motion.span
              layoutId="nav-pill"
              layoutDependency={page}
              className="nav__pill"
              transition={spring.glide}
            />
          )}
          {n.icon}
          {!isCollapsed && <span className="nav__label">{n.label}</span>}
          {b && b.n > 0 && (!isCollapsed || n.id === 'downloads') && (
            <span className={`nav__badge ${b.accent ? 'is-accent' : ''}`} aria-hidden>{b.n}</span>
          )}
        </motion.button>
      );
    });

  return (
    <motion.aside
      className={`sidebar ${isCollapsed ? 'is-collapsed' : ''}`}
      initial={false}
      animate={{ width: isCollapsed ? 72 : 228 }}
      transition={spring.soft}
    >
      <div className="sidebar__brand" onMouseDown={(e) => e.button === 0 && !(e.target as HTMLElement).closest('button') && app.windowAction('drag')}>
        <img className="sidebar__logo" src="./icon-512.png" alt="Rotating Black" draggable={false} />
        {!isCollapsed && (
          <motion.div className="sidebar__brand-text" initial={{ opacity: 0, x: -6 }} animate={{ opacity: 1, x: 0 }}>
            <strong>Rotating Black</strong>
          </motion.div>
        )}
        {!narrow && !isCollapsed && (
          <motion.button
            type="button"
            className="sidebar__badge-toggle"
            whileTap={{ scale: 0.92 }}
            transition={spring.snappy}
            onClick={() => setSidebarCollapsed(true)}
            aria-label="收起侧栏"
            title="收起侧栏"
          >
            <PanelLeftClose size={14} />
          </motion.button>
        )}
      </div>

      {!narrow && isCollapsed && (
        <div className="sidebar__expand-row">
          <motion.button
            type="button"
            className="sidebar__badge-toggle"
            whileTap={{ scale: 0.92 }}
            transition={spring.snappy}
            onClick={() => setSidebarCollapsed(false)}
            aria-label="展开侧栏"
            title="展开侧栏"
          >
            <PanelLeftOpen size={14} />
          </motion.button>
        </div>
      )}

      <nav className="nav" aria-label="主导航">
        {!isCollapsed && <div className="sidebar__section">浏览</div>}
        {renderGroup('browse')}
        {!isCollapsed ? <div className="sidebar__section">个人空间</div> : <div className="nav__separator" />}
        {renderGroup('personal')}
        {!isCollapsed ? <div className="sidebar__section">管理</div> : <div className="nav__separator" />}
        {renderGroup('manage')}
      </nav>

      <div className="sidebar__spacer" />

      {isCollapsed ? <NowPlayingMini /> : <NowPlaying />}
    </motion.aside>
  );
};

const NowPlayingMini: React.FC = () => {
  const { nowPlaying, pausedAll, togglePauseAll, stopWallpaper } = useApp();
  if (!nowPlaying) return null;
  const isDynamic = isDynamicItem(nowPlaying.wallpaper);
  return (
    <div className="np-mini">
      {isDynamic ? (
        <motion.button
          type="button"
          className="np-bar__icon-btn np-bar__icon-btn--primary"
          whileTap={{ scale: 0.9 }}
          onClick={() => void togglePauseAll()}
          aria-label={pausedAll ? '继续播放' : '暂停全部'}
          title={pausedAll ? '继续播放' : '暂停全部'}
        >
          {pausedAll ? <Play size={14} fill="currentColor" /> : <Pause size={14} fill="currentColor" />}
        </motion.button>
      ) : (
        <motion.button
          type="button"
          className="np-bar__icon-btn"
          whileTap={{ scale: 0.9 }}
          onClick={() => void stopWallpaper('all')}
          aria-label="停用壁纸"
          title="停用当前静态壁纸"
        >
          <Square size={13} />
        </motion.button>
      )}
    </div>
  );
};

const NowPlaying: React.FC = () => {
  const app = useApp();
  const { nowPlaying, pausedAll, settings, thumbUrl, playlistMonitorId, appInfo } = app;
  const [vol, setVol] = useState(settings.volume);
  useEffect(() => setVol(settings.volume), [settings.volume]);

  const isDynamic = nowPlaying ? isDynamicItem(nowPlaying.wallpaper) : false;

  return (
    <AnimatePresence mode="wait" initial={false}>
      {nowPlaying ? (
        <motion.div
          key="np"
          className="np-bar"
          initial={{ opacity: 0, y: 8 }}
          animate={{ opacity: 1, y: 0 }}
          exit={{ opacity: 0, y: 8 }}
          transition={spring.soft}
        >
          <div className="np-bar__head">
            <button
              type="button"
              className="np-bar__thumb"
              onClick={() => app.setLibraryDetail(nowPlaying.wallpaper)}
              title="查看壁纸详情"
            >
              <Thumb
                src={thumbUrl(nowPlaying.wallpaper.thumbnailUrl)}
                id={nowPlaying.wallpaper.id}
                title={nowPlaying.wallpaper.title}
              />
            </button>
            <div className="np-bar__info" onClick={() => app.setLibraryDetail(nowPlaying.wallpaper)}>
              <div className="np-bar__title" title={nowPlaying.wallpaper.title}>
                {nowPlaying.wallpaper.title}
              </div>
              <div className="np-bar__status">
                <span className={`np__dot ${isDynamic && (pausedAll || nowPlaying.monitor.isPaused) ? 'is-paused' : ''}`} />
                <span>
                  {isDynamic && (pausedAll || nowPlaying.monitor.isPaused)
                    ? appInfo.autoPausedReason
                      ? '自动暂停'
                      : '已暂停'
                    : '应用中'}
                </span>
              </div>
            </div>
            <button
              type="button"
              className="np-bar__stop"
              title="停用壁纸"
              aria-label="停用壁纸"
              onClick={() => void app.stopWallpaper('all')}
            >
              <Square size={12} />
            </button>
          </div>

          {isDynamic && (
            <div className="np-bar__media">
              <button
                type="button"
                className="np-bar__icon-btn"
                onClick={() => void app.togglePauseAll()}
                aria-label={pausedAll ? '继续播放' : '暂停全部'}
                title={pausedAll ? '继续播放' : '暂停全部'}
              >
                {pausedAll ? <Play size={13} fill="currentColor" /> : <Pause size={13} fill="currentColor" />}
              </button>
              <button
                type="button"
                className="np-bar__mute"
                onClick={() => void app.saveSettings({ muted: !settings.muted })}
                aria-label={settings.muted ? '取消静音' : '静音'}
                title={settings.muted ? '取消静音' : '静音'}
              >
                {settings.muted || vol === 0 ? <VolumeX size={13} /> : <Volume2 size={13} />}
              </button>
              <Slider
                className="slider--sm"
                value={settings.muted ? 0 : vol}
                onChange={setVol}
                onCommit={(v) => void app.saveSettings({ volume: v, muted: false })}
                label="壁纸音量"
              />
              {playlistMonitorId && (
                <button
                  type="button"
                  className="np-bar__mute"
                  title="轮播下一张"
                  aria-label="轮播下一张"
                  onClick={() => void app.nextPlaylist(playlistMonitorId)}
                >
                  <SkipForward size={13} />
                </button>
              )}
            </div>
          )}
        </motion.div>
      ) : (
        <motion.div key="empty" className="np-bar np-bar--empty" initial={{ opacity: 0 }} animate={{ opacity: 1 }} exit={{ opacity: 0 }}>
          <ImageOff size={15} />
          <span>当前未应用壁纸</span>
        </motion.div>
      )}
    </AnimatePresence>
  );
};
