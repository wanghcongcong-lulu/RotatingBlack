import { useState } from 'react';
import type { StoreWallpaperItem, WallpaperItem } from '../types';
import { resolveStoreUrl } from '../utils/format';
import { official, alternate } from './storeRoutes';

export function useStoreMedia(item: StoreWallpaperItem, base: string, installed?: WallpaperItem) {
  const [unavailable, setUnavailable] = useState('');
  const current = installed?.source === 'store' && (installed.storeId || installed.id) === item.id &&
    installed.type === item.type && (installed.version ?? 1) === (item.version ?? 1) &&
    !!item.sha256 && installed.sha256 === item.sha256;
  const coverChanged = item.updatedAt && installed?.createdAt && Date.parse(item.updatedAt) > Date.parse(installed.createdAt);
  const localThumb = current && !coverChanged && installed.thumbnailUrl?.startsWith('https://data.wallpapercc.local/')
    ? installed.thumbnailUrl : '';
  let remote = resolveStoreUrl(item.thumbnailUrl, base);
  if (official(base) && item.thumbnailUrl === '/api/thumb/' + item.id) {
    const stamp = [item.version, item.sha256, item.updatedAt].join('-');
    remote += '?rev=' + encodeURIComponent(stamp);
  }
  const fallback = official(base) && remote.startsWith(base+'/api/thumb/') ? alternate(base)+remote.slice(base.length) : '';
  const sources = [localThumb, remote, fallback].filter(Boolean);
  const online = resolveStoreUrl(item.previewUrl, base);
  // Only address a managed image/video in its own directory. Never turn an
  // arbitrary path or a user-imported HTML document into a WebView origin.
  let file = '';
  if (current && (item.type === 'image' || item.type === 'video') &&
      /^[a-zA-Z0-9_-]+$/.test(installed.id) && installed.entryFile &&
      !/[\\/:\0]/.test(installed.entryFile) && installed.entryFile !== '.' && installed.entryFile !== '..' &&
      installed.localPath?.endsWith('\\wallpapers\\' + installed.id + '\\' + installed.entryFile)) {
    file = 'https://data.wallpapercc.local/wallpapers/' + installed.id + '/' + encodeURIComponent(installed.entryFile);
  }
  const backup = official(base) && online===base+'/api/preview/'+item.id ? alternate(base)+'/api/preview/'+item.id : '';
  const options=[file,online,backup].filter(Boolean);
  const previous=options.indexOf(unavailable);
  const preview=options[previous+1] || '';
  const retry=previous+2 < options.length;
  return {
    cover: { src: sources[0], alternatives: sources.slice(1) },
    preview,
    retryOnline: retry ? () => setUnavailable(preview) : undefined,
  };
}
