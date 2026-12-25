import type { DownloadTaskStatus, StoreCategory, WallpaperType } from '../types';

export const STORE_CATEGORIES: StoreCategory[] = [
  { id: 'all', name: '全部' },
  { id: 'abstract', name: '流体抽象' },
  { id: 'cyber', name: '赛博朋克' },
  { id: 'space', name: '星际宇宙' },
  { id: 'nature', name: '自然光影' },
  { id: 'minimal', name: '极简美学' },
  { id: 'anime', name: '动漫' },
];

export const CATEGORY_MAP: Record<string, string> = {
  all: '全部',
  abstract: '流体抽象',
  cyber: '赛博朋克',
  space: '星际宇宙',
  nature: '自然光影',
  minimal: '极简美学',
  anime: '动漫',
};

export function getCategoryLabel(category: string): string {
  return CATEGORY_MAP[category] ?? (category || '未分类');
}

type MediaInfo = { type: WallpaperType; fileName?: string; entryFile?: string; localPath?: string };

export function isDynamicItem(item: MediaInfo) {
  return item.type !== 'image' || [item.fileName, item.entryFile, item.localPath].some(
    name => name && /\.gif(?:[?#].*)?$/i.test(name)
  );
}

export function getTypeLabel(item: MediaInfo): string {
  const { type } = item;
  switch (type) {
    case 'video':
      return '视频壁纸';
    case 'web':
      return '网页交互';
    case 'image':
      return isDynamicItem(item) ? 'GIF 动图' : '静态壁纸';
  }
}

export function getTypeShortLabel(item: MediaInfo): string {
  const { type } = item;
  switch (type) {
    case 'video':
      return '视频';
    case 'web':
      return '网页';
    case 'image':
      return isDynamicItem(item) ? '动图' : '静态';
  }
}

export function formatBytes(bytes: number | undefined | null): string {
  if (bytes === undefined || bytes === null || Number.isNaN(bytes) || bytes < 0) {
    return '0 B';
  }
  if (bytes === 0) return '0 B';
  const units = ['B', 'KB', 'MB', 'GB', 'TB'];
  let val = bytes;
  let idx = 0;
  while (val >= 1024 && idx < units.length - 1) {
    val /= 1024;
    idx += 1;
  }
  return `${val >= 100 || idx === 0 ? val.toFixed(0) : val.toFixed(1)} ${units[idx]}`;
}

export function formatSpeed(bytesPerSec: number | undefined | null): string {
  if (!bytesPerSec || bytesPerSec <= 0 || Number.isNaN(bytesPerSec)) return '--';
  return `${formatBytes(bytesPerSec)}/s`;
}

export function formatEta(seconds: number | undefined | null): string {
  if (!seconds || seconds <= 0 || !Number.isFinite(seconds)) return '--';
  const s = Math.round(seconds);
  if (s < 60) return `${s} 秒`;
  const m = Math.floor(s / 60);
  const rem = s % 60;
  if (m < 60) return `${m} 分 ${rem} 秒`;
  const h = Math.floor(m / 60);
  return `${h} 时 ${m % 60} 分`;
}

export function formatDownloads(count: number | undefined | null): string {
  if (!count || count <= 0) return '0';
  if (count >= 10000) return `${(count / 10000).toFixed(1)}万`;
  if (count >= 1000) return `${(count / 1000).toFixed(1)}k`;
  return String(count);
}

export function getDownloadStatusLabel(status?: DownloadTaskStatus | string): string {
  switch (status) {
    case 'queued':
      return '排队等待中';
    case 'downloading':
      return '正在下载';
    case 'verifying':
      return '校验 SHA-256';
    case 'extracting':
      return '解压网页资源';
    case 'applying':
      return '正在应用';
    case 'completed':
    case 'done':
      return '下载完成';
    case 'cancelled':
      return '已取消';
    case 'failed':
      return '下载失败';
    case 'thumbnail':
      return '拉取缩略图';
    default:
      return '处理中';
  }
}

export function getErrorCodeHint(code?: string): string {
  switch (code) {
    case 'NETWORK_ERROR':
      return '网络连接中断，可点击重试继续断点续传';
    case 'HTTP_404':
      return '商店未找到该壁纸资源（HTTP 404）';
    case 'HTTP_429':
      return '请求过于频繁（HTTP 429），请稍后重试';
    case 'HTTP_5XX':
      return '商店服务端暂时异常，请稍后重试';
    case 'HASH_MISMATCH':
      return 'SHA-256 校验失败，已清理损坏缓存，请重新下载';
    case 'DISK_FULL':
      return '磁盘剩余空间不足，请清理缓存或释放空间';
    case 'EXTRACT_FAILED':
      return '网页壁纸压缩包解压失败';
    case 'CANCELLED':
      return '任务已取消，点击重试可从断点继续';
    default:
      return '';
  }
}

export function resolveStoreUrl(url: string | undefined, storeBaseUrl: string): string {
  if (!url) return '';
  if (
    url.startsWith('http://') ||
    url.startsWith('https://') ||
    url.startsWith('data:') ||
    url.startsWith('blob:')
  ) {
    return url;
  }
  const base = (storeBaseUrl || 'https://rotating-black-store.macdock-cc.workers.dev').replace(/\/+$/, '');
  const path = url.startsWith('/') ? url : `/${url}`;
  return `${base}${path}`;
}

export function createLiquidThumbDataUri(
  title: string,
  subtitle: string,
  colors: [string, string, string]
): string {
  const [c1, c2, c3] = colors;
  const safeTitle = title.replace(/[<>&"']/g, '');
  const safeSub = subtitle.replace(/[<>&"']/g, '');
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="512" height="288" viewBox="0 0 512 288">
    <defs>
      <linearGradient id="bg" x1="0%" y1="0%" x2="100%" y2="100%">
        <stop offset="0%" stop-color="${c1}" />
        <stop offset="52%" stop-color="${c2}" />
        <stop offset="100%" stop-color="${c3}" />
      </linearGradient>
      <radialGradient id="orb1" cx="25%" cy="28%" r="48%">
        <stop offset="0%" stop-color="rgba(255,255,255,0.58)" />
        <stop offset="100%" stop-color="rgba(255,255,255,0)" />
      </radialGradient>
      <radialGradient id="orb2" cx="80%" cy="76%" r="52%">
        <stop offset="0%" stop-color="rgba(165,243,252,0.52)" />
        <stop offset="100%" stop-color="rgba(165,243,252,0)" />
      </radialGradient>
    </defs>
    <rect width="512" height="288" fill="url(#bg)" />
    <ellipse cx="132" cy="84" rx="190" ry="125" fill="url(#orb1)" />
    <ellipse cx="395" cy="215" rx="210" ry="135" fill="url(#orb2)" />
    <rect x="28" y="182" width="290" height="76" rx="20" fill="rgba(255,255,255,0.16)" stroke="rgba(255,255,255,0.38)" stroke-width="1.2" />
    <text x="48" y="216" font-family="Segoe UI, Microsoft YaHei UI, sans-serif" font-size="21" font-weight="600" fill="#ffffff">${safeTitle}</text>
    <text x="48" y="241" font-family="Segoe UI, Microsoft YaHei UI, sans-serif" font-size="13" fill="rgba(255,255,255,0.82)">${safeSub}</text>
  </svg>`;
  return `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
}
