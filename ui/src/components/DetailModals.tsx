import React, { useEffect, useState } from 'react';
import { motion } from 'motion/react';
import {
  Download,
  Play,
  Check,
  RefreshCw,
  RotateCcw,
  ShieldCheck,
  Copy,
  User,
  HardDrive,
  Flame,
  Monitor,
  Layers,
  Eye,
  EyeOff,
  AlertTriangle,
  Heart,
  ListPlus,
  Trash2,
  Calendar,
  Maximize,
  Tag,
  Square,
} from 'lucide-react';
import { spring } from '../lib/motion';
import { BUSY_STATUSES, useApp } from '../lib/AppContext';
import { usePreviewVideo } from '../lib/usePreviewVideo';
import { useStoreMedia } from '../lib/useStoreMedia';
import { official } from '../lib/storeRoutes';
import { Button, Modal, Progress, Segmented, Thumb } from './ui';
import { TypeIcon } from './Cards';
import type { StoreWallpaperItem, WallpaperItem } from '../types';
import {
  formatBytes,
  formatDownloads,
  formatEta,
  formatSpeed,
  getCategoryLabel,
  getDownloadStatusLabel,
  getErrorCodeHint,
  getTypeLabel,
} from '../utils/format';

const fadeUp = (i: number) => ({
  initial: { opacity: 0, y: 12 },
  animate: { opacity: 1, y: 0, transition: { ...spring.soft, delay: 0.06 + i * 0.04 } },
});

const MonitorTarget: React.FC = () => {
  const { monitors, targetMonitorId, setTargetMonitorId, monitorLabel } = useApp();
  if (monitors.length <= 1) return null;
  const items = [
    ...monitors.map((m) => ({ value: m.id, label: monitorLabel(m.id), icon: <Monitor size={13} /> })),
    { value: 'all', label: '全部', icon: <Layers size={13} /> },
  ];
  return (
    <div className="detail__target">
      <span className="detail__target-label">应用到</span>
      <Segmented size="sm" items={items} value={targetMonitorId} onChange={setTargetMonitorId} label="目标显示器" />
    </div>
  );
};

/* ======================================================================= Store detail */

export const StoreDetailModal: React.FC<{ baseUrl: string; isPublic: boolean }> = ({ baseUrl, isPublic }) => {
  const app = useApp();
  const item = app.storeDetail;
  const [full, setFull] = useState<StoreWallpaperItem | null>(null);
  const [live, setLive] = useState(true);
  const [failed, setFailed] = useState(false);

  useEffect(() => {
    setFull(item);
    setFailed(false);
    // The official list already carries the full, validated media paths and digest.
    // Avoid a second request that could replace them with a different revision.
    if (!item || isPublic || official(baseUrl)) return;
    let alive = true;
    fetch(`${baseUrl}/api/wallpapers/${encodeURIComponent(item.id)}`)
      .then((r) => (r.ok ? r.json() : null))
      .then((d: StoreWallpaperItem | null) => alive && d?.id === item.id && setFull({ ...item, ...d }))
      .catch(() => {});
    return () => {
      alive = false;
    };
  }, [item, baseUrl, isPublic]);

  const it = official(baseUrl) ? item : (full?.id===item?.id ? full : item);
  const close = () => app.setStoreDetail(null);

  return (
    <Modal open={Boolean(item)} onClose={close} width={980} label={it?.title}>
      {it && <StoreDetailBody it={it} baseUrl={baseUrl} live={live} setLive={setLive} failed={failed} setFailed={setFailed} />}
    </Modal>
  );
};

const StoreDetailBody: React.FC<{
  it: StoreWallpaperItem;
  baseUrl: string;
  live: boolean;
  setLive: (v: boolean) => void;
  failed: boolean;
  setFailed: (v: boolean) => void;
}> = ({ it, baseUrl, live, setLive, failed, setFailed }) => {
  const app = useApp();
  const installed = app.libraryMap.get(it.id);
  const progress = app.downloads[it.id];
  const task = app.taskMap.get(it.id);
  const status = progress?.status ?? progress?.stage ?? task?.status;
  const busy = status ? BUSY_STATUSES.has(status) : false;
  const failedTask = !busy && (task?.status === 'failed' || task?.status === 'cancelled');
  const hasUpdate = Boolean(installed) && (it.version ?? 1) > (installed?.version ?? 1);
  const pct = progress?.percent ?? task?.percent ?? 0;

  const { cover, preview, retryOnline } = useStoreMedia(it, baseUrl, installed);
  const previewError = retryOnline ?? (() => setFailed(true));
  const downloading = app.downloadStats.active > 0;
  const showLive = Boolean(preview) && live && !failed && !downloading;
  const previewRef = usePreviewVideo();

  const copySha = async () => {
    if (!it.sha256) return;
    try {
      await navigator.clipboard.writeText(it.sha256);
      app.pushToast('success', '已复制 SHA-256');
    } catch {
      app.pushToast('error', '复制失败');
    }
  };

  return (
    <div className="detail">
      <div className="detail__media">
        <Thumb {...cover} priority id={it.id} title={it.title} sub={it.resolution} />
        {showLive && it.type === 'video' && (
          <motion.video ref={previewRef} key={preview} src={preview} autoPlay muted loop playsInline initial={{ opacity: 0 }} animate={{ opacity: 1 }} transition={{ duration: 0.6 }} onError={previewError} />
        )}
        {showLive && it.type === 'web' && <iframe key={preview} src={preview} title={it.title} sandbox="allow-scripts allow-same-origin" onError={() => setFailed(true)} />}
        {showLive && it.type === 'image' && <img src={preview} alt={it.title} onError={previewError} />}
        {preview && (
          <div className="detail__media-bar">
            <span className="badge">
              <TypeIcon type={it.type} />
              {getTypeLabel(it)}
            </span>
            <button type="button" className="badge" disabled={downloading} onClick={() => setLive(!live)}>
              {live || downloading ? <EyeOff size={11} /> : <Eye size={11} />}
              {downloading ? '下载中，预览已暂停' : live ? '关闭实时预览' : '实时预览'}
            </button>
          </div>
        )}
      </div>

      <div className="detail__info">
        <motion.div {...fadeUp(0)}>
          <div className="detail__cat">{getCategoryLabel(it.category)}</div>
          <h2 className="detail__title">{it.title}</h2>
        </motion.div>
        <motion.p className="detail__desc" {...fadeUp(1)}>
          {it.description}
        </motion.p>
        {it.tags?.length > 0 && (
          <motion.div className="detail__tags" {...fadeUp(2)}>
            {it.tags.map((t) => (
              <span key={t} className="tag">
                #{t}
              </span>
            ))}
          </motion.div>
        )}
        <motion.div className="specs" {...fadeUp(3)}>
          <Spec icon={<Maximize size={11} />} label="分辨率" value={`${it.resolution}${it.fps ? ` · ${it.fps}fps` : ''}`} />
          <Spec icon={<HardDrive size={11} />} label="大小" value={it.fileSize > 0 ? formatBytes(it.fileSize) : '未知'} />
          <Spec icon={<User size={11} />} label="作者" value={it.author} />
          <Spec icon={<Flame size={11} />} label="下载量" value={`${formatDownloads(it.downloads)} 次`} />
        </motion.div>
        {it.sha256 && (
          <motion.button type="button" className="spec" style={{ textAlign: 'left' }} onClick={copySha} {...fadeUp(4)}>
            <div className="spec__label">
              <ShieldCheck size={11} /> SHA-256 完整性校验 · v{it.version ?? 1}
              <Copy size={11} style={{ marginLeft: 'auto' }} />
            </div>
            <div className="spec__value mono" style={{ fontSize: 11 }}>
              {it.sha256}
            </div>
          </motion.button>
        )}

        <motion.div {...fadeUp(5)}>
          <MonitorTarget />
        </motion.div>

        {busy && (
          <div className="detail__progress">
            <div className="detail__progress-row">
              <strong>
                {getDownloadStatusLabel(status)} · {pct}%
              </strong>
              <span>
                {formatBytes(progress?.receivedBytes ?? task?.receivedBytes)} / {formatBytes(progress?.totalBytes ?? task?.totalBytes ?? it.fileSize)} · {formatSpeed(progress?.speedBytesPerSec ?? task?.speedBytesPerSec)} · {formatEta(progress?.etaSeconds ?? task?.etaSeconds)}
              </span>
            </div>
            <Progress value={pct} />
          </div>
        )}
        {failedTask && task?.status === 'failed' && (
          <div className="detail__error">
            <AlertTriangle size={15} style={{ flex: 'none' }} />
            <span>{getErrorCodeHint(task.errorCode) || task.errorMessage || '下载失败'}</span>
          </div>
        )}

        <motion.div className="detail__actions" {...fadeUp(6)}>
          {busy ? (
            <Button variant="glass" size="lg" block onClick={() => void app.cancelDownload(it.id)}>
              取消下载
            </Button>
          ) : failedTask ? (
            <Button variant="primary" size="lg" block icon={<RotateCcw size={16} />} onClick={() => void app.retryDownload(it.id)}>
              断点续传
            </Button>
          ) : hasUpdate ? (
            <>
              <Button variant="primary" size="lg" block icon={<RefreshCw size={16} />} onClick={() => void app.downloadWallpaper(it, app.targetMonitorId)}>
                更新到 v{it.version}
              </Button>
              <Button variant="glass" size="lg" icon={<Play size={16} />} aria-label="应用当前版本" onClick={() => void app.applyWallpaper(installed!.id)} />
            </>
          ) : installed ? (
            <Button
              variant="primary"
              size="lg"
              block
              icon={<Check size={16} />}
              onClick={() => {
                void app.applyWallpaper(installed.id);
                app.setStoreDetail(null);
              }}
            >
              设为壁纸
            </Button>
          ) : (
            <>
              <Button variant="primary" size="lg" block icon={<Play size={16} fill="currentColor" />} onClick={() => void app.downloadWallpaper(it, app.targetMonitorId)}>
                下载并应用
              </Button>
              <Button variant="glass" size="lg" icon={<Download size={17} />} aria-label="仅下载" title="仅下载" onClick={() => void app.downloadWallpaper(it)} />
            </>
          )}
        </motion.div>
      </div>
    </div>
  );
};

const Spec: React.FC<{ icon: React.ReactNode; label: string; value: React.ReactNode }> = ({ icon, label, value }) => (
  <div className="spec">
    <div className="spec__label">
      {icon}
      {label}
    </div>
    <div className="spec__value" title={typeof value === 'string' ? value : undefined}>
      {value}
    </div>
  </div>
);

/* ======================================================================= Library detail */

export const LibraryDetailModal: React.FC = () => {
  const app = useApp();
  const detail = app.libraryDetail;
  // keep in sync with latest library data (favorite toggles etc.)
  const item: WallpaperItem | null = detail ? app.library.find((w) => w.id === detail.id) ?? null : null;
  const close = () => app.setLibraryDetail(null);

  useEffect(() => {
    if (detail && !item) app.setLibraryDetail(null);
  }, [detail, item, app]);

  const activeOn = item ? app.monitors.filter((m) => m.activeWallpaperId === item.id) : [];

  return (
    <>
      <Modal open={Boolean(item)} onClose={close} width={920} label={item?.title}>
        {item && (
          <div className="detail">
            <div className="detail__media">
              <Thumb src={app.thumbUrl(item.thumbnailUrl)} id={item.id} title={item.title} sub={app.typeSub(item)} />
              <div className="detail__media-bar">
                <span className="badge">
                  <TypeIcon type={item.type} />
                  {getTypeLabel(item)}
                </span>
                {activeOn.length > 0 && <span className="badge badge--accent">正在 {activeOn.map((m) => app.monitorLabel(m.id)).join('、')} 播放</span>}
              </div>
            </div>
            <div className="detail__info">
              <motion.div {...fadeUp(0)}>
                <div className="detail__cat">
                  {getCategoryLabel(item.category)} · {item.source === 'local' ? '本地导入' : '商店下载'}
                </div>
                <h2 className="detail__title">{item.title}</h2>
              </motion.div>
              {item.description && (
                <motion.p className="detail__desc" {...fadeUp(1)}>
                  {item.description}
                </motion.p>
              )}
              {item.tags?.length > 0 && (
                <motion.div className="detail__tags" {...fadeUp(2)}>
                  {item.tags.map((t) => (
                    <span key={t} className="tag">
                      #{t}
                    </span>
                  ))}
                </motion.div>
              )}
              <motion.div className="specs" {...fadeUp(3)}>
                <Spec icon={<Maximize size={11} />} label="分辨率" value={item.resolution || '自适应'} />
                <Spec icon={<HardDrive size={11} />} label="大小" value={formatBytes(item.fileSize)} />
                <Spec icon={<User size={11} />} label="作者" value={item.author || '未知'} />
                <Spec icon={<Calendar size={11} />} label="添加时间" value={item.createdAt ? new Date(item.createdAt).toLocaleDateString() : '—'} />
              </motion.div>
              {item.localPath && (
                <motion.div className="spec" {...fadeUp(4)}>
                  <div className="spec__label">
                    <Tag size={11} /> 本地路径
                  </div>
                  <div className="spec__value mono" style={{ fontSize: 11, whiteSpace: 'normal', wordBreak: 'break-all' }}>
                    {item.localPath}
                  </div>
                </motion.div>
              )}
              <motion.div {...fadeUp(5)}>
                <MonitorTarget />
              </motion.div>
              <motion.div className="detail__actions" {...fadeUp(6)} style={{ flexWrap: 'wrap' }}>
                <Button
                  variant="primary"
                  size="lg"
                  block
                  icon={<Play size={16} fill="currentColor" />}
                  onClick={() => {
                    void app.applyWallpaper(item.id);
                    close();
                  }}
                  style={{ flex: '1 1 100%' }}
                >
                  设为壁纸
                </Button>
                <Button variant="glass" icon={<Heart size={15} fill={item.favorite ? 'var(--like)' : 'none'} color={item.favorite ? 'var(--like)' : undefined} />} onClick={() => void app.toggleFavorite(item.id)} style={{ flex: 1 }}>
                  {item.favorite ? '已收藏' : '收藏'}
                </Button>
                <Button variant="glass" icon={<ListPlus size={15} />} onClick={() => void app.addToPlaylist(item.id, app.targetMonitorId)} style={{ flex: 1 }}>
                  轮播
                </Button>
                {activeOn.length > 0 && (
                  <Button variant="glass" icon={<Square size={14} />} aria-label="停止" title="停止播放" onClick={() => activeOn.forEach((m) => void app.stopWallpaper(m.id))} />
                )}
                <Button variant="glass" icon={<Trash2 size={15} color="var(--danger)" />} aria-label="移除壁纸" title="移除壁纸" onClick={() => app.setRemovalItems([item])} />
              </motion.div>
            </div>
          </div>
        )}
      </Modal>
    </>
  );
};
