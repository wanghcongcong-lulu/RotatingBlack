import React, { useEffect, useRef, useState } from 'react';
import { AlertTriangle, FolderMinus, Trash2, X } from 'lucide-react';
import { useApp } from '../lib/AppContext';
import type { RemovalResult, WallpaperItem } from '../types';
import { Button, Thumb } from './ui';

const isVideoReference = (w: WallpaperItem) => w.source === 'local' && w.type === 'video';

export const RemovalDialog: React.FC = () => {
  const { removalItems } = useApp();
  return removalItems.length > 0 ? <RemovalPrompt items={removalItems} /> : null;
};

const RemovalPrompt: React.FC<{ items: WallpaperItem[] }> = ({ items }) => {
  const app = useApp();
  const ref = useRef<HTMLDialogElement>(null);
  const [deleteFiles, setDeleteFiles] = useState(false);
  const [permanent, setPermanent] = useState(false);
  const [originals, setOriginals] = useState(new Set<string>());
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [report, setReport] = useState<RemovalResult | null>(null);
  const close = () => { if (!busy) app.setRemovalItems([]); };
  const ids = new Set(items.map(w => w.id));
  const screens = app.monitors.filter(m => m.activeWallpaperId && ids.has(m.activeWallpaperId));
  const plans = Object.values(app.playlists).filter(p => p.wallpaperIds.some(id => ids.has(id)));
  const originalCount = items.filter(isVideoReference).length;
  const fileCount = items.length - originalCount + originals.size;

  useEffect(() => {
    const dialog = ref.current!;
    dialog.showModal();
    return () => dialog.close();
  }, []);
  useEffect(() => {
    ref.current?.querySelector<HTMLButtonElement>('.removal__safe')?.focus();
  }, [permanent, report]);

  const submit = async () => {
    if (busy || (permanent && !fileCount)) return;
    setBusy(true);
    setError('');
    try {
      const res = await app.removeWallpapers({
        wallpaperIds: [...ids], deleteFiles: permanent,
        originalVideos: permanent ? items.filter(w => isVideoReference(w) && originals.has(w.id))
          .map(w => ({ id: w.id, path: w.localPath! })) : [],
      });
      if (res.failures.length || res.warnings.length) {
        setReport(res);
      } else {
        app.pushToast('success', `已移出 ${res.removedIds.length} 张壁纸${permanent ? '，已清理所选文件' : '，本地文件已保留'}`);
        app.setRemovalItems([]);
      }
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  };

  return (
    <dialog ref={ref} className="removal" aria-labelledby="removal-heading"
      onCancel={e => { e.preventDefault(); e.stopPropagation(); close(); }}
      onKeyDown={e => e.stopPropagation()}>
      <header>
        <span className="removal__icon">{permanent || report ? <AlertTriangle size={20} /> : <FolderMinus size={20} />}</span>
        <h2 id="removal-heading">{report ? '移除结果' : permanent ? '确认永久删除本地文件？' : `移出 ${items.length} 张壁纸？`}</h2>
        <button type="button" aria-label="关闭" className="tb-btn" onClick={close} disabled={busy}><X size={16} /></button>
      </header>
      {report ? <>
        <p role="status">已移出 {report.removedIds.length} 张，{report.failures.length} 张未移出。</p>
        <ul className="removal__summary">{[...report.failures, ...report.warnings].map(({ id, reason }, i) =>
          <li key={i}><strong>{items.find(w => w.id === id)?.title ?? id}</strong><p>{reason}</p></li>)}</ul>
        <footer><Button className="removal__safe" variant="primary" onClick={close}>知道了</Button></footer>
      </> : <>
        {!permanent ? (
          <p>同时清除对应的收藏和使用记录{plans.length ? `，并从 ${plans.length} 个轮播计划中移出` : ''}。
            {screens.length > 0 && `将停止 ${screens.map(m => app.monitorLabel(m.id)).join('、')} 上的壁纸。`}
            仅移出会保留本地文件。</p>
        ) : (
          <p>所选文件将直接从磁盘删除，不经过回收站，无法撤销。
            {items.length > originalCount && '导入图片和网页只删除库内副本，创作工程也会删除。'}
            {originalCount > 0 && '导入视频引用原文件，未勾选的视频只移出壁纸库。'}</p>
        )}
        <ul className="removal__summary">{items.map(w => {
          const video = isVideoReference(w);
          return <li key={w.id}>
            <div className="removal__item">
              <div className="removal__thumb"><Thumb src={app.thumbUrl(w.thumbnailUrl)} id={w.id} title={w.title} /></div>
              <div>
                <strong>{w.title}</strong>
                <p>{video ? '原视频文件' : w.studio ? '本地创作工程' : w.source === 'local' ? '库内副本' : '商店下载'}
                  {w.favorite ? ' · 已收藏' : ''}{screens.some(m => m.activeWallpaperId === w.id) ? ' · 应用中' : ''}</p>
              </div>
            </div>
            {permanent && w.localPath && <div className="removal__path">{w.localPath}</div>}
            {permanent && video && <label>
              <input type="checkbox" checked={originals.has(w.id)} disabled={busy || !w.localPath}
                onChange={e => {
                  const next = new Set(originals);
                  if (e.target.checked) next.add(w.id);
                  else next.delete(w.id);
                  setOriginals(next);
                }} />我确认永久删除此原视频文件
            </label>}
          </li>;
        })}</ul>
        {!permanent && <label>
          <input type="checkbox" disabled={busy} checked={deleteFiles}
            onChange={event => setDeleteFiles(event.target.checked)} />同时彻底删除壁纸文件
        </label>}
        {error && <p className="is-error" role="alert">{error}</p>}
        <footer>
          <Button className="removal__safe" variant="ghost" disabled={busy}
            onClick={permanent ? () => { setPermanent(false); setOriginals(new Set()); setError(''); } : close}>
            {permanent ? '返回' : '取消'}
          </Button>
          {!permanent && !deleteFiles && <Button variant="primary" loading={busy} onClick={() => void submit()}>仅移出壁纸库</Button>}
          {deleteFiles && <Button variant="danger" icon={<Trash2 size={14} />} disabled={busy || (permanent && !fileCount)}
            loading={permanent && busy} onClick={permanent ? () => void submit() : () => setPermanent(true)}>
            {permanent ? '确认永久删除' : '下一步'}
          </Button>}
        </footer>
      </>}
    </dialog>
  );
};
