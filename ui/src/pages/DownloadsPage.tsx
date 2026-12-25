import React, { useMemo, useState } from 'react';
import { ArrowDownToLine, CheckCircle2, CircleAlert, Compass, Download, FolderOpen, Play, RotateCcw, SearchX, X } from 'lucide-react';
import { BUSY_STATUSES, useApp } from '../lib/AppContext';
import { Button, ChipGroup, Empty, Progress, Thumb } from '../components/ui';
import { TypeIcon } from '../components/Cards';
import { formatBytes, formatEta, formatSpeed, getDownloadStatusLabel, getErrorCodeHint } from '../utils/format';
import type { DownloadTask } from '../types';

type Group = 'all' | 'active' | 'completed' | 'interrupted';
const groupOf = (task: DownloadTask): Group =>
  BUSY_STATUSES.has(task.status) ? 'active' : task.status === 'completed' ? 'completed' : 'interrupted';

export const DownloadsPage: React.FC = () => {
  const app = useApp();
  const [group, setGroup] = useState<Group>('all');
  const tasks = useMemo(() => {
    const list = app.downloadTasks.map(task => {
      const progress = app.downloads[task.wallpaperId];
      if (!progress) return task;
      return { ...task, ...progress, wallpaperId: task.wallpaperId, status: progress.status ?? task.status };
    });
    // Native download jobs live for one session. Installed store items survive a restart.
    for (const w of app.library) {
      if (w.source !== 'store' || app.taskMap.has(w.storeId || w.id)) continue;
      list.push({
        wallpaperId: w.storeId || w.id, title: w.title, type: w.type, status: 'completed',
        percent: 100, receivedBytes: w.fileSize, totalBytes: w.fileSize,
        speedBytesPerSec: 0, etaSeconds: 0, updatedAt: w.createdAt,
      });
    }
    return list.sort((a, b) => Number(groupOf(b) === 'active') - Number(groupOf(a) === 'active')
      || (b.updatedAt || '').localeCompare(a.updatedAt || ''));
  }, [app.downloadTasks, app.downloads, app.library, app.taskMap]);

  const query = app.search.trim().toLowerCase();
  const results = tasks.filter(t => (group === 'all' || groupOf(t) === group)
    && (t.title || t.wallpaperId).toLowerCase().includes(query));
  const count = (key: Group) => tasks.filter(t => groupOf(t) === key).length;
  const speed = tasks.reduce((sum, t) => sum + (groupOf(t) === 'active' ? t.speedBytesPerSec || 0 : 0), 0);
  return <>
    <div className="page-head">
      <div>
        <h1>下载管理</h1>
        <p>{count('active') ? `${count('active')} 个任务进行中${speed ? ' · ' + formatSpeed(speed) : ''}`
          : '查看当前下载任务和已入库的商店壁纸'}</p>
      </div>
      <div className="page-head__actions">
        <Button icon={<FolderOpen size={15} />} onClick={() => void app.openDataFolder()}>数据目录</Button>
        <Button variant="primary" icon={<Compass size={15} />} onClick={() => app.navigate('discover')}>去发现</Button>
      </div>
    </div>
    <div className="toolbar toolbar--frameless">
      <ChipGroup<Group> value={group} onChange={setGroup} items={[
        { value: 'all', label: '全部', count: tasks.length },
        { value: 'active', label: '进行中', icon: <Download size={14} />, count: count('active') },
        { value: 'completed', label: '已完成', icon: <CheckCircle2 size={14} />, count: count('completed') },
        { value: 'interrupted', label: '失败与取消', icon: <CircleAlert size={14} />, count: count('interrupted') },
      ]} />
    </div>
    {!results.length ? <Empty icon={tasks.length ? <SearchX size={28} /> : <ArrowDownToLine size={28} />}
      title={tasks.length ? '没有匹配的任务' : '还没有下载任务'}
      desc={tasks.length ? '换个关键词或查看全部下载。' : '从「发现」下载壁纸，就能在这里查看进度。'}>
      {tasks.length > 0 && <Button onClick={() => { setGroup('all'); app.setSearch(''); }}>查看全部</Button>}
    </Empty> : <div className="transfer-list">
      {results.map(t => {
        const installed = app.libraryMap.get(t.wallpaperId);
        const busy = groupOf(t) === 'active';
        const retry = groupOf(t) === 'interrupted';
        const status = getDownloadStatusLabel(t.status);
        const size = t.totalBytes > 0 ? formatBytes(t.totalBytes) : '大小未知';
        return <article className="transfer" key={t.wallpaperId}>
          <div className="transfer__cover">
            {installed ? <Thumb src={app.thumbUrl(installed.thumbnailUrl)} title={installed.title} id={installed.id} />
              : <TypeIcon type={t.type} size={22} />}
          </div>
          <div className="transfer__info">
            <h3 title={t.title}>{t.title || t.wallpaperId}</h3>
            <p className={t.status === 'failed' ? 'is-error' : ''}>
              {busy ? `${status} · ${Math.round(t.percent)}% · ${formatBytes(t.receivedBytes)} / ${size}`
                + (t.speedBytesPerSec > 0 ? ` · ${formatSpeed(t.speedBytesPerSec)} · 剩余 ${formatEta(t.etaSeconds)}` : '')
                : t.status === 'failed' ? getErrorCodeHint(t.errorCode) || t.errorMessage || status
                : `${status} · ${size}`}
            </p>
            {busy && <Progress value={t.percent} />}
          </div>
          <div className="transfer__actions">
            {busy ? <Button size="sm" icon={<X size={14} />} onClick={() => void app.cancelDownload(t.wallpaperId)}>取消下载</Button>
              : retry ? <Button size="sm" icon={<RotateCcw size={14} />} onClick={() => void app.retryDownload(t.wallpaperId)}>
                {t.status === 'cancelled' ? '继续下载' : '重试'}</Button>
              : installed && <>
                <Button size="sm" variant="ghost" onClick={() => app.setLibraryDetail(installed)}>详情</Button>
                <Button size="sm" icon={<Play size={13} />} onClick={() => void app.applyWallpaper(installed.id)}>设为壁纸</Button>
              </>}
          </div>
        </article>;
      })}
    </div>}
  </>;
};
