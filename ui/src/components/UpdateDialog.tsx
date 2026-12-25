import { useEffect, useRef, useState } from 'react';
import { Download, X } from 'lucide-react';
import { bridge } from '../bridge';
import { useApp } from '../lib/AppContext';
import { formatBytes } from '../utils/format';
import { Button } from './ui';
import '../styles/update.css';

type Progress = {
  phase: 'idle' | 'downloading' | 'verifying' | 'ready' | 'installing' | 'cancelling' | 'cancelled' | 'error';
  message?: string;
  received: number;
};
export function UpdateDialog() {
  const { appInfo, updates, removalItems, storeDetail, libraryDetail, importOpen, guideOpen } = useApp();
  const { release, dismiss } = updates;
  const dialog = useRef<HTMLDialogElement>(null);
  const [error, setError] = useState('');
  const [progress, setProgress] = useState<Progress>({ phase: 'idle', received: 0 });
  const cancelling = useRef(false);
  const [opening, setOpening] = useState(false);
  const visible = !!release && !guideOpen && !removalItems.length && !storeDetail && !libraryDetail && !importOpen;

  useEffect(() => {
    if (!visible) return;
    const el = dialog.current!;
    setError('');
    el.showModal();
    el.querySelector<HTMLButtonElement>('.update-later')?.focus();
    return () => el.close();
  }, [visible]);

  if (!visible || !release) return null;
  async function cancel() {
    cancelling.current = true;
    setProgress(p => ({...p, phase: 'cancelling'}));
    try { await bridge.invoke('cancelAppUpdate'); } catch { /* polling reports the final state */ }
  }
  async function download() {
    if (!release || opening) return;
    cancelling.current = false;
    setError('');
    setOpening(true);
    setProgress({phase: 'downloading', received: 0});
    try {
      let status = await bridge.invoke<Progress>('startAppUpdate', { ...release });
      for (;;) {
        setProgress(status);
        if (status.phase === 'error') throw new Error(status.message || '下载失败，请重试。');
        if (status.phase === 'cancelled' || status.phase === 'idle') return;
        if (status.phase === 'ready') {
          if (cancelling.current) { await bridge.invoke('cancelAppUpdate'); return; }
          setProgress({...status, phase: 'installing'});
          await bridge.invoke('installAppUpdate');
          return;
        }
        await new Promise(resolve => window.setTimeout(resolve, 250));
        status = await bridge.invoke<Progress>('getAppUpdateStatus');
      }
    } catch (e) {
      await bridge.invoke('cancelAppUpdate').catch(() => {});
      setError(e instanceof Error ? e.message : '未能完成更新，请重试。');
    } finally {
      setOpening(false);
    }
  }

  return (
    <dialog className="update" ref={dialog} aria-labelledby="update-heading"
      onCancel={e => { e.preventDefault(); if (!opening) dismiss(); }} onKeyDown={e => e.stopPropagation()}>
      <header>
        <img src="./icon-512.png" width="46" height="46" alt="" />
        <div>
          <h2 id="update-heading">发现新版本 {release.version}</h2>
          <p>当前版本 {appInfo.version} · Windows x64 · {formatBytes(release.size)}</p>
        </div>
        <button className="tb-btn" aria-label="关闭" disabled={opening} onClick={() => dismiss()}><X size={16} /></button>
      </header>
      {release.notes.length > 0 && <ul>{release.notes.map((note, i) => <li key={i}>{note}</li>)}</ul>}
      <p>将直接在应用内下载并验证更新，安装时会自动退出并重启。壁纸库和设置将保留。</p>
      {opening && <section className="update-progress" role="status">
        <span>{progress.phase === 'installing' ? '正在启动安装程序…' : progress.phase === 'verifying' ?
          '正在校验安装包…' : progress.phase === 'cancelling' || cancelling.current ? '正在取消…' :
          '正在下载更新 · ' + formatBytes(progress.received) + ' / ' + formatBytes(release.size)}</span>
        <progress max={release.size} value={progress.received} aria-label="下载更新进度" />
      </section>}
      <details><summary>查看 SHA-256 校验值</summary><code>{release.sha256}</code></details>
      {error && <p role="alert">{error}</p>}
      <footer>
        <Button variant="ghost" disabled={opening} onClick={() => dismiss(true)}>跳过此版本</Button>
        {opening ? <Button disabled={cancelling.current || progress.phase === 'installing'}
          onClick={() => void cancel()}>取消下载</Button> : <>
          <Button className="update-later" onClick={() => dismiss()}>明天提醒我</Button>
          <Button variant="primary" icon={<Download size={15} />} onClick={() => void download()}>
            {error ? '重试更新' : '一键更新'}</Button>
        </>}
      </footer>
    </dialog>
  );
}
