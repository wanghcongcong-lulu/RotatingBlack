import React, { useCallback, useEffect, useRef, useState } from 'react';
import { AnimatePresence, motion } from 'motion/react';
import {
  Search,
  X,
  Download,
  Sun,
  Moon,
  Minus,
  Square,
  Copy,
  Monitor,
  MonitorCheck,
  Layers,
  RotateCcw,
  Play,
  Film,
  Globe,
  Image as ImageIcon,
  CheckCircle2,
} from 'lucide-react';
import { spring } from '../lib/motion';
import { BUSY_STATUSES, useApp } from '../lib/AppContext';
import { MenuItem, MenuLabel, Popover, Progress, ProgressRing } from './ui';
import { formatBytes, formatEta, formatSpeed, getDownloadStatusLabel, getErrorCodeHint } from '../utils/format';
import type { DownloadTask } from '../types';

export const TopBar: React.FC = () => {
  const app = useApp();
  const { search, setSearch, page, navigate, settings, windowAction } = app;
  const inputRef = useRef<HTMLInputElement | null>(null);
  const [maximized, setMaximized] = useState(false);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.ctrlKey || e.metaKey) && (e.key === 'k' || e.key === 'f')) {
        e.preventDefault();
        inputRef.current?.focus();
        inputRef.current?.select();
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  const searchScopes: Partial<Record<typeof page, string>> = {
    library: '我的壁纸', favorites: '收藏夹', recent: '最近使用', downloads: '下载记录',
  };
  const placeholder = searchScopes[page] ? `搜索${searchScopes[page]}…` : '搜索 4K 动态与静态壁纸…';

  const toggleMax = () => {
    const next = !maximized;
    setMaximized(next);
    windowAction(next ? 'maximize' : 'restore');
  };

  return (
    <header className="topbar">
      <div className="search">
        <Search size={15} />
        <input
          ref={inputRef}
          value={search}
          placeholder={placeholder}
          onChange={(e) => {
            setSearch(e.target.value);
            if (e.target.value && !searchScopes[page] && page !== 'discover') navigate('discover');
          }}
          onKeyDown={(e) => e.key === 'Escape' && (setSearch(''), inputRef.current?.blur())}
        />
        <AnimatePresence initial={false} mode="wait">
          {search ? (
            <motion.button
              key="clear"
              type="button"
              className="tb-btn"
              style={{ height: 26, minWidth: 26, padding: 0 }}
              onClick={() => setSearch('')}
              initial={{ scale: 0.5, opacity: 0 }}
              animate={{ scale: 1, opacity: 1 }}
              exit={{ scale: 0.5, opacity: 0 }}
              aria-label="清空搜索"
            >
              <X size={14} />
            </motion.button>
          ) : (
            <motion.span key="kbd" className="kbd" initial={{ opacity: 0 }} animate={{ opacity: 1 }} exit={{ opacity: 0 }}>
              Ctrl K
            </motion.span>
          )}
        </AnimatePresence>
      </div>

      <div
        className="topbar__drag"
        onMouseDown={(e) => e.button === 0 && e.detail === 1 && windowAction('drag')}
        onDoubleClick={toggleMax}
      />

      <div className="topbar__cluster">
        <TargetPicker />
        <DownloadsButton />
        <motion.button
          type="button"
          className="tb-btn"
          whileTap={{ scale: 0.88, rotate: -20 }}
          transition={spring.jelly}
          onClick={() => void app.saveSettings({ theme: settings.theme === 'dark' ? 'light' : 'dark' })}
          aria-label="切换明暗主题"
          title="切换明暗主题"
        >
          <AnimatePresence mode="wait" initial={false}>
            <motion.span
              key={settings.theme}
              style={{ display: 'grid' }}
              initial={{ rotate: -90, scale: 0.4, opacity: 0 }}
              animate={{ rotate: 0, scale: 1, opacity: 1 }}
              exit={{ rotate: 90, scale: 0.4, opacity: 0 }}
              transition={{ duration: 0.2 }}
            >
              {settings.theme === 'dark' ? <Moon size={16} /> : <Sun size={16} />}
            </motion.span>
          </AnimatePresence>
        </motion.button>
      </div>

      <div className="win-controls">
        <button type="button" className="win-btn" onClick={() => windowAction('minimize')} aria-label="最小化">
          <Minus size={15} />
        </button>
        <button type="button" className="win-btn" onClick={toggleMax} aria-label={maximized ? '还原' : '最大化'}>
          {maximized ? <Copy size={12} /> : <Square size={12} />}
        </button>
        <button type="button" className="win-btn win-btn--close" onClick={() => windowAction('close')} aria-label="关闭">
          <X size={16} />
        </button>
      </div>
    </header>
  );
};

/* ---------------------------------------------------------------- target monitor */

const TargetPicker: React.FC = () => {
  const { monitors, targetMonitorId, setTargetMonitorId, monitorLabel } = useApp();
  const [open, setOpen] = useState(false);
  const ref = useRef<HTMLButtonElement | null>(null);
  const close = useCallback(() => setOpen(false), []);
  if (monitors.length === 0) return null;

  return (
    <>
      <button ref={ref} type="button" className="tb-btn" onClick={() => setOpen((o) => !o)} title="壁纸应用到哪块屏幕">
        {targetMonitorId === 'all' ? <Layers size={15} /> : <Monitor size={15} />}
        <span>{monitorLabel(targetMonitorId)}</span>
      </button>
      <Popover open={open} onClose={close} anchor={ref} width={250}>
        <MenuLabel>应用壁纸到</MenuLabel>
        {monitors.map((m) => (
          <MenuItem
            key={m.id}
            icon={m.activeWallpaperId ? <MonitorCheck size={15} /> : <Monitor size={15} />}
            hint={`${m.width}×${m.height}`}
            checked={targetMonitorId === m.id}
            onClick={() => {
              setTargetMonitorId(m.id);
              close();
            }}
          >
            {monitorLabel(m.id)}
          </MenuItem>
        ))}
        {monitors.length > 1 && (
          <MenuItem
            icon={<Layers size={15} />}
            checked={targetMonitorId === 'all'}
            onClick={() => {
              setTargetMonitorId('all');
              close();
            }}
          >
            全部屏幕
          </MenuItem>
        )}
      </Popover>
    </>
  );
};

/* ---------------------------------------------------------------- downloads */

const typeIcon = (t: string) => (t === 'video' ? <Film size={16} /> : t === 'web' ? <Globe size={16} /> : <ImageIcon size={16} />);

const DownloadsButton: React.FC = () => {
  const app = useApp();
  const { downloadTasks, downloads, downloadStats } = app;
  const [open, setOpen] = useState(false);
  const ref = useRef<HTMLButtonElement | null>(null);
  const close = useCallback(() => setOpen(false), []);

  const merged: DownloadTask[] = downloadTasks.map((t) => {
    const p = downloads[t.wallpaperId];
    return p ? { ...t, percent: p.percent ?? t.percent, speedBytesPerSec: p.speedBytesPerSec ?? t.speedBytesPerSec, etaSeconds: p.etaSeconds ?? t.etaSeconds, receivedBytes: p.receivedBytes ?? t.receivedBytes, status: (p.status as DownloadTask['status']) ?? t.status } : t;
  });
  const sorted = [...merged].sort((a, b) => Number(BUSY_STATUSES.has(b.status)) - Number(BUSY_STATUSES.has(a.status)) || (b.updatedAt || '').localeCompare(a.updatedAt || ''));

  return (
    <>
      <button ref={ref} type="button" className="tb-btn" onClick={() => setOpen((o) => !o)} aria-label="下载队列" title="下载队列">
        {downloadStats.active > 0 ? (
          <ProgressRing value={downloadStats.avg} size={26} stroke={2.5}>
            <Download size={11} />
          </ProgressRing>
        ) : (
          <Download size={16} />
        )}
        {downloadStats.failed > 0 && <span className="tb-dot" />}
      </button>
      <Popover open={open} onClose={close} anchor={ref} width={360}>
        <div className="dl">
          <div className="dl__head">
            <button className="dl__link" type="button" onClick={() => { app.navigate('downloads'); close(); }}>下载管理</button>
            <span style={{ fontSize: 12, color: 'var(--text-3)' }}>
              {downloadStats.active ? `${downloadStats.active} 个进行中` : `${sorted.length} 条记录`}
            </span>
          </div>
          {sorted.length === 0 ? (
            <div className="dl__empty">还没有下载任务，去「发现」看看吧</div>
          ) : (
            sorted.map((t) => {
              const busy = BUSY_STATUSES.has(t.status);
              const failed = t.status === 'failed' || t.status === 'cancelled';
              const installed = app.libraryMap.get(t.wallpaperId);
              return (
                <motion.div key={t.wallpaperId} className="dl__item" layout transition={spring.layout}>
                  <span className="dl__icon">{t.status === 'completed' ? <CheckCircle2 size={17} color="var(--success)" /> : typeIcon(t.type)}</span>
                  <div className="dl__body">
                    <div className="dl__title">{t.title || t.wallpaperId}</div>
                    <div className={`dl__sub ${t.status === 'failed' ? 'is-error' : ''}`}>
                      {busy
                        ? `${getDownloadStatusLabel(t.status)} · ${t.percent}% · ${formatSpeed(t.speedBytesPerSec)} · 剩余 ${formatEta(t.etaSeconds)}`
                        : failed
                          ? getErrorCodeHint(t.errorCode) || t.errorMessage || getDownloadStatusLabel(t.status)
                          : `${getDownloadStatusLabel(t.status)} · ${formatBytes(t.totalBytes)}`}
                    </div>
                    {busy && <Progress value={t.percent} />}
                  </div>
                  {busy ? (
                    <button type="button" className="tb-btn" onClick={() => void app.cancelDownload(t.wallpaperId)} aria-label="取消" title="取消（保留断点）">
                      <X size={15} />
                    </button>
                  ) : failed ? (
                    <button type="button" className="tb-btn" onClick={() => void app.retryDownload(t.wallpaperId)} aria-label="重试" title="断点续传">
                      <RotateCcw size={15} />
                    </button>
                  ) : installed ? (
                    <button
                      type="button"
                      className="tb-btn"
                      onClick={() => {
                        void app.applyWallpaper(installed.id);
                        close();
                      }}
                      aria-label="应用"
                      title="立即应用"
                    >
                      <Play size={15} />
                    </button>
                  ) : null}
                </motion.div>
              );
            })
          )}
        </div>
      </Popover>
    </>
  );
};
