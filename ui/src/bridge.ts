import { activeRoute } from './lib/storeRoutes';
import type {
  ActiveRendererInfo,
  AppInfo,
  AppSettings,
  BridgeEventMessage,
  BridgeRequest,
  BridgeResponse,
  CacheScope,
  CacheStats,
  DownloadCompletePayload,
  DownloadErrorPayload,
  DownloadProgressPayload,
  DownloadTask,
  DownloadTasksChangedPayload,
  InitState,
  LibraryChangedPayload,
  MonitorInfo,
  PickLocalFileResult,
  PlaylistConfig,
  PlaylistsMap,
  RemovalRequest,
  RemovalResult,
  StateChangedPayload,
  StoreWallpaperItem,
  ToastPayload,
  WallpaperItem,
  WallpaperType,
  WindowActionType,
} from './types';
import { createLiquidThumbDataUri, resolveStoreUrl } from './utils/format';

interface WebView2Host {
  postMessage: (message: unknown) => void;
  addEventListener: (type: 'message', listener: (ev: { data: unknown }) => void) => void;
  removeEventListener: (type: 'message', listener: (ev: { data: unknown }) => void) => void;
}

declare global {
  interface Window {
    chrome?: {
      webview?: WebView2Host;
    };
  }
}

export type BridgeEventMap = {
  downloadProgress: DownloadProgressPayload;
  downloadComplete: DownloadCompletePayload;
  downloadError: DownloadErrorPayload;
  downloadTasksChanged: DownloadTasksChangedPayload;
  stateChanged: StateChangedPayload;
  libraryChanged: LibraryChangedPayload;
  toast: ToastPayload;
};

type EventName = keyof BridgeEventMap;
type EventListener<K extends EventName> = (payload: BridgeEventMap[K]) => void;

const STORAGE_KEY = 'wallpapercc.preview.state.v1';
const PREVIEW_INSTALL_DIR = 'D:\\RotatingBlack';
const PREVIEW_DATA_DIR = PREVIEW_INSTALL_DIR + '\\Data\\Preview';

const DEFAULT_SETTINGS: AppSettings = {
  volume: 35,
  muted: false,
  scaleMode: 'fill',
  fpsLimit: 60,
  perDisplayPause: false,
  pauseOnBattery: false,
  pauseOnFullscreen: true,
  pauseOnMaximized: false,
  autoStart: false,
  minimizeToTray: true,
  onboardingComplete: false,
  theme: 'dark',
  storeBaseUrl: 'https://rotating-black-store.macdock-cc.workers.dev',
  storeMode: 'cloud',
};

function createDefaultMockState(): InitState {
  const demoLibrary: WallpaperItem[] = [
    {
      id: 'demo-liquid-tahoe',
      storeId: 'demo-liquid-tahoe',
      version: 1,
      title: '液态极光 · Tahoe 预览',
      description: '丝滑流体折射极光着色器，支持鼠标光晕跟随与低功耗 GPU 渲染。',
      author: 'Rotating Black Studio',
      type: 'web',
      category: 'abstract',
      tags: ['液态玻璃', '极光', '交互'],
      resolution: '3840×2160',
      fileSize: 420 * 1024,
      localPath: 'C:\\Users\\Demo\\AppData\\Local\\RotatingBlack\\wallpapers\\demo-liquid-tahoe',
      entryFile: 'index.html',
      thumbnailUrl: createLiquidThumbDataUri('液态极光 · Tahoe', 'WebGL 交互壁纸 · 4K', [
        '#0f172a',
        '#1d4ed8',
        '#06b6d4',
      ]),
      source: 'local',
      favorite: true,
      createdAt: new Date(Date.now() - 86400_000 * 3).toISOString(),
    },
    {
      id: 'demo-glacial-wave',
      storeId: 'demo-glacial-wave',
      version: 1,
      title: '深海冰川律动 · Glacial Flow',
      description: 'H.264 硬件解码无缝循环高清视频壁纸，色彩柔和通透。',
      author: 'Oceanic Lab',
      type: 'video',
      category: 'nature',
      tags: ['海洋', '治愈', '4K 60fps'],
      resolution: '2560×1440',
      fileSize: 8_640_000,
      localPath: 'C:\\Users\\Demo\\AppData\\Local\\RotatingBlack\\wallpapers\\demo-glacial-wave\\wave.mp4',
      thumbnailUrl: createLiquidThumbDataUri('深海冰川律动', 'MP4 硬解视频 · 2K', [
        '#082f49',
        '#0284c7',
        '#38bdf8',
      ]),
      source: 'local',
      favorite: false,
      createdAt: new Date(Date.now() - 86400_000 * 2).toISOString(),
    },
    {
      id: 'demo-prism-orb',
      storeId: 'demo-prism-orb',
      version: 1,
      title: '棱镜晶体循环 · Prism Crystal',
      description: '高帧率透明折射棱镜动图，极低内存占用。',
      author: 'Prism Craft',
      type: 'image',
      category: 'minimal',
      tags: ['极简', '水晶', 'GIF'],
      resolution: '1920×1080',
      fileSize: 2_310_000,
      localPath: 'C:\\Users\\Demo\\AppData\\Local\\RotatingBlack\\wallpapers\\demo-prism-orb\\prism.gif',
      thumbnailUrl: createLiquidThumbDataUri('棱镜晶体循环', 'WIC + Direct2D 动图', [
        '#312e81',
        '#7c3aed',
        '#ec4899',
      ]),
      source: 'local',
      favorite: true,
      createdAt: new Date(Date.now() - 86400_000).toISOString(),
    },
  ];

  const monitors: MonitorInfo[] = [
    {
      id: 'MONITOR_0',
      name: '主显示器 · Studio Display',
      deviceName: '\\\\.\\DISPLAY1',
      x: 0,
      y: 0,
      width: 2560,
      height: 1440,
      dpiScale: 1.25,
      isPrimary: true,
      activeWallpaperId: 'demo-liquid-tahoe',
      isPaused: false,
    },
    {
      id: 'MONITOR_1',
      name: '显示器 2 · 扩展副屏',
      deviceName: '\\\\.\\DISPLAY2',
      x: 2560,
      y: 180,
      width: 1920,
      height: 1080,
      dpiScale: 1.0,
      isPrimary: false,
      activeWallpaperId: 'demo-prism-orb',
      isPaused: false,
    },
  ];

  const playlists: PlaylistsMap = {
    MONITOR_0: {
      monitorId: 'MONITOR_0',
      enabled: false,
      intervalMinutes: 15,
      shuffle: false,
      wallpaperIds: ['demo-liquid-tahoe', 'demo-glacial-wave', 'demo-prism-orb'],
      currentIndex: 0,
    },
    MONITOR_1: {
      monitorId: 'MONITOR_1',
      enabled: false,
      intervalMinutes: 30,
      shuffle: true,
      wallpaperIds: ['demo-prism-orb', 'demo-liquid-tahoe'],
      currentIndex: 0,
    },
  };

  const appInfo: AppInfo = {
    version: '1.7.6',
    osBuild: 'Windows 11 26H2 (预览模拟环境)',
    desktopMode: 'Browser-Preview-Sandbox',
    installDir: PREVIEW_INSTALL_DIR,
    dataDir: PREVIEW_DATA_DIR,
    refreshRate: 240,
    activeRenderers: buildMockRenderers(monitors, demoLibrary),
    pausedAll: false,
    autoPausedReason: '',
  };

  return {
    monitors,
    library: demoLibrary,
    settings: { ...DEFAULT_SETTINGS },
    playlists,
    appInfo,
    pausedAll: false,
  };
}

function buildMockRenderers(monitors: MonitorInfo[], library: WallpaperItem[]): ActiveRendererInfo[] {
  return monitors
    .filter((m) => m.activeWallpaperId)
    .map((m) => {
      const wp = library.find((item) => item.id === m.activeWallpaperId);
      const rendererName =
        wp?.type === 'video'
          ? 'Media Foundation + D3D11'
          : wp?.type === 'web'
            ? 'WebView2 Compositor'
            : 'WIC + Direct2D';
      return {
        monitorId: m.id,
        wallpaperId: m.activeWallpaperId ?? undefined,
        type: wp?.type ?? 'unknown',
        renderer: rendererName,
        state: m.isPaused ? 'paused' : 'running',
      };
    });
}

class WallpaperBridge {
  private readonly isNative: boolean;
  private reqCounter = 0;
  private pending = new Map<
    string,
    { resolve: (data: unknown) => void; reject: (err: Error) => void; timer: number }
  >();
  private listeners = new Map<EventName, Set<EventListener<EventName>>>();
  private mockState: InitState | null = null;
  private mockTasks = new Map<string, DownloadTask>();
  private mockTaskItems = new Map<string, { item: StoreWallpaperItem; autoApplyMonitorId?: string }>();
  private mockAbortFlags = new Map<string, AbortController>();
  private mockTempCacheBytes = 1_480_000;
  private mockThumbCacheBytes = 640_000;
  private readonly mockClientId = 'preview-client-8f4a92c1';

  constructor() {
    this.isNative = Boolean(
      typeof window !== 'undefined' &&
        window.chrome &&
        window.chrome.webview &&
        typeof window.chrome.webview.postMessage === 'function'
    );

    if (this.isNative && window.chrome?.webview) {
      window.chrome.webview.addEventListener('message', this.handleNativeMessage);
    } else {
      this.mockState = this.loadMockState();
    }
  }

  public get nativeMode(): boolean {
    return this.isNative;
  }

  public on<K extends EventName>(event: K, listener: EventListener<K>): () => void {
    let set = this.listeners.get(event);
    if (!set) {
      set = new Set();
      this.listeners.set(event, set);
    }
    set.add(listener as EventListener<EventName>);
    return () => {
      set?.delete(listener as EventListener<EventName>);
    };
  }

  private emit<K extends EventName>(event: K, payload: BridgeEventMap[K]): void {
    const set = this.listeners.get(event);
    if (!set) return;
    set.forEach((fn) => {
      try {
        fn(payload);
      } catch (err) {
        console.error(`[Bridge] listener error for ${event}:`, err);
      }
    });
  }

  private handleNativeMessage = (ev: { data: unknown }): void => {
    let msg: unknown = ev.data;
    if (typeof msg === 'string') {
      try {
        msg = JSON.parse(msg);
      } catch {
        return;
      }
    }
    if (!msg || typeof msg !== 'object') return;
    const record = msg as Record<string, unknown>;

    if (record.type === 'response' && typeof record.id === 'string') {
      const resp = msg as BridgeResponse;
      const entry = this.pending.get(resp.id);
      if (!entry) return;
      this.pending.delete(resp.id);
      window.clearTimeout(entry.timer);
      if (resp.ok) {
        entry.resolve(resp.data);
      } else {
        entry.reject(new Error(resp.error || '原生引擎操作失败'));
      }
      return;
    }

    if (record.type === 'event' && typeof record.event === 'string') {
      const evMsg = msg as BridgeEventMessage;
      this.emit(evMsg.event as EventName, evMsg.payload as never);
    }
  };

  public invoke<T = unknown>(
    action: string,
    payload: Record<string, unknown> = {},
    timeoutMs = 30000
  ): Promise<T> {
    if (!this.isNative) {
      return this.invokeMock<T>(action, payload);
    }

    const id = `req_${++this.reqCounter}_${Date.now()}`;
    const message: BridgeRequest = { id, action, payload };

    return new Promise<T>((resolve, reject) => {
      const timer = window.setTimeout(() => {
        if (this.pending.has(id)) {
          this.pending.delete(id);
          reject(new Error(`调用 ${action} 超时`));
        }
      }, timeoutMs);

      this.pending.set(id, {
        resolve: (data) => resolve(data as T),
        reject,
        timer,
      });

      try {
        window.chrome?.webview?.postMessage(message);
      } catch (err) {
        window.clearTimeout(timer);
        this.pending.delete(id);
        reject(err instanceof Error ? err : new Error(String(err)));
      }
    });
  }

  // ===========================================================================
  // Core 16 IPC Actions (#6 / #7) + 5 Extended Download/Cache Actions (#26 / #27)
  // ===========================================================================

  public getInitState(): Promise<InitState> {
    return this.invoke<InitState>('getInitState', {});
  }

  public getMonitors(): Promise<{ monitors: MonitorInfo[] }> {
    return this.invoke<{ monitors: MonitorInfo[] }>('getMonitors', {});
  }

  public getLibrary(): Promise<{ library: WallpaperItem[] }> {
    return this.invoke<{ library: WallpaperItem[] }>('getLibrary', {});
  }

  public applyWallpaper(
    wallpaperId: string,
    monitorId: string
  ): Promise<{ monitors: MonitorInfo[]; appInfo?: AppInfo }> {
    return this.invoke('applyWallpaper', { wallpaperId, monitorId });
  }

  public stopWallpaper(monitorId: string): Promise<{ monitors: MonitorInfo[]; appInfo?: AppInfo }> {
    return this.invoke('stopWallpaper', { monitorId });
  }

  public pauseAll(
    paused: boolean
  ): Promise<{ pausedAll: boolean; monitors: MonitorInfo[]; appInfo?: AppInfo }> {
    return this.invoke('pauseAll', { paused });
  }

  public downloadWallpaper(
    item: StoreWallpaperItem,
    autoApplyMonitorId?: string,
    packagedCoverKey?: string,
    preferredStore?: string
  ): Promise<{ id: string; status: string }> {
    const payload: Record<string, unknown> = { item };
    if (packagedCoverKey) payload.packagedCoverKey = packagedCoverKey;
    if (preferredStore) payload.preferredStore = preferredStore;
    if (autoApplyMonitorId) {
      payload.autoApplyMonitorId = autoApplyMonitorId;
    }
    return this.invoke('downloadWallpaper', payload);
  }

  public cancelDownload(
    wallpaperId: string,
    purgePart = false
  ): Promise<{ wallpaperId: string; status?: string; tasks?: DownloadTask[] }> {
    return this.invoke('cancelDownload', { wallpaperId, purgePart });
  }

  public retryDownload(
    wallpaperId: string
  ): Promise<{ wallpaperId: string; status?: string; tasks?: DownloadTask[] }> {
    return this.invoke('retryDownload', { wallpaperId });
  }

  public getDownloadTasks(): Promise<{ tasks: DownloadTask[] }> {
    return this.invoke<{ tasks: DownloadTask[] }>('getDownloadTasks', {});
  }

  public getCacheStats(): Promise<CacheStats> {
    return this.invoke<CacheStats>('getCacheStats', {});
  }

  public clearCache(scope: CacheScope): Promise<CacheStats> {
    return this.invoke<CacheStats>('clearCache', { scope });
  }

  public removeWallpapers(request: RemovalRequest): Promise<RemovalResult> {
    return this.invoke('removeWallpapers', { ...request }, 180000);
  }

  public clearRecent(): Promise<{ recentWallpaperIds: string[] }> {
    return this.invoke('clearRecent', {});
  }

  public toggleFavorite(
    wallpaperId: string
  ): Promise<{ item?: WallpaperItem; library: WallpaperItem[] }> {
    return this.invoke('toggleFavorite', { wallpaperId });
  }

  public async pickLocalFile(type: WallpaperType): Promise<PickLocalFileResult> {
    const res = await this.invoke<Partial<PickLocalFileResult> & { canceled?: boolean }>(
      'pickLocalFile',
      { type },
      180000
    );
    const cancelled = Boolean(res.cancelled ?? res.canceled ?? !res.path);
    return {
      cancelled,
      path: res.path ?? '',
      fileName: res.fileName ?? '',
    };
  }

  public importLocalWallpaper(payload: {
    type: WallpaperType;
    sourcePath: string;
    title: string;
    category?: string;
    tags?: string[];
    description?: string;
    author?: string;
    entryFile?: string;
  }): Promise<{ item: WallpaperItem; library: WallpaperItem[] }> {
    return this.invoke('importLocalWallpaper', payload, 180000);
  }

  public saveSettings(settings: Partial<AppSettings>): Promise<{ settings: AppSettings }> {
    return this.invoke('saveSettings', { settings });
  }

  public savePlaylist(payload: {
    monitorId: string;
    enabled: boolean;
    intervalMinutes: number;
    shuffle: boolean;
    wallpaperIds: string[];
  }): Promise<{ playlists: PlaylistsMap }> {
    return this.invoke('savePlaylist', payload);
  }

  public nextPlaylistWallpaper(
    monitorId: string
  ): Promise<{ monitorId: string; wallpaperId: string | null; monitors: MonitorInfo[] }> {
    return this.invoke('nextPlaylistWallpaper', { monitorId });
  }

  public openDataFolder(): Promise<{ path: string }> {
    return this.invoke('openDataFolder', {});
  }

  public windowAction(action: WindowActionType): Promise<{ ok: boolean }> {
    return this.invoke('windowAction', { action });
  }

  // ===========================================================================
  // Browser Preview Fallback (works seamlessly outside WebView2)
  // ===========================================================================

  private loadMockState(): InitState {
    try {
      const raw = window.localStorage.getItem(STORAGE_KEY);
      if (raw) {
        const parsed = JSON.parse(raw) as Partial<InitState>;
        const defaults = createDefaultMockState();
        const rawSettings = { ...DEFAULT_SETTINGS, ...(parsed.settings ?? {}),
          onboardingComplete: parsed.settings?.onboardingComplete !== false };
        if (rawSettings.storeBaseUrl === 'http://127.0.0.1:8787') {
          rawSettings.storeBaseUrl = 'http://127.0.0.1:18787';
        }
        const merged: InitState = {
          monitors:
            Array.isArray(parsed.monitors) && parsed.monitors.length > 0
              ? parsed.monitors
              : defaults.monitors,
          library: Array.isArray(parsed.library) ? parsed.library : defaults.library,
          settings: rawSettings,
          playlists: parsed.playlists ?? defaults.playlists,
          recentWallpaperIds: parsed.recentWallpaperIds,
          pausedAll: Boolean(parsed.pausedAll),
          appInfo: {
            ...defaults.appInfo,
            ...(parsed.appInfo ?? {}),
          },
        };
        merged.appInfo.activeRenderers = buildMockRenderers(merged.monitors, merged.library);
        merged.appInfo.pausedAll = merged.pausedAll;
        return merged;
      }
    } catch {
      // ignore storage errors
    }
    return createDefaultMockState();
  }

  private recordMockUse(id: string): void {
    if (!this.mockState) return;
    const ids = this.mockState.recentWallpaperIds ?? [];
    this.mockState.recentWallpaperIds = [id, ...ids.filter(item => item !== id)].slice(0, 50);
    this.emit('stateChanged', { recentWallpaperIds: [...this.mockState.recentWallpaperIds] });
  }

  private persistMockState(): void {
    if (!this.mockState) return;
    this.mockState.appInfo.activeRenderers = buildMockRenderers(
      this.mockState.monitors,
      this.mockState.library
    );
    this.mockState.appInfo.pausedAll = this.mockState.pausedAll;
    try {
      window.localStorage.setItem(STORAGE_KEY, JSON.stringify(this.mockState));
    } catch {
      // ignore quota errors
    }
  }

  private computeMockCacheStats(): CacheStats {
    const lib = this.mockState?.library ?? [];
    const wallpapersBytes = lib.reduce((acc, w) => acc + (w.fileSize || 0), 0);
    return {
      dataDir: this.mockState?.appInfo.dataDir ?? PREVIEW_DATA_DIR,
      wallpapersCount: lib.length,
      wallpapersBytes,
      tempDownloadsBytes: this.mockTempCacheBytes,
      thumbnailsBytes: this.mockThumbCacheBytes,
      totalBytes: wallpapersBytes + this.mockTempCacheBytes + this.mockThumbCacheBytes,
      freeDiskBytes: 186_400_000_000,
      clientId: this.mockClientId,
    };
  }

  private emitMockTasks(): void {
    const tasks = Array.from(this.mockTasks.values()).sort((a, b) =>
      (b.updatedAt || '').localeCompare(a.updatedAt || '')
    );
    this.emit('downloadTasksChanged', { tasks: structuredClone(tasks) });
  }

  private async invokeMock<T>(action: string, payload: Record<string, unknown>): Promise<T> {
    if (!this.mockState) {
      this.mockState = this.loadMockState();
    }
    const state = this.mockState;
    state.recentWallpaperIds ??= [...new Set(state.monitors.flatMap(m => m.activeWallpaperId ? [m.activeWallpaperId] : []))];

    switch (action) {
      case 'startAppUpdate':
        throw new Error('请在 Windows 安装版中使用在线更新。');
      case 'cancelAppUpdate':
        return { phase: 'cancelled', received: 0 } as T;
      case 'getInitState':
        return structuredClone(state) as T;

      case 'getMonitors':
        return { monitors: structuredClone(state.monitors) } as T;

      case 'getLibrary':
        return { library: structuredClone(state.library) } as T;

      case 'getDownloadTasks':
        return {
          tasks: structuredClone(Array.from(this.mockTasks.values())),
        } as T;

      case 'getCacheStats':
        return this.computeMockCacheStats() as T;

      case 'clearCache': {
        const scope = String(payload.scope ?? 'all_cache') as CacheScope;
        if (scope === 'temp' || scope === 'all_cache') {
          this.mockTempCacheBytes = 0;
        }
        if (scope === 'thumbnails' || scope === 'all_cache') {
          this.mockThumbCacheBytes = 0;
        }
        return this.computeMockCacheStats() as T;
      }

      case 'applyWallpaper': {
        const wallpaperId = String(payload.wallpaperId ?? '');
        const monitorId = String(payload.monitorId ?? 'all');
        if (!state.library.some(w => w.id === wallpaperId)) throw new Error('壁纸已移出');
        this.recordMockUse(wallpaperId);
        state.monitors = state.monitors.map((m) =>
          monitorId === 'all' || m.id === monitorId
            ? { ...m, activeWallpaperId: wallpaperId, isPaused: state.pausedAll }
            : m
        );
        this.persistMockState();
        this.emit('stateChanged', {
          monitors: structuredClone(state.monitors),
          pausedAll: state.pausedAll,
          appInfo: structuredClone(state.appInfo),
        });
        return {
          monitors: structuredClone(state.monitors),
          appInfo: structuredClone(state.appInfo),
        } as T;
      }

      case 'stopWallpaper': {
        const monitorId = String(payload.monitorId ?? 'all');
        state.monitors = state.monitors.map((m) =>
          monitorId === 'all' || m.id === monitorId
            ? { ...m, activeWallpaperId: null, isPaused: false }
            : m
        );
        this.persistMockState();
        this.emit('stateChanged', {
          monitors: structuredClone(state.monitors),
          pausedAll: state.pausedAll,
          appInfo: structuredClone(state.appInfo),
        });
        return {
          monitors: structuredClone(state.monitors),
          appInfo: structuredClone(state.appInfo),
        } as T;
      }

      case 'pauseAll': {
        const paused = Boolean(payload.paused);
        state.pausedAll = paused;
        state.monitors = state.monitors.map((m) => ({
          ...m,
          isPaused: m.activeWallpaperId ? paused : false,
        }));
        this.persistMockState();
        this.emit('stateChanged', {
          monitors: structuredClone(state.monitors),
          pausedAll: state.pausedAll,
          appInfo: structuredClone(state.appInfo),
        });
        return {
          pausedAll: state.pausedAll,
          monitors: structuredClone(state.monitors),
          appInfo: structuredClone(state.appInfo),
        } as T;
      }

      case 'downloadWallpaper': {
        const item = payload.item as StoreWallpaperItem;
        const autoApplyMonitorId = payload.autoApplyMonitorId as string | undefined;
        if (!item?.id) throw new Error('缺少壁纸信息');
        this.mockTaskItems.set(item.id, { item, autoApplyMonitorId });
        void this.simulateBrowserDownload(item, autoApplyMonitorId);
        return { id: item.id, status: 'started' } as T;
      }

      case 'cancelDownload': {
        const wallpaperId = String(payload.wallpaperId ?? '');
        const purgePart = Boolean(payload.purgePart);
        const ctrl = this.mockAbortFlags.get(wallpaperId);
        if (ctrl) {
          ctrl.abort();
          this.mockAbortFlags.delete(wallpaperId);
        }
        const task = this.mockTasks.get(wallpaperId);
        if (task) {
          task.status = 'cancelled';
          task.errorCode = 'CANCELLED';
          task.errorMessage = '用户已取消下载';
          task.speedBytesPerSec = 0;
          task.etaSeconds = 0;
          task.updatedAt = new Date().toISOString();
          if (purgePart) {
            task.receivedBytes = 0;
            task.percent = 0;
          }
          this.emit('downloadProgress', {
            id: wallpaperId,
            wallpaperId,
            receivedBytes: task.receivedBytes,
            totalBytes: task.totalBytes,
            percent: task.percent,
            stage: 'cancelled',
            status: 'cancelled',
            speedBytesPerSec: 0,
            etaSeconds: 0,
          });
          this.emitMockTasks();
        }
        return {
          wallpaperId,
          status: 'cancelled',
          tasks: structuredClone(Array.from(this.mockTasks.values())),
        } as T;
      }

      case 'retryDownload': {
        const wallpaperId = String(payload.wallpaperId ?? '');
        const ctx = this.mockTaskItems.get(wallpaperId);
        if (!ctx) throw new Error('未找到可重试的任务上下文');
        const prev = this.mockTasks.get(wallpaperId);
        const resumeBytes = prev?.receivedBytes ?? 0;
        void this.simulateBrowserDownload(ctx.item, ctx.autoApplyMonitorId, resumeBytes);
        return {
          wallpaperId,
          status: 'started',
          tasks: structuredClone(Array.from(this.mockTasks.values())),
        } as T;
      }

      case 'clearRecent':
        state.recentWallpaperIds = [];
        this.persistMockState();
        return { recentWallpaperIds: [] } as T;

      case 'removeWallpapers': {
        const failures: RemovalResult['failures'] = [];
        const ids = new Set<string>();
        for (const id of new Set(payload.wallpaperIds as string[])) {
          const status = this.mockTasks.get(id)?.status;
          if (status && !['completed', 'failed', 'cancelled'].includes(status)) {
            failures.push({ id, reason: '正在下载或安装，请先取消或等待完成' });
          } else if (!state.library.some(w => w.id === id)) {
            failures.push({ id, reason: '壁纸已移出或不存在' });
          } else {
            ids.add(id);
            this.mockTasks.delete(id);
            this.mockTaskItems.delete(id);
          }
        }
        state.library = state.library.filter(w => !ids.has(w.id));
        state.recentWallpaperIds = state.recentWallpaperIds.filter(id => !ids.has(id));
        state.monitors = state.monitors.map((m) =>
          m.activeWallpaperId && ids.has(m.activeWallpaperId) ? { ...m, activeWallpaperId: null, isPaused: false } : m
        );
        for (const pl of Object.values(state.playlists)) {
          const before = pl.wallpaperIds.slice(0, pl.currentIndex).filter(id => !ids.has(id)).length;
          pl.wallpaperIds = pl.wallpaperIds.filter(id => !ids.has(id));
          pl.currentIndex = before < pl.wallpaperIds.length ? before : 0;
          if (!pl.wallpaperIds.length) pl.enabled = false;
        }
        this.persistMockState();
        this.emitMockTasks();
        this.emit('libraryChanged', { library: structuredClone(state.library) });
        this.emit('stateChanged', {
          recentWallpaperIds: [...state.recentWallpaperIds],
          monitors: structuredClone(state.monitors),
          pausedAll: state.pausedAll,
          appInfo: structuredClone(state.appInfo),
          playlists: structuredClone(state.playlists),
        });
        return {
          removedIds: [...ids], warnings: [], failures,
          recentWallpaperIds: [...state.recentWallpaperIds],
          playlists: structuredClone(state.playlists),
          appInfo: structuredClone(state.appInfo),
          tasks: structuredClone([...this.mockTasks.values()]),
          library: structuredClone(state.library),
          monitors: structuredClone(state.monitors),
        } as T;
      }

      case 'toggleFavorite': {
        const wallpaperId = String(payload.wallpaperId ?? '');
        let updated: WallpaperItem | undefined;
        state.library = state.library.map((w) => {
          if (w.id === wallpaperId) {
            updated = { ...w, favorite: !w.favorite };
            return updated;
          }
          return w;
        });
        this.persistMockState();
        this.emit('libraryChanged', { library: structuredClone(state.library) });
        return {
          item: updated ? structuredClone(updated) : undefined,
          library: structuredClone(state.library),
        } as T;
      }

      case 'pickLocalFile': {
        const type = (payload.type as WallpaperType) ?? 'video';
        const sampleMap: Record<WallpaperType, { path: string; fileName: string }> = {
          video: {
            path: 'D:\\Wallpapers\\aurora-loop-4k.mp4',
            fileName: 'aurora-loop-4k.mp4',
          },
          web: {
            path: 'D:\\Wallpapers\\liquid-shader-web',
            fileName: 'liquid-shader-web',
          },
          image: {
            path: 'D:\\Wallpapers\\tahoe-crystal.gif',
            fileName: 'tahoe-crystal.gif',
          },
        };
        return { cancelled: false, ...sampleMap[type] } as T;
      }

      case 'importLocalWallpaper': {
        const type = (payload.type as WallpaperType) ?? 'video';
        const title = String(payload.title || '本地导入壁纸');
        const category = String(payload.category || 'abstract');
        const tags = Array.isArray(payload.tags) ? (payload.tags as string[]) : [];
        const description = String(payload.description || '');
        const sourcePath = String(payload.sourcePath || '');
        const id = `local-${Date.now()}`;
        const palette: Record<WallpaperType, [string, string, string]> = {
          video: ['#0c4a6e', '#0369a1', '#22d3ee'],
          web: ['#1e1b4b', '#4f46e5', '#a855f7'],
          image: ['#3b0764', '#be185d', '#fb7185'],
        };
        const newItem: WallpaperItem = {
          id,
          version: 1,
          title,
          description: description || '从本地文件导入的动态壁纸',
          author: String(payload.author || '本地用户'),
          type,
          category,
          tags,
          resolution: '1920×1080',
          fileSize: 4_200_000,
          localPath: sourcePath,
          entryFile: type === 'web' ? String(payload.entryFile || 'index.html') : undefined,
          thumbnailUrl: createLiquidThumbDataUri(
            title,
            type === 'video' ? '本地视频壁纸' : type === 'web' ? '本地网页壁纸' : '本地动图壁纸',
            palette[type]
          ),
          source: 'local',
          favorite: false,
          createdAt: new Date().toISOString(),
        };
        state.library = [newItem, ...state.library];
        this.persistMockState();
        this.emit('libraryChanged', { library: structuredClone(state.library) });
        return { item: structuredClone(newItem), library: structuredClone(state.library) } as T;
      }

      case 'saveSettings': {
        const nextSettings = (payload.settings ?? payload) as Partial<AppSettings>;
        state.settings = { ...state.settings, ...nextSettings };
        this.persistMockState();
        this.emit('stateChanged', {
          settings: structuredClone(state.settings),
          monitors: structuredClone(state.monitors),
          pausedAll: state.pausedAll,
          appInfo: structuredClone(state.appInfo),
        });
        return { settings: structuredClone(state.settings) } as T;
      }

      case 'savePlaylist': {
        const monitorId = String(payload.monitorId ?? state.monitors[0]?.id ?? 'MONITOR_0');
        const prev = state.playlists[monitorId];
        const nextPl: PlaylistConfig = {
          monitorId,
          enabled: Boolean(payload.enabled),
          intervalMinutes: Number(payload.intervalMinutes ?? 15),
          shuffle: Boolean(payload.shuffle),
          wallpaperIds: Array.isArray(payload.wallpaperIds)
            ? (payload.wallpaperIds as string[])
            : [],
          currentIndex: Number(payload.currentIndex ?? prev?.currentIndex ?? 0),
        };
        state.playlists = { ...state.playlists, [monitorId]: nextPl };
        this.persistMockState();
        this.emit('stateChanged', {
          playlists: structuredClone(state.playlists),
        });
        return { playlists: structuredClone(state.playlists) } as T;
      }

      case 'nextPlaylistWallpaper': {
        const monitorId = String(payload.monitorId ?? state.monitors[0]?.id ?? 'MONITOR_0');
        const pl = state.playlists[monitorId];
        if (!pl || pl.wallpaperIds.length === 0) {
          return {
            monitorId,
            wallpaperId: null,
            monitors: structuredClone(state.monitors),
          } as T;
        }
        let nextIdx = (pl.currentIndex + 1) % pl.wallpaperIds.length;
        if (pl.shuffle && pl.wallpaperIds.length > 1) {
          nextIdx = Math.floor(Math.random() * pl.wallpaperIds.length);
        }
        pl.currentIndex = nextIdx;
        const wallpaperId = pl.wallpaperIds[nextIdx];
        this.recordMockUse(wallpaperId);
        state.monitors = state.monitors.map((m) =>
          m.id === monitorId ? { ...m, activeWallpaperId: wallpaperId } : m
        );
        this.persistMockState();
        this.emit('stateChanged', {
          monitors: structuredClone(state.monitors),
          playlists: structuredClone(state.playlists),
          appInfo: structuredClone(state.appInfo),
        });
        return {
          monitorId,
          wallpaperId,
          monitors: structuredClone(state.monitors),
        } as T;
      }

      case 'openDataFolder':
        this.emit('toast', {
          level: 'info',
          message: `浏览器预览模式：数据目录为 ${state.appInfo.dataDir}`,
        });
        return { path: state.appInfo.dataDir } as T;

      case 'windowAction': {
        const act = String(payload.action ?? '');
        if (act !== 'drag') {
          this.emit('toast', {
            level: 'info',
            message: `浏览器预览模式已触发窗口动作：${act}`,
          });
        }
        return { ok: true } as T;
      }

      default:
        throw new Error(`未知桥接命令: ${action}`);
    }
  }

  private async simulateBrowserDownload(
    item: StoreWallpaperItem,
    autoApplyMonitorId?: string,
    resumeFromBytes = 0
  ): Promise<void> {
    if (!this.mockState) return;
    const baseUrl = activeRoute(this.mockState.settings.storeBaseUrl);
    const downloadUrl = resolveStoreUrl(item.downloadUrl, baseUrl);
    const thumbUrl = resolveStoreUrl(item.thumbnailUrl, baseUrl);

    const abortCtrl = new AbortController();
    this.mockAbortFlags.set(item.id, abortCtrl);

    let totalBytes = Math.max(item.fileSize || 1_500_000, 1);
    let receivedBytes = Math.min(resumeFromBytes, totalBytes);
    const nowIso = new Date().toISOString();

    const task: DownloadTask = {
      wallpaperId: item.id,
      title: item.title,
      type: item.type,
      status: 'downloading',
      receivedBytes,
      totalBytes,
      percent: Math.round((receivedBytes / totalBytes) * 100),
      speedBytesPerSec: 0,
      etaSeconds: 0,
      autoApplyMonitorId,
      startedAt: nowIso,
      updatedAt: nowIso,
    };
    this.mockTasks.set(item.id, task);
    this.emitMockTasks();

    const startTime = performance.now();

    const pushProgress = (
      status: DownloadTask['status'],
      pct: number,
      rec: number,
      tot: number,
      speed: number
    ) => {
      const eta = speed > 0 && tot > rec ? (tot - rec) / speed : 0;
      task.status = status;
      task.receivedBytes = rec;
      task.totalBytes = tot;
      task.percent = pct;
      task.speedBytesPerSec = speed;
      task.etaSeconds = eta;
      task.updatedAt = new Date().toISOString();
      this.emit('downloadProgress', {
        id: item.id,
        wallpaperId: item.id,
        receivedBytes: rec,
        totalBytes: tot,
        percent: pct,
        stage: status,
        status,
        speedBytesPerSec: speed,
        etaSeconds: eta,
      });
      this.emitMockTasks();
    };

    try {
      const headers: Record<string, string> = { 'X-Client-Id': this.mockClientId };
      if (receivedBytes > 0 && receivedBytes < totalBytes) {
        headers.Range = `bytes=${receivedBytes}-`;
      }
      const resp = await fetch(downloadUrl, { signal: abortCtrl.signal, headers });
      if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
      const cl = Number(resp.headers.get('content-length') || 0);
      if (resp.status === 200) {
        receivedBytes = 0;
        if (cl > 0) totalBytes = cl;
      } else if (resp.status === 206 && cl > 0) {
        totalBytes = receivedBytes + cl;
      }

      if (resp.body) {
        const reader = resp.body.getReader();
        while (true) {
          if (abortCtrl.signal.aborted) return;
          const { done, value } = await reader.read();
          if (done) break;
          receivedBytes += value?.byteLength ?? 0;
          const elapsed = Math.max((performance.now() - startTime) / 1000, 0.05);
          const speed = Math.round((receivedBytes - resumeFromBytes) / elapsed);
          const percent = Math.min(95, Math.round((receivedBytes / Math.max(totalBytes, 1)) * 100));
          pushProgress('downloading', percent, receivedBytes, totalBytes, Math.max(speed, 120_000));
        }
      } else {
        await resp.arrayBuffer();
        receivedBytes = totalBytes;
      }
    } catch (err) {
      if (abortCtrl.signal.aborted || (err instanceof Error && err.name === 'AbortError')) {
        return;
      }
      // Graceful preview simulation if store server is unreachable
      const steps = 8;
      const startPct = Math.round((receivedBytes / totalBytes) * 90);
      for (let step = 1; step <= steps; step++) {
        if (abortCtrl.signal.aborted) return;
        await new Promise((r) => window.setTimeout(r, 120));
        const percent = Math.min(94, Math.round(startPct + ((94 - startPct) * step) / steps));
        const rec = Math.round((totalBytes * percent) / 100);
        pushProgress('downloading', percent, rec, totalBytes, 3_600_000);
      }
    }

    if (abortCtrl.signal.aborted) return;

    // Verifying SHA-256 stage
    pushProgress('verifying', 96, totalBytes, totalBytes, 0);
    await new Promise((r) => window.setTimeout(r, 180));
    if (abortCtrl.signal.aborted) return;

    if (item.type === 'web') {
      pushProgress('extracting', 98, totalBytes, totalBytes, 0);
      await new Promise((r) => window.setTimeout(r, 180));
      if (abortCtrl.signal.aborted) return;
    }

    const installed: WallpaperItem = {
      id: item.id,
      storeId: item.id,
      version: item.version ?? 1,
      sha256: item.sha256,
      title: item.title,
      description: item.description,
      author: item.author,
      type: item.type,
      category: item.category,
      tags: item.tags ?? [],
      resolution: item.resolution,
      fileSize: totalBytes,
      localPath: `${this.mockState.appInfo.dataDir}\\wallpapers\\${item.id}\\${item.fileName}`,
      entryFile: item.type === 'web' ? 'index.html' : undefined,
      thumbnailUrl: thumbUrl,
      source: 'store',
      favorite: false,
      createdAt: item.createdAt || new Date().toISOString(),
    };

    const existingIdx = this.mockState.library.findIndex(
      (w) => w.id === installed.id || w.storeId === installed.id
    );
    if (existingIdx >= 0) {
      this.mockState.library[existingIdx] = {
        ...installed,
        favorite: this.mockState.library[existingIdx].favorite,
      };
    } else {
      this.mockState.library = [installed, ...this.mockState.library];
    }

    if (autoApplyMonitorId) {
      this.recordMockUse(installed.id);
      pushProgress('applying', 99, totalBytes, totalBytes, 0);
      this.mockState.monitors = this.mockState.monitors.map((m) =>
        autoApplyMonitorId === 'all' || m.id === autoApplyMonitorId
          ? { ...m, activeWallpaperId: installed.id }
          : m
      );
    }

    this.mockAbortFlags.delete(item.id);
    pushProgress('completed', 100, totalBytes, totalBytes, 0);
    this.persistMockState();
    this.emit('downloadComplete', {
      id: item.id,
      wallpaperId: item.id,
      item: structuredClone(installed),
      library: structuredClone(this.mockState.library),
      monitors: structuredClone(this.mockState.monitors),
    });
    this.emit('libraryChanged', { library: structuredClone(this.mockState.library) });
  }
}

export const bridge = new WallpaperBridge();
