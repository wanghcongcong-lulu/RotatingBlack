import type { StoreCatalogResponse, StoreCategory, StoreWallpaperItem } from '../types';
import { STORE_CATEGORIES } from '../utils/format';

export const WORKERS_STORE = 'https://rotating-black-store.macdock-cc.workers.dev';
export const PAGES_STORE = 'https://rotating-black.pages.dev';
export const official = (base: string) => base === WORKERS_STORE || base === PAGES_STORE;
export const alternate = (base: string) => base === PAGES_STORE ? WORKERS_STORE : PAGES_STORE;
const cacheKey = 'rb.official-catalog.v2';
const routeKey = 'rb.official-route.v1';
const MAX_CACHE = 3_000_000;
export type Catalog = { base:string; items:StoreWallpaperItem[]; groups:StoreCategory[]; time:number };
let fastest = PAGES_STORE;
try { if (localStorage.getItem(routeKey) === WORKERS_STORE) fastest = WORKERS_STORE; } catch { /* private browsing */ }
export const activeRoute = (configured:string) => official(configured.replace(/\/+$/, '')) ? fastest : configured;

function normalize(item:StoreWallpaperItem, strict:boolean) {
  if (!item || typeof item.id !== 'string' || !item.id || typeof item.title !== 'string' ||
      !['image','web','video'].includes(item.type) || typeof item.downloadUrl !== 'string') throw Error('Bad item');
  if (strict && (!/^[a-zA-Z0-9][a-zA-Z0-9._-]{0,119}$/.test(item.id) ||
    item.downloadUrl !== '/api/download/'+item.id ||
    (item.thumbnailUrl && item.thumbnailUrl !== '/api/thumb/'+item.id) ||
    (item.previewUrl && item.previewUrl !== '/api/preview/'+item.id) ||
    (item.sha256 && !/^[a-f0-9]{64}$/i.test(item.sha256)))) throw Error('Invalid public route');
  return {...item, description:String(item.description||''),author:String(item.author||''),
    category:String(item.category||'abstract'),createdAt:String(item.createdAt||''),
    thumbnailUrl:String(item.thumbnailUrl||''),fileName:String(item.fileName||''),
    tags:Array.isArray(item.tags)?item.tags.filter(t=>typeof t==='string'):[]};
}
function groups(raw?: StoreCategory[]) {
  const valid = Array.isArray(raw) && raw.length && raw.every(g=>typeof g?.id==='string' && typeof g.name==='string') ? raw : STORE_CATEGORIES;
  return valid.some(g=>g.id==='anime') ? valid.map(g=>g.id==='anime'?{...g,name:'动漫'}:g) : [...valid,{id:'anime',name:'动漫'}];
}
export function lastCatalog():Catalog|null {
  try {
    const raw=localStorage.getItem(cacheKey);
    if (!raw || raw.length>MAX_CACHE) return null;
    const c=JSON.parse(raw) as Catalog;
    if (!official(c.base) || !Number.isSafeInteger(c.time) || c.time>Date.now()+300000 ||
        Date.now()-c.time>7*86400000 || !Array.isArray(c.items) || !c.items.length || c.items.length>6000) return null;
    return {base:c.base,time:c.time,groups:groups(c.groups),items:c.items.map(i=>normalize(i,true))};
  } catch {return null;}
}
export function remember(c:Catalog) {
  if (!official(c.base)) return;
  fastest=c.base;
  try {
    localStorage.setItem(routeKey,c.base);
    const raw=JSON.stringify(c);
    if (!c.items.length || raw.length>MAX_CACHE) localStorage.removeItem(cacheKey);
    else localStorage.setItem(cacheKey,raw);
  } catch {try{localStorage.removeItem(cacheKey);}catch{/* storage disabled */}}
}
async function loadCatalog(base:string,signal:AbortSignal):Promise<Catalog> {
  const entries=new Map<string,StoreWallpaperItem>();
  let categories=groups();
  const limit=official(base)?200:100;
  for(let page=1;page<=60;++page){
    const res=await fetch(base+'/api/wallpapers?limit='+limit+'&sort=popular&page='+page,
      {cache:'no-store',credentials:'omit',redirect:official(base)?'error':'follow',signal});
    if (!res.ok) throw Error('HTTP '+res.status);
    const data=await res.json() as StoreCatalogResponse;
    if (!Array.isArray(data.items) || data.items.length>limit || (data.page!=null && data.page!==page)) throw Error('Bad page');
    if (page===1) categories=groups(data.categories);
    const before=entries.size;
    for (const item of data.items) {
      const it=normalize(item,official(base));
      entries.set(it.id,it);
    }
    if (!(data.hasMore ?? page<(data.totalPages??1))) {
      if (official(base) && data.total!=null && data.total!==entries.size) throw Error('Incomplete catalog');
      return {base,items:[...entries.values()],groups:categories,time:Date.now()};
    }
    if (entries.size===before) break;
  }
  throw Error('Invalid pagination');
}
// Race complete, validated lists. Fast successes consume a single request.
// No page mixing between origins, no duplicate wallpaper transfers.
export async function syncCatalog(configured:string, signal:AbortSignal) {
  if (!official(configured)) return loadCatalog(configured,signal);
  if (signal.aborted) throw signal.reason;
  const primary=fastest;
  const ctrl=new AbortController();
  let trigger!:()=>void;
  const startSecond=new Promise<void>(resolve=>{trigger=resolve;});
  const timer=window.setTimeout(trigger,320);
  const stop=()=>{ctrl.abort();window.clearTimeout(timer);trigger();};
  signal.addEventListener('abort',stop,{once:true});
  try {
    return await Promise.any([
      loadCatalog(primary,ctrl.signal).catch(e=>{trigger();throw e;}),
      startSecond.then(()=>{if(ctrl.signal.aborted) throw ctrl.signal.reason;return loadCatalog(alternate(primary),ctrl.signal);})
    ]);
  } finally {stop();signal.removeEventListener('abort',stop);}
}

