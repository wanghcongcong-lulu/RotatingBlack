import { useEffect, useRef } from 'react';
import { useApp } from '../lib/AppContext';
import { bridge } from '../bridge';
import type { WallpaperItem } from '../types';

export function StudioPage({ active }: { active: boolean }) {
  const frame = useRef<HTMLIFrameElement>(null);
  const { library, targetMonitorId, applyWallpaper, refreshLibrary } = useApp();
  useEffect(() => {
    const send = (data: Record<string, unknown>) =>
      frame.current?.contentWindow?.postMessage({ studio: true, ...data }, location.origin);
    const sync = () => send({
      action: 'init', active, native: bridge.nativeMode,
      items: library.filter(item => item.studio).map(({ id, title }) => ({ id, title }))
    });
    async function receive(event: MessageEvent) {
      if (event.source !== frame.current?.contentWindow || event.origin !== location.origin || !event.data?.studio) return;
      const { action, payload, apply, id } = event.data;
      if (action === 'ready') return sync();
      if (!bridge.nativeMode) return;
      try {
        if (action === 'save') {
          const result = await bridge.invoke<{item: WallpaperItem}>('saveScene', payload);
          send({ action: 'result' });
          await refreshLibrary();
          if (apply) await applyWallpaper(result.item.id, targetMonitorId);
        } else if (action === 'load') {
          const result = await bridge.invoke<{html: string}>('loadScene', { id });
          send({ action: 'result', html: result.html });
        }
      } catch (err) {
        send({ action: 'result', error: String(err) });
      }
    }
    window.addEventListener('message', receive);
    sync();
    return () => window.removeEventListener('message', receive);
  }, [active, library, targetMonitorId, applyWallpaper, refreshLibrary]);
  return <iframe ref={frame} title="动态壁纸创作" src="./studio.html"
    style={{ width: '100%', height: '100%', border: 0, background: '#101217', borderRadius: 16, padding: 12 }} />;
}
