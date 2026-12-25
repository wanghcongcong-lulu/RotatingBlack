import { activeRoute, official } from './storeRoutes';
import React, { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState } from 'react';
import { useUpdates } from './useUpdates';
import { bridge } from '../bridge';
import type {
  AppInfo,
  AppSettings,
  DownloadProgressPayload,
  DownloadTask,
  MonitorInfo,
  NavPage,
  PlaylistsMap,
  RemovalRequest,
  StoreWallpaperItem,
  ToastItem,
  ToastPayload,
  WallpaperItem,
  WindowActionType,
} from '../types';
import { resolveStoreUrl, getTypeShortLabel } from '../utils/format';
import { setRefractionEnabled } from './liquid';

export const OFFICIAL_STORE_URL = 'https://rotating-black-store.macdock-cc.workers.dev';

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
  onboardingComplete: true,
  theme: 'dark',
  storeBaseUrl: OFFICIAL_STORE_URL,
  storeMode: 'cloud',
};

const DEFAULT_APP_INFO: AppInfo = {
  version: '1.7.6',
  osBuild: 'Windows 11',
  desktopMode: '检测中…',
  dataDir: '正在读取…',
  activeRenderers: [],
};

export const ACCENTS = [
  { id: 'mono', name: '极简黑白', color: '#ffffff' },
];

function normalizeSettings(incoming?: Partial<AppSettings>): AppSettings {
  const merged: AppSettings = { ...DEFAULT_SETTINGS, ...(incoming ?? {}) };
  const url = (merged.storeBaseUrl || '').trim();
  if (!url) merged.storeBaseUrl = OFFICIAL_STORE_URL;
  if (!merged.storeMode) merged.storeMode = 'cloud';
  return merged;
}

const errMsg = (e: unknown) => (e instanceof Error ? e.message : String(e));

export const BUSY_STATUSES = new Set(['queued', 'downloading', 'verifying', 'extracting', 'applying']);

function readPref<T>(key: string, fallback: T): T {
  try {
    const v = localStorage.getItem(key);
    return v === null ? fallback : (JSON.parse(v) as T);
  } catch {
    return fallback;
  }
}

function useAppState() {
  const [page, setPage] = useState<NavPage>('discover');
  const [search, setSearch] = useState('');
  const [monitors, setMonitors] = useState<MonitorInfo[]>([]);
  const [library, setLibrary] = useState<WallpaperItem[]>([]);
  const [recentIds, setRecentIds] = useState<string[]>([]);
  const [removalItems, setRemovalItems] = useState<WallpaperItem[]>([]);
  const [settings, setSettings] = useState<AppSettings>(DEFAULT_SETTINGS);
  const [playlists, setPlaylists] = useState<PlaylistsMap>({});
  const [appInfo, setAppInfo] = useState<AppInfo>(DEFAULT_APP_INFO);
  const [pausedAll, setPausedAll] = useState(false);
  const [ready, setReady] = useState(false);
  const [guideOpen, setGuideOpen] = useState(false);
  const [targetMonitorId, setTargetMonitorId] = useState<string>('all');
  const [downloads, setDownloads] = useState<Record<string, DownloadProgressPayload>>({});
  const [downloadTasks, setDownloadTasks] = useState<DownloadTask[]>([]);
  const [toasts, setToasts] = useState<ToastItem[]>([]);
  const [importOpen, setImportOpen] = useState(false);
  const [storeDetail, setStoreDetail] = useState<StoreWallpaperItem | null>(null);
  const [libraryDetail, setLibraryDetail] = useState<WallpaperItem | null>(null);

  // local-only UI preferences
  const [accent, setAccentState] = useState<string>(() => readPref('wcc.accent', ACCENTS[0].color));
  const [perfMode, setPerfModeState] = useState<boolean>(() => readPref('wcc.perf', false));
  const [sidebarCollapsed, setSidebarCollapsed] = useState<boolean>(() => readPref('wcc.sidebar', false));

  const toastSeq = useRef(0);
  const confirmed = useRef(settings);
  const writes = useRef<Partial<AppSettings>[]>([]);
  const closeWhenSaved = useRef(false);
  const requested = useRef(new Set<string>());
  const syncSettings = useCallback((base: AppSettings) => {
    confirmed.current = base;
    setSettings(normalizeSettings(Object.assign({}, base, ...writes.current)));
  }, []);

  const pushToast = useCallback((level: ToastPayload['level'], message: string) => {
    const id = `t${++toastSeq.current}`;
    setToasts((prev) => [...prev.slice(-2), { id, level, message }]);
    window.setTimeout(() => setToasts((prev) => prev.filter((t) => t.id !== id)), 3400);
  }, []);
  const updates = useUpdates(ready ? appInfo.version : '', pushToast);
  const dismissToast = useCallback((id: string) => setToasts((p) => p.filter((t) => t.id !== id)), []);

  /* ---------- preferences side effects */
  useEffect(() => {
    const root = document.documentElement;
    const theme = settings.theme === 'light' ? 'light' : 'dark';
    root.setAttribute('data-theme', theme);
    root.classList.toggle('dark', theme === 'dark');
    root.toggleAttribute('data-native', bridge.nativeMode);
    root.style.removeProperty('--accent');
  }, [settings.theme]);

  useEffect(() => {
    try { localStorage.removeItem('wcc.accent'); } catch { /* optional preference */ }
  }, [accent]);

  useEffect(() => {
    setRefractionEnabled(!perfMode);
    document.documentElement.toggleAttribute('data-perf', perfMode);
    try { localStorage.setItem('wcc.perf', JSON.stringify(perfMode)); } catch { /* optional preference */ }
  }, [perfMode]);

  useEffect(() => {
    try { localStorage.setItem('wcc.sidebar', JSON.stringify(sidebarCollapsed)); } catch { /* optional preference */ }
  }, [sidebarCollapsed]);

  /* ---------- init + events */
  useEffect(() => {
    let mounted = true;
    const removeProgress = (key: string) =>
      setDownloads((prev) => {
        if (!(key in prev)) return prev;
        const next = { ...prev };
        delete next[key];
        return next;
      });

    (async () => {
      try {
        const init = await bridge.getInitState();
        if (!mounted) return;
        const monList = Array.isArray(init.monitors) ? init.monitors : [];
        setMonitors(monList);
        setLibrary(Array.isArray(init.library) ? init.library : []);
        setRecentIds(init.recentWallpaperIds ?? [...new Set(monList.flatMap(m => m.activeWallpaperId ? [m.activeWallpaperId] : []))]);
        syncSettings(normalizeSettings(init.settings));
        // The native profile owns this decision. An older engine or a failed init
        // must not start a tour over an existing user's library.
        setGuideOpen(init.settings?.onboardingComplete === false);
        setPlaylists(init.playlists ?? {});
        setAppInfo({ ...DEFAULT_APP_INFO, ...(init.appInfo ?? {}) });
        setPausedAll(Boolean(init.pausedAll ?? init.appInfo?.pausedAll));
        const primary = monList.find((m) => m.isPrimary) ?? monList[0];
        if (primary) setTargetMonitorId(monList.length > 1 ? 'all' : primary.id);
        if ((init.library ?? []).length > 0) setPage('library');
        if (Array.isArray(init.downloadTasks)) setDownloadTasks(init.downloadTasks);
        else try {
          const t = await bridge.getDownloadTasks();
          if (mounted && Array.isArray(t?.tasks)) setDownloadTasks(t.tasks);
        } catch {
          /* optional */
        }
      } catch (err) {
        if (mounted) pushToast('error', `初始化引擎状态失败：${errMsg(err)}`);
      } finally {
        if (mounted) setReady(true);
      }
    })();

    const unsubs = [
      bridge.on('downloadProgress', (p) => {
        const key = p.wallpaperId || p.id;
        if (!key) return;
        const st = p.status ?? p.stage;
        if (st === 'cancelled' || st === 'failed' || st === 'completed') removeProgress(key);
        else setDownloads((prev) => ({ ...prev, [key]: { ...p, id: key, wallpaperId: key } }));
      }),
      bridge.on('downloadComplete', (p) => {
        const key = p.wallpaperId || p.id;
        removeProgress(key);
        if (Array.isArray(p.library)) setLibrary(p.library);
        else if (p.item)
          setLibrary((prev) =>
            prev.some((w) => w.id === p.item.id) ? prev.map((w) => (w.id === p.item.id ? p.item : w)) : [p.item, ...prev]
          );
        if (Array.isArray(p.monitors)) setMonitors(p.monitors);
        pushToast('success', `「${p.item?.title || key}」已下载完成`);
      }),
      bridge.on('downloadError', (p) => {
        removeProgress(p.wallpaperId || p.id);
        pushToast('error', `下载失败${p.errorCode ? `（${p.errorCode}）` : ''}：${p.error || '未知错误'}`);
      }),
      bridge.on('downloadTasksChanged', (p) => {
        if (!Array.isArray(p.tasks)) return;
        setDownloadTasks(p.tasks);
        for (const t of p.tasks) if (!BUSY_STATUSES.has(t.status)) removeProgress(t.wallpaperId);
      }),
      bridge.on('stateChanged', (p) => {
        if (Array.isArray(p.recentWallpaperIds)) setRecentIds(p.recentWallpaperIds);
        if (Array.isArray(p.monitors)) setMonitors(p.monitors);
        if (typeof p.pausedAll === 'boolean') setPausedAll(p.pausedAll);
        if (p.appInfo) setAppInfo((prev) => ({ ...prev, ...p.appInfo }));
        if (p.settings) syncSettings(normalizeSettings({ ...confirmed.current, ...p.settings }));
        if (p.playlists) setPlaylists(p.playlists);
      }),
      bridge.on('libraryChanged', (p) => Array.isArray(p.library) && setLibrary(p.library)),
      bridge.on('toast', (p) => pushToast(p.level || 'info', p.message)),
    ];
    return () => {
      mounted = false;
      unsubs.forEach((u) => u());
    };
  }, [pushToast, syncSettings]);

  useEffect(() => {
    if (targetMonitorId !== 'all' && monitors.length && !monitors.some(m => m.id === targetMonitorId)) {
      setTargetMonitorId((monitors.find(m => m.isPrimary) ?? monitors[0]).id);
      pushToast('warning', '目标屏幕已断开，已切换到主显示器');
    }
  }, [monitors, targetMonitorId, pushToast]);

  /* ---------- derived */
  const libraryMap = useMemo(() => {
    const m = new Map<string, WallpaperItem>();
    library.forEach((w) => {
      m.set(w.id, w);
      if (w.storeId) m.set(w.storeId, w);
    });
    return m;
  }, [library]);

  const favorites = useMemo(() => library.filter(w => w.favorite), [library]);
  const recent = useMemo(() => recentIds.flatMap(id => {
    const item = libraryMap.get(id);
    return item ? [item] : [];
  }), [recentIds, libraryMap]);

  const activeCount = useMemo(() => monitors.filter((m) => m.activeWallpaperId).length, [monitors]);

  /** Wallpaper shown in the ambient backdrop & now-playing card */
  const nowPlaying = useMemo(() => {
    const target = targetMonitorId !== 'all' ? monitors.find((m) => m.id === targetMonitorId) : undefined;
    const mon = target?.activeWallpaperId ? target : monitors.find((m) => m.isPrimary && m.activeWallpaperId) ?? monitors.find((m) => m.activeWallpaperId);
    const wp = mon?.activeWallpaperId ? libraryMap.get(mon.activeWallpaperId) : undefined;
    return mon && wp ? { monitor: mon, wallpaper: wp } : null;
  }, [monitors, targetMonitorId, libraryMap]);

  const taskMap = useMemo(() => {
    const m = new Map<string, DownloadTask>();
    downloadTasks.forEach((t) => m.set(t.wallpaperId, t));
    return m;
  }, [downloadTasks]);

  const downloadStats = useMemo(() => {
    const busy = downloadTasks.filter((t) => BUSY_STATUSES.has(t.status));
    const progressEntries = Object.values(downloads);
    const failed = downloadTasks.filter((t) => t.status === 'failed').length;
    const active = Math.max(busy.length, progressEntries.length);
    const src = busy.length ? busy.map((t) => downloads[t.wallpaperId]?.percent ?? t.percent ?? 0) : progressEntries.map((p) => p.percent || 0);
    const avg = src.length ? Math.round(src.reduce((a, b) => a + b, 0) / src.length) : 0;
    return { active, failed, avg, total: downloadTasks.length };
  }, [downloadTasks, downloads]);

  const noticeAt = useRef(-Infinity);
  const noticeTimer = useRef<number>();
  const downloadNotice = useCallback(() => {
    if ( !official(settings.storeBaseUrl.replace(/\/+$/, '')) ||
        performance.now() - noticeAt.current < 15000) return;
    noticeAt.current = performance.now();
    const id = 'cloud-download';
    setToasts(prev => [...prev.filter(t => t.id !== id).slice(-2), {
      id, level: 'info', message: '壁纸正通过 Cloudflare 下载，部分网络可能较慢。你可以继续浏览，在「下载管理」查看进度。'
    }]);
    window.clearTimeout(noticeTimer.current);
    noticeTimer.current = window.setTimeout(() => dismissToast(id), 5000);
  }, [settings.storeBaseUrl, dismissToast]);
  useEffect(() => {
    if (!downloadStats.active) dismissToast('cloud-download');
  }, [downloadStats.active, dismissToast]);
  useEffect(() => () => window.clearTimeout(noticeTimer.current), []);

  const playlistMonitorId = useMemo(() => {
    const pref = targetMonitorId !== 'all' ? playlists[targetMonitorId] : undefined;
    if (pref && pref.wallpaperIds.length) return pref.monitorId;
    return Object.values(playlists).find((p) => p.wallpaperIds.length > 0)?.monitorId ?? null;
  }, [playlists, targetMonitorId]);

  const thumbUrl = useCallback(
    (url?: string) => (url ? resolveStoreUrl(url, settings.storeBaseUrl) : ''),
    [settings.storeBaseUrl]
  );

  const monitorLabel = useCallback(
    (id: string) => {
      if (id === 'all') return '全部屏幕';
      const idx = monitors.findIndex((m) => m.id === id);
      const m = monitors[idx];
      if (!m) return id;
      return m.isPrimary ? '主显示器' : `显示器 ${idx + 1}`;
    },
    [monitors]
  );

  /* ---------- actions */
  const saveSettings = useCallback(
    async (patch: Partial<AppSettings>) => {
      const queue = writes.current;
      // Leave the in-flight patch immutable and collapse subsequent slider changes.
      if (queue.length > 1) Object.assign(queue[1], patch);
      else queue.push({ ...patch });
      syncSettings(confirmed.current);
      if (queue.length > 1) return;
      // Only the acknowledged patch is removed. Later edits remain visible during IPC.
      while (queue.length) {
        let base = confirmed.current;
        try {
          const res = await bridge.saveSettings(queue[0]);
          base = normalizeSettings(res.settings);
        } catch (err) {
          base = confirmed.current;
          closeWhenSaved.current = false;
          pushToast('error', '保存设置失败：' + errMsg(err));
        } finally {
          queue.shift();
          syncSettings(base);
        }
      }
      if (closeWhenSaved.current) {
        closeWhenSaved.current = false;
        void bridge.windowAction('close').catch(() => {});
      }
    },
    [pushToast, syncSettings]
  );

  const windowAction = useCallback((a: WindowActionType) => {
    if (a === 'close' && writes.current.length) {
      closeWhenSaved.current = true;
      return;
    }
    void bridge.windowAction(a).catch(() => {});
  }, []);

  const applyWallpaper = useCallback(
    async (wallpaperId: string, monitorId: string = targetMonitorId) => {
      try {
        const res = await bridge.applyWallpaper(wallpaperId, monitorId);
        if (Array.isArray(res.monitors)) setMonitors(res.monitors);
        if (res.appInfo) setAppInfo((p) => ({ ...p, ...res.appInfo }));
        const wp = libraryMap.get(wallpaperId);
        const targets = res.monitors?.filter(m => monitorId === 'all' || m.id === monitorId);
        const applied = targets?.length && targets.every(m => m.activeWallpaperId === wallpaperId);
        pushToast(applied ? 'success' : 'info', `${applied ? '已应用' : '正在应用'}${wp ? `「${wp.title}」` : '壁纸'} · ${monitorLabel(monitorId)}`);
      } catch (err) {
        pushToast('error', `应用壁纸失败：${errMsg(err)}`);
      }
    },
    [targetMonitorId, libraryMap, monitorLabel, pushToast]
  );

  const stopWallpaper = useCallback(
    async (monitorId: string) => {
      try {
        const res = await bridge.stopWallpaper(monitorId);
        if (Array.isArray(res.monitors)) setMonitors(res.monitors);
        if (res.appInfo) setAppInfo((p) => ({ ...p, ...res.appInfo }));
        pushToast('info', monitorId === 'all' ? '已停止全部屏幕的壁纸' : `已停止 ${monitorLabel(monitorId)} 的壁纸`);
      } catch (err) {
        pushToast('error', `停止壁纸失败：${errMsg(err)}`);
      }
    },
    [monitorLabel, pushToast]
  );

  const togglePauseAll = useCallback(async () => {
    const next = !pausedAll;
    try {
      const res = await bridge.pauseAll(next);
      setPausedAll(Boolean(res.pausedAll));
      if (Array.isArray(res.monitors)) setMonitors(res.monitors);
      if (res.appInfo) setAppInfo((p) => ({ ...p, ...res.appInfo }));
    } catch (err) {
      pushToast('error', `切换暂停失败：${errMsg(err)}`);
    }
  }, [pausedAll, pushToast]);

  const toggleFavorite = useCallback(
    async (wallpaperId: string) => {
      try {
        const res = await bridge.toggleFavorite(wallpaperId);
        if (Array.isArray(res.library)) setLibrary(res.library);
        setLibraryDetail((d) => (d && d.id === wallpaperId ? res.library.find((w: WallpaperItem) => w.id === wallpaperId) ?? d : d));
      } catch (err) {
        pushToast('error', `收藏失败：${errMsg(err)}`);
      }
    },
    [pushToast]
  );

  const removeWallpapers = useCallback(async (request: RemovalRequest) => {
    const res = await bridge.removeWallpapers(request);
    setLibrary(res.library);
    setLibraryDetail(current => current && res.removedIds.includes(current.id) ? null : current);
    setMonitors(res.monitors);
    setPlaylists(res.playlists);
    setRecentIds(res.recentWallpaperIds);
    setAppInfo(res.appInfo);
    setDownloadTasks(res.tasks);
    setDownloads(prev => {
      const next = { ...prev };
      for (const id of res.removedIds) delete next[id];
      return next;
    });
    return res;
  }, []);

  const clearRecent = useCallback(async () => {
    try {
      const res = await bridge.clearRecent();
      setRecentIds(res.recentWallpaperIds);
      pushToast('success', '已清空使用记录');
    } catch (err) {
      pushToast('error', `清空失败：${errMsg(err)}`);
    }
  }, [pushToast]);

  const savePlaylist = useCallback(
    async (cfg: { monitorId: string; currentIndex?: number; enabled: boolean; intervalMinutes: number; shuffle: boolean; wallpaperIds: string[] }) => {
      try {
        const res = await bridge.savePlaylist(cfg);
        if (res.playlists) setPlaylists(res.playlists);
        return true;
      } catch (err) {
        pushToast('error', `保存轮播失败：${errMsg(err)}`);
        return false;
      }
    },
    [pushToast]
  );

  const addToPlaylist = useCallback(
    async (wallpaperId: string, monitorId: string) => {
      const ids = monitorId === 'all' ? monitors.map((m) => m.id) : [monitorId];
      let added = 0;
      for (const mid of ids) {
        const ex = playlists[mid] ?? { monitorId: mid, enabled: false, intervalMinutes: 15, shuffle: false, wallpaperIds: [], currentIndex: 0 };
        if (ex.wallpaperIds.includes(wallpaperId)) continue;
        if (!await savePlaylist({ ...ex, monitorId: mid, wallpaperIds: [...ex.wallpaperIds, wallpaperId] })) return;
        added++;
      }
      pushToast(added ? 'success' : 'info', added ? `已加入 ${monitorLabel(monitorId)} 的轮播` : '已在轮播列表中');
    },
    [monitors, playlists, savePlaylist, monitorLabel, pushToast]
  );

  const nextPlaylist = useCallback(
    async (monitorId: string) => {
      try {
        const res = await bridge.nextPlaylistWallpaper(monitorId);
        if (Array.isArray(res.monitors)) setMonitors(res.monitors);
        if (!res.wallpaperId) pushToast('warning', '轮播列表为空');
      } catch (err) {
        pushToast('error', `切换失败：${errMsg(err)}`);
      }
    },
    [pushToast]
  );

  const downloadWallpaper = useCallback(
    async (item: StoreWallpaperItem, autoApplyMonitorId?: string) => {
      if (requested.current.has(item.id) || BUSY_STATUSES.has(taskMap.get(item.id)?.status ?? '')) return;
      requested.current.add(item.id);
      setDownloads((prev) => ({
        ...prev,
        [item.id]: { id: item.id, wallpaperId: item.id, receivedBytes: 0, totalBytes: item.fileSize || 0, percent: 1, stage: 'downloading', status: 'downloading' },
      }));
      try {
        const route=activeRoute(settings.storeBaseUrl);
        await bridge.downloadWallpaper(item, autoApplyMonitorId, undefined, route);
        downloadNotice();
      } catch (err) {
        setDownloads((prev) => {
          const n = { ...prev };
          delete n[item.id];
          return n;
        });
        pushToast('error', `发起下载失败：${errMsg(err)}`);
      } finally {
        requested.current.delete(item.id);
      }
    },
    [pushToast, taskMap, settings.storeBaseUrl, downloadNotice]
  );

  const cancelDownload = useCallback(
    async (wallpaperId: string) => {
      try {
        const res = await bridge.cancelDownload(wallpaperId, false);
        setDownloads((prev) => {
          const n = { ...prev };
          delete n[wallpaperId];
          return n;
        });
        if (Array.isArray(res?.tasks)) setDownloadTasks(res.tasks);
      } catch (err) {
        pushToast('error', `取消失败：${errMsg(err)}`);
      }
    },
    [pushToast]
  );

  const retryDownload = useCallback(
    async (wallpaperId: string) => {
      try {
        const res = await bridge.retryDownload(wallpaperId);
        downloadNotice();
        if (Array.isArray(res?.tasks)) setDownloadTasks(res.tasks);
      } catch (err) {
        pushToast('error', `重试失败：${errMsg(err)}`);
      }
    },
    [pushToast, downloadNotice]
  );

  const refreshLibrary = useCallback(async () => {
    try {
      const r = await bridge.getLibrary();
      if (Array.isArray(r.library)) setLibrary(r.library);
    } catch {
      /* pushed via libraryChanged */
    }
  }, []);

  const openDataFolder = useCallback(async () => {
    try {
      await bridge.openDataFolder();
    } catch (err) {
      pushToast('error', `打开目录失败：${errMsg(err)}`);
    }
  }, [pushToast]);

  const navigate = useCallback((p: NavPage) => {
    setPage(p);
  }, []);

  const typeSub = useCallback((w: { type: WallpaperItem['type']; resolution?: string }) => `${getTypeShortLabel(w)} · ${w.resolution || ''}`, []);

  return {
    ready,
    updates,
    guideOpen,
    setGuideOpen,
    page,
    navigate,
    search,
    setSearch,
    monitors,
    library,
    libraryMap,
    favorites,
    recent,
    clearRecent,
    removalItems,
    setRemovalItems,
    settings,
    playlists,
    appInfo,
    pausedAll,
    targetMonitorId,
    setTargetMonitorId,
    downloads,
    downloadTasks,
    taskMap,
    downloadStats,
    toasts,
    dismissToast,
    pushToast,
    activeCount,
    nowPlaying,
    playlistMonitorId,
    thumbUrl,
    monitorLabel,
    typeSub,
    accent,
    setAccent: setAccentState,
    perfMode,
    setPerfMode: setPerfModeState,
    sidebarCollapsed,
    setSidebarCollapsed,
    importOpen,
    setImportOpen,
    storeDetail,
    setStoreDetail,
    libraryDetail,
    setLibraryDetail,
    saveSettings,
    windowAction,
    applyWallpaper,
    stopWallpaper,
    togglePauseAll,
    toggleFavorite,
    removeWallpapers,
    savePlaylist,
    addToPlaylist,
    nextPlaylist,
    downloadWallpaper,
    cancelDownload,
    retryDownload,
    refreshLibrary,
    openDataFolder,
    isNative: bridge.nativeMode,
  };
}

export type AppState = ReturnType<typeof useAppState>;
const Ctx = createContext<AppState | null>(null);

export const AppProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const state = useAppState();
  return <Ctx.Provider value={state}>{children}</Ctx.Provider>;
};

export function useApp(): AppState {
  const v = useContext(Ctx);
  if (!v) throw new Error('useApp must be used inside <AppProvider>');
  return v;
}
