import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { StoreCategory, StoreMode, StoreSortMode, StoreWallpaperItem } from '../types';
import { STORE_CATEGORIES, getCategoryLabel, isDynamicItem } from '../utils/format';

import { activeRoute, lastCatalog, official, remember, syncCatalog, WORKERS_STORE, type Catalog } from './storeRoutes';
export const OFFICIAL_CLOUD_STORE_URL = WORKERS_STORE;
const EMPTY_ITEMS: StoreWallpaperItem[] = [];
let warmed: { time:number; result:Promise<Catalog|null>; ctrl:AbortController } | undefined;
export function warmStoreList(base: string) {
  const configured=base.replace(/\/+$/,'');
  if (!official(configured) || warmed) return;
  const ctrl=new AbortController();
  const timeout=window.setTimeout(()=>ctrl.abort(),12000);
  const result=syncCatalog(configured,ctrl.signal).then(catalog=>{
    // Save a complete preload even when the user leaves the app before opening Discover.
    if (warmed?.ctrl===ctrl && !ctrl.signal.aborted) remember(catalog);
    return catalog;
  }).catch(()=>null).finally(()=>window.clearTimeout(timeout));
  warmed={time:Date.now(),result,ctrl};
}

export type DiscoverKindFilter = 'all' | 'dynamic' | 'static';

export { isDynamicItem };

export function resolveEndpoint(_storeMode: StoreMode, storeBaseUrl: string) {
  const cleaned = (storeBaseUrl || '').trim().replace(/\/+$/, '');
  if (!cleaned) return OFFICIAL_CLOUD_STORE_URL;
  return cleaned;
}

function sortItems(list: StoreWallpaperItem[], sort: StoreSortMode) {
  const s = [...list];
  if (sort === 'popular') s.sort((a, b) => (b.downloads ?? 0) - (a.downloads ?? 0));
  else if (sort === 'size_asc') s.sort((a, b) => (a.fileSize ?? 0) - (b.fileSize ?? 0));
  else if (sort === 'size_desc') s.sort((a, b) => (b.fileSize ?? 0) - (a.fileSize ?? 0));
  else s.sort((a, b) => (b.createdAt || '').localeCompare(a.createdAt || ''));
  return s;
}

function filterItems(
  pool: StoreWallpaperItem[],
  category: string,
  kind: DiscoverKindFilter,
  query: string,
  sort: StoreSortMode
) {
  const q = query.trim().toLowerCase();
  return sortItems(
    pool.filter((it) => {
      if (category !== 'all' && it.category !== category) return false;
      if (kind === 'dynamic' && !isDynamicItem(it)) return false;
      if (kind === 'static' && isDynamicItem(it)) return false;
      if (!q) return true;
      return (
        it.title.toLowerCase().includes(q) ||
        it.description.toLowerCase().includes(q) ||
        it.author.toLowerCase().includes(q) ||
        it.tags.some((t) => t.toLowerCase().includes(q)) ||
        getCategoryLabel(it.category).includes(q)
      );
    }),
    sort
  );
}

export function useStoreCatalog(opts: {
  storeMode: StoreMode;
  storeBaseUrl: string;
  category: string;
  kind: DiscoverKindFilter;
  sort: StoreSortMode;
  query: string;
}) {
  const { storeMode, storeBaseUrl, category, kind, sort, query } = opts;
  const configured = useMemo(() => resolveEndpoint(storeMode, storeBaseUrl), [storeMode, storeBaseUrl]);

  const [endpoint,setEndpoint]=useState(()=>activeRoute(configured));
  const [offlineAt,setOfflineAt]=useState(0);
  const [debounced, setDebounced] = useState(query.trim());
  useEffect(() => {
    const t = window.setTimeout(() => setDebounced(query.trim()), 200);
    return () => window.clearTimeout(t);
  }, [query]);

  const [categories, setCategories] = useState<StoreCategory[]>(STORE_CATEGORIES);
  const [cloudPool, setCloudPool] = useState<StoreWallpaperItem[] | null>(null);
  const [cloudOnline, setCloudOnline] = useState(false);
  const [loading, setLoading] = useState(false);

  const currentRequest = useRef<AbortController | null>(null);
  const [error, setError] = useState<string | null>(null);

  const fetchCloud = useCallback(async (initial = false) => {
    currentRequest.current?.abort();
    const ctrl = new AbortController();
    currentRequest.current = ctrl;
    setLoading(true);
    setError(null);
    const timeout = window.setTimeout(() => ctrl.abort(), 15000);
    try {
      const preload=initial && official(configured) && warmed && Date.now()-warmed.time<12000 ? warmed : undefined;
      if (preload) {
        warmed=undefined;
        ctrl.signal.addEventListener('abort',()=>preload.ctrl.abort(),{once:true});
      }
      const early=await preload?.result;
      if (ctrl.signal.aborted) throw Error('Cancelled');
      const result=early ?? await syncCatalog(configured,ctrl.signal);
      if (currentRequest.current !== ctrl || ctrl.signal.aborted) return;
      remember(result);
      setEndpoint(result.base);
      setCloudPool(result.items);
      setCloudOnline(true);
      setOfflineAt(0);
      setCategories(result.groups);
    } catch {
      if (currentRequest.current !== ctrl) return;
      const stored=official(configured) ? lastCatalog() : null;
      setCloudOnline(false);
      setCloudPool(stored?.items ?? null);
      setCategories(stored?.groups ?? STORE_CATEGORIES);
      setOfflineAt(stored?.time ?? 0);
      if (stored) setEndpoint(stored.base);
      else setError('无法连接云端库，请检查网络后重试。');
    } finally {
      window.clearTimeout(timeout);
      if (currentRequest.current === ctrl) setLoading(false);
    }
  }, [configured]);

  useEffect(() => {
    const stored=official(configured)?lastCatalog():null;
    setCloudPool(stored?.items??null);
    setCategories(stored?.groups??STORE_CATEGORIES);
    setEndpoint(stored?.base??activeRoute(configured));
    setOfflineAt(stored?.time??0);
    setCloudOnline(false);
    void fetchCloud(true);
    return () => {
      currentRequest.current?.abort();
      currentRequest.current = null;
    };
  }, [fetchCloud,configured]);

  const activePool = cloudPool ?? EMPTY_ITEMS;

  const items = useMemo(
    () => filterItems(activePool, category, kind, debounced, sort),
    [activePool, category, kind, debounced, sort]
  );

  const featured = useMemo(() => {
    const list = [...activePool];
    list.sort(
      (a, b) =>
        Number(Boolean(b.featured)) - Number(Boolean(a.featured)) ||
        (b.downloads ?? 0) - (a.downloads ?? 0) ||
        (b.createdAt || '').localeCompare(a.createdAt || '')
    );
    return list.slice(0, 5);
  }, [activePool]);

  return {
    endpoint,
    items,
    total: items.length,
    featured,
    categories,
    loading,
    loadingMore: false,
    hasMore: false,
    error,
    cloudOnline,
    offlineAt,
    reload: () => fetchCloud(false),
    loadMore: async () => {},
    searching: Boolean(debounced),
  };
}
