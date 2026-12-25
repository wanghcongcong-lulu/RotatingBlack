export type WallpaperType = 'video' | 'web' | 'image';
export type ScaleMode = 'fill' | 'fit' | 'stretch';
export type ThemeMode = 'dark' | 'light';
export type StoreMode = 'cloud' | 'public' | 'custom' | 'local';
export type LibraryView = 'library' | 'favorites' | 'recent';
export type NavPage = 'discover' | LibraryView | 'downloads' | 'studio' | 'playlist' | 'displays' | 'settings';
export type WindowActionType = 'minimize' | 'maximize' | 'restore' | 'close' | 'drag';
export type StoreSortMode = 'latest' | 'popular' | 'size_asc' | 'size_desc';
export type CacheScope = 'temp' | 'thumbnails' | 'all_cache';

export type DownloadTaskStatus =
  | 'queued'
  | 'downloading'
  | 'verifying'
  | 'extracting'
  | 'applying'
  | 'completed'
  | 'failed'
  | 'cancelled';

export interface MonitorInfo {
  id: string;
  name: string;
  deviceName: string;
  x: number;
  y: number;
  width: number;
  height: number;
  dpiScale: number;
  refreshRate?: number;
  isPrimary: boolean;
  activeWallpaperId: string | null;
  isPaused: boolean;
}

export interface WallpaperItem {
  studio?: boolean;
  id: string;
  storeId?: string;
  version?: number;
  sha256?: string;
  title: string;
  description: string;
  author: string;
  type: WallpaperType;
  category: string;
  tags: string[];
  resolution: string;
  fileSize: number;
  localPath?: string;
  entryFile?: string;
  thumbnailPath?: string;
  thumbnailUrl: string;
  source: 'store' | 'local';
  favorite: boolean;
  createdAt: string;
}

export interface StoreWallpaperItem {
  id: string;
  title: string;
  description: string;
  author: string;
  type: WallpaperType;
  category: string;
  tags: string[];
  resolution: string;
  fileSize: number;
  downloads: number;
  thumbnailUrl: string;
  downloadUrl: string;
  previewUrl?: string;
  cdnUrl?: string;
  fileName: string;
  version?: number;
  sha256?: string;
  fps?: number;
  aspectRatio?: string;
  featured?: boolean;
  createdAt: string;
  updatedAt?: string;
}

export interface StoreCategory {
  id: string;
  name: string;
}

export interface StoreCatalogResponse {
  items: StoreWallpaperItem[];
  total: number;
  page: number;
  limit: number;
  hasMore?: boolean;
  totalPages?: number;
  categories?: StoreCategory[];
}

export interface DownloadTask {
  wallpaperId: string;
  title: string;
  type: WallpaperType;
  status: DownloadTaskStatus;
  receivedBytes: number;
  totalBytes: number;
  percent: number;
  speedBytesPerSec: number;
  etaSeconds: number;
  errorCode?: string;
  errorMessage?: string;
  autoApplyMonitorId?: string;
  startedAt?: string;
  updatedAt?: string;
}

export interface CacheStats {
  dataDir: string;
  wallpapersCount: number;
  wallpapersBytes: number;
  tempDownloadsBytes: number;
  thumbnailsBytes: number;
  totalBytes: number;
  freeDiskBytes: number;
  clientId: string;
}

export interface AppSettings {
  volume: number; // 0..100
  muted: boolean;
  scaleMode: ScaleMode;
  fpsLimit: number;
  perDisplayPause: boolean;
  pauseOnBattery: boolean;
  pauseOnFullscreen: boolean;
  pauseOnMaximized: boolean;
  autoStart: boolean;
  minimizeToTray: boolean;
  /** False only while the first-run guide is pending for a new profile. */
  onboardingComplete: boolean;
  theme: ThemeMode;
  storeBaseUrl: string;
  storeMode?: StoreMode;
}

export interface PlaylistConfig {
  monitorId: string;
  enabled: boolean;
  intervalMinutes: number;
  shuffle: boolean;
  wallpaperIds: string[];
  currentIndex: number;
}

export type PlaylistsMap = Record<string, PlaylistConfig>;

export interface ActiveRendererInfo {
  monitorId: string;
  wallpaperId?: string;
  type?: string;
  renderer?: string;
  state?: string;
}

export interface AppInfo {
  version: string;
  osBuild: string;
  desktopMode: string;
  installDir?: string;
  dataNotice?: string;
  dataDir: string;
  refreshRate?: number;
  activeRenderers: ActiveRendererInfo[] | Record<string, string> | string[];
  pausedAll?: boolean;
  autoPausedReason?: string;
}

export interface InitState {
  recentWallpaperIds?: string[];
  downloadTasks?: DownloadTask[];
  monitors: MonitorInfo[];
  library: WallpaperItem[];
  settings: AppSettings;
  playlists: PlaylistsMap;
  appInfo: AppInfo;
  pausedAll: boolean;
}

export interface DownloadProgressPayload {
  id: string;
  wallpaperId?: string;
  receivedBytes: number;
  totalBytes: number;
  percent: number;
  stage?: string;
  status?: DownloadTaskStatus;
  speedBytesPerSec?: number;
  etaSeconds?: number;
}

export interface DownloadCompletePayload {
  id: string;
  wallpaperId?: string;
  item: WallpaperItem;
  library?: WallpaperItem[];
  monitors?: MonitorInfo[];
}

export interface DownloadErrorPayload {
  id: string;
  wallpaperId?: string;
  error: string;
  errorCode?: string;
}

export interface DownloadTasksChangedPayload {
  tasks: DownloadTask[];
}

export interface StateChangedPayload {
  recentWallpaperIds?: string[];
  monitors?: MonitorInfo[];
  pausedAll?: boolean;
  appInfo?: AppInfo;
  settings?: AppSettings;
  playlists?: PlaylistsMap;
}

export interface LibraryChangedPayload {
  library: WallpaperItem[];
}

export interface RemovalRequest {
  wallpaperIds: string[];
  deleteFiles: boolean;
  originalVideos: { id: string; path: string }[];
}

export interface RemovalResult {
  removedIds: string[];
  failures: { id: string; reason: string }[];
  warnings: { id: string; reason: string }[];
  library: WallpaperItem[];
  monitors: MonitorInfo[];
  recentWallpaperIds: string[];
  playlists: PlaylistsMap;
  appInfo: AppInfo;
  tasks: DownloadTask[];
}

export interface ToastPayload {
  level: 'info' | 'success' | 'warning' | 'error';
  message: string;
}

export interface ToastItem extends ToastPayload {
  id: string;
}

export interface PickLocalFileResult {
  cancelled: boolean;
  path: string;
  fileName: string;
}

export interface BridgeRequest {
  id: string;
  action: string;
  payload: Record<string, unknown>;
}

export interface BridgeResponse<T = unknown> {
  type: 'response';
  id: string;
  ok: boolean;
  data?: T;
  error?: string;
}

export interface BridgeEventMessage {
  type: 'event';
  event:
    | 'downloadProgress'
    | 'downloadComplete'
    | 'downloadError'
    | 'downloadTasksChanged'
    | 'stateChanged'
    | 'libraryChanged'
    | 'toast';
  payload: unknown;
}
