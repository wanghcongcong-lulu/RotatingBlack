import React, { useCallback, useRef, useState } from 'react';
import { motion } from 'motion/react';
import {
  Download,
  Play,
  Heart,
  MoreHorizontal,
  Film,
  Globe,
  Image as ImageIcon,
  X,
  RotateCcw,
  Check,
  RefreshCw,
  Monitor,
  Layers,
  ListPlus,
  Info,
  Trash2,
  HardDrive,
  Flame,
  Radio,
} from 'lucide-react';
import { gridItem, spring } from '../lib/motion';
import { BUSY_STATUSES, useApp } from '../lib/AppContext';
import { usePreviewVideo } from '../lib/usePreviewVideo';
import { useStoreMedia } from '../lib/useStoreMedia';
import { Button, MenuItem, MenuLabel, MenuSep, Popover, Progress, Thumb } from './ui';
import type { StoreWallpaperItem, WallpaperItem, WallpaperType } from '../types';
import {
  formatBytes,
  formatDownloads,
  formatSpeed,
  getCategoryLabel,
  getDownloadStatusLabel,
  getTypeShortLabel,
} from '../utils/format';

export const TypeIcon: React.FC<{ type: WallpaperType; size?: number }> = ({ type, size = 12 }) =>
  type === 'video' ? <Film size={size} /> : type === 'web' ? <Globe size={size} /> : <ImageIcon size={size} />;

/** Hover-to-play video preview (delayed so quick mouse passes don't load media) */
function useHoverPreview(enabled: boolean) {
  const [play, setPlay] = useState(false);
  const [ready, setReady] = useState(false);
  const timer = useRef(0);
  const onEnter = useCallback(() => {
    if (!enabled) return;
    timer.current = window.setTimeout(() => setPlay(true), 380);
  }, [enabled]);
  const onLeave = useCallback(() => {
    window.clearTimeout(timer.current);
    setPlay(false);
    setReady(false);
  }, []);
  React.useEffect(() => {
    if (!enabled) onLeave();
    return () => window.clearTimeout(timer.current);
  }, [enabled, onLeave]);
  return { play: enabled && play, ready, setReady, onEnter, onLeave };
}

/* ======================================================================= Store card */

export const StoreCard: React.FC<{ item: StoreWallpaperItem; baseUrl: string; priority?: boolean }> = ({ item, baseUrl, priority }) => {
  const app = useApp();
  const installed = app.libraryMap.get(item.id);
  const progress = app.downloads[item.id];
  const task = app.taskMap.get(item.id);
  const status = progress?.status ?? progress?.stage ?? task?.status;
  const busy = status ? BUSY_STATUSES.has(status) : false;
  const retry = !busy && (task?.status === 'failed' || task?.status === 'cancelled');
  const hasUpdate = Boolean(installed) && (item.version ?? 1) > (installed?.version ?? 1);
  const pct = progress?.percent ?? task?.percent ?? 0;
  const speed = progress?.speedBytesPerSec ?? task?.speedBytesPerSec ?? 0;
  const isActive = installed ? app.monitors.some((m) => m.activeWallpaperId === installed.id) : false;

  const media = useStoreMedia(item, baseUrl, installed);
  const hp = useHoverPreview(item.type === 'video' && Boolean(media.preview) && app.page === 'discover' &&
    !app.perfMode && !app.storeDetail && !app.downloadStats.active);
  const previewRef = usePreviewVideo();

  return (
    <motion.article
      variants={gridItem}
      className={`card ${isActive ? 'is-active' : ''}`}
      whileHover={{ y: -4 }}
      transition={spring.layout}
      onMouseEnter={hp.onEnter}
      onMouseLeave={hp.onLeave}
      onClick={() => app.setStoreDetail(item)}
    >
      <div className="card__media">
        <Thumb {...media.cover} priority={priority} id={item.id} title={item.title} sub={item.resolution} />
        {hp.play && (
          <video
            ref={previewRef}
            className={hp.ready ? 'is-playing' : ''}
            src={media.preview}
            onError={media.retryOnline}
            muted
            loop
            autoPlay
            playsInline
            onPlaying={() => hp.setReady(true)}
          />
        )}
        <div className="card__shade" />
        <div className="card__badges">
          <span className="badge">
            <TypeIcon type={item.type} />
            {getTypeShortLabel(item)}
          </span>
          {hasUpdate && <span className="badge badge--warning">可更新 v{item.version}</span>}
          {installed && !hasUpdate && (
            <span className="badge badge--success">
              <Check size={11} />
              已拥有
            </span>
          )}
        </div>

        {busy ? (
          <div className="card__progress" onClick={(e) => e.stopPropagation()}>
            <div className="card__progress-row">
              <span>
                {getDownloadStatusLabel(status)} {pct}%
              </span>
              <span style={{ display: 'inline-flex', alignItems: 'center', gap: 8 }}>
                {speed > 0 && <span style={{ opacity: 0.75 }}>{formatSpeed(speed)}</span>}
                <button type="button" aria-label="取消下载" onClick={() => void app.cancelDownload(item.id)}>
                  <X size={11} />
                </button>
              </span>
            </div>
            <Progress value={pct} />
          </div>
        ) : (
          <div className="card__actions" onClick={(e) => e.stopPropagation()}>
            {retry ? (
              <Button webgl={false} size="sm" variant="primary" icon={<RotateCcw size={13} />} block onClick={() => void app.retryDownload(item.id)}>
                继续下载
              </Button>
            ) : hasUpdate ? (
              <Button webgl={false} size="sm" variant="primary" icon={<RefreshCw size={13} />} block onClick={() => void app.downloadWallpaper(item, app.targetMonitorId)}>
                更新
              </Button>
            ) : installed ? (
              <Button webgl={false} size="sm" variant="primary" icon={<Play size={13} fill="currentColor" />} block onClick={() => void app.applyWallpaper(installed.id)}>
                设为壁纸
              </Button>
            ) : (
              <>
                <Button webgl={false} size="sm" variant="primary" icon={<Play size={13} fill="currentColor" />} block onClick={() => void app.downloadWallpaper(item, app.targetMonitorId)}>
                  下载并应用
                </Button>
                <Button webgl={false} size="sm" variant="glass" icon={<Download size={14} />} aria-label="仅下载" title="仅下载" onClick={() => void app.downloadWallpaper(item)} />
              </>
            )}
          </div>
        )}
      </div>
      <div className="card__body">
        <div className="card__title" title={item.title}>
          {item.title}
        </div>
        <div className="card__meta">
          <span>{getCategoryLabel(item.category)}</span>
          <span>
            <HardDrive size={11} />
            {item.fileSize > 0 ? formatBytes(item.fileSize) : '大小未知'}
          </span>
          <span>
            <Flame size={11} />
            {formatDownloads(item.downloads)}
          </span>
        </div>
      </div>
    </motion.article>
  );
};

/* ======================================================================= Library card */

export const LibraryCard: React.FC<{
  item: WallpaperItem;
  selected?: boolean;
  onSelect?: () => void;
}> = ({ item, selected, onSelect }) => {
  const app = useApp();
  const [menuOpen, setMenuOpen] = useState(false);
  const moreRef = useRef<HTMLButtonElement | null>(null);
  const closeMenu = useCallback(() => setMenuOpen(false), []);
  const activeOn = app.monitors.filter((m) => m.activeWallpaperId === item.id);
  const isActive = activeOn.length > 0;

  return (
    <motion.article
      variants={gridItem}
      className={`card ${isActive ? 'is-active' : ''} ${selected ? 'is-selected' : ''}`}
      role={onSelect ? 'checkbox' : undefined}
      tabIndex={onSelect ? 0 : undefined}
      aria-checked={onSelect ? Boolean(selected) : undefined}
      aria-label={onSelect ? item.title : undefined}
      onKeyDown={e => {
        if (onSelect && (e.key === ' ' || e.key === 'Enter')) {
          e.preventDefault();
          onSelect();
        }
      }}
      whileHover={{ y: -4 }}
      transition={spring.layout}
      onClick={onSelect ?? (() => app.setLibraryDetail(item))}
      onDoubleClick={onSelect ? undefined : () => void app.applyWallpaper(item.id)}
      onContextMenu={(e) => {
        e.preventDefault();
        if (onSelect) return;
        setMenuOpen(true);
      }}
    >
      <div className="card__media">
        <Thumb src={app.thumbUrl(item.thumbnailUrl)} id={item.id} title={item.title} sub={app.typeSub(item)} />
        <div className="card__shade" />
        <div className="card__badges">
          <span className="badge">
            <TypeIcon type={item.type} />
            {getTypeShortLabel(item)}
          </span>
          {item.source === 'local' && <span className="badge">本地</span>}
          {onSelect ? (
            <span className="card__check">{selected && <Check size={16} strokeWidth={3} />}</span>
          ) : <motion.button
            type="button"
            className={`card__fav ${item.favorite ? 'is-on' : ''}`}
            whileTap={{ scale: 0.7 }}
            transition={spring.jelly}
            onClick={(e) => {
              e.stopPropagation();
              void app.toggleFavorite(item.id);
            }}
            aria-label={item.favorite ? '取消收藏' : '收藏'}
          >
            <Heart size={14} fill={item.favorite ? 'currentColor' : 'none'} />
          </motion.button>}
        </div>
        {isActive && (
          <span className="badge badge--accent card__now">
            <Radio size={11} />
            {activeOn.length > 1 ? `${activeOn.length} 屏应用中` : '应用中'}
          </span>
        )}
        {!onSelect && <div className={`card__actions ${menuOpen ? 'is-pinned' : ''}`} onClick={(e) => e.stopPropagation()} onDoubleClick={e => e.stopPropagation()}>
          <Button webgl={false} size="sm" variant="primary" icon={<Play size={13} fill="currentColor" />} block onClick={() => void app.applyWallpaper(item.id)}>
            {app.monitors.length > 1 ? `应用到${app.monitorLabel(app.targetMonitorId)}` : '设为壁纸'}
          </Button>
          <Button size="sm" variant="glass" icon={<Trash2 size={14} />} aria-label="移除壁纸" title="移除壁纸" onClick={() => app.setRemovalItems([item])} />
          <Button webgl={false} ref={moreRef} size="sm" variant="glass" icon={<MoreHorizontal size={15} />} aria-label="更多" onClick={() => setMenuOpen((o) => !o)} />
        </div>}
      </div>
      <div className="card__body">
        <div className="card__title" title={item.title}>
          {item.title}
        </div>
        <div className="card__meta">
          <span>{getCategoryLabel(item.category)}</span>
          <span>{item.resolution}</span>
          {item.fileSize > 0 && <span>{formatBytes(item.fileSize)}</span>}
        </div>
      </div>

      <Popover open={menuOpen} onClose={closeMenu} anchor={moreRef} width={230}>
        <div onClick={(e) => e.stopPropagation()}>
          {app.monitors.length > 1 && (
            <>
              <MenuLabel>应用到</MenuLabel>
              {app.monitors.map((m) => (
                <MenuItem
                  key={m.id}
                  icon={<Monitor size={14} />}
                  checked={m.activeWallpaperId === item.id}
                  onClick={() => {
                    void app.applyWallpaper(item.id, m.id);
                    closeMenu();
                  }}
                >
                  {app.monitorLabel(m.id)}
                </MenuItem>
              ))}
              <MenuItem
                icon={<Layers size={14} />}
                onClick={() => {
                  void app.applyWallpaper(item.id, 'all');
                  closeMenu();
                }}
              >
                全部屏幕
              </MenuItem>
              <MenuSep />
            </>
          )}
          <MenuItem
            icon={<ListPlus size={14} />}
            onClick={() => {
              void app.addToPlaylist(item.id, app.targetMonitorId === 'all' ? 'all' : app.targetMonitorId);
              closeMenu();
            }}
          >
            加入轮播
          </MenuItem>
          <MenuItem
            icon={<Heart size={14} />}
            onClick={() => {
              void app.toggleFavorite(item.id);
              closeMenu();
            }}
          >
            {item.favorite ? '取消收藏' : '收藏'}
          </MenuItem>
          <MenuItem
            icon={<Info size={14} />}
            onClick={() => {
              app.setLibraryDetail(item);
              closeMenu();
            }}
          >
            查看详情
          </MenuItem>
          <MenuSep />
          <MenuItem
            icon={<Trash2 size={14} />}
            danger
            onClick={() => {
              closeMenu();
              app.setRemovalItems([item]);
            }}
          >
            移除壁纸
          </MenuItem>
        </div>
      </Popover>

    </motion.article>
  );
};
