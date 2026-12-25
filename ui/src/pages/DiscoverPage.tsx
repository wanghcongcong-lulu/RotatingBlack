import React, { useEffect, useMemo, useRef, useState } from 'react';
import { AnimatePresence, motion } from 'motion/react';
import {
  Sparkles,
  Cpu,
  Orbit,
  Leaf,
  CircleDot,
  Cat,
  LayoutGrid,
  Play,
  Info,
  Cloud,
  RefreshCw,
  SearchX,
  ArrowDownWideNarrow,
  Flame,
  Clock,
  Feather,
  Gem,
  Film,
  Image as ImageIcon,
  Check,
} from 'lucide-react';
import { useApp } from '../lib/AppContext';
import { usePreviewVideo } from '../lib/usePreviewVideo';
import { useStoreMedia } from '../lib/useStoreMedia';
import { useStoreCatalog, type DiscoverKindFilter } from '../lib/useStoreCatalog';
import { spring } from '../lib/motion';
import { Button, ChipGroup, Empty, Segmented, Select, Spinner, Thumb } from '../components/ui';
import { StoreCard, TypeIcon } from '../components/Cards';
import { StoreDetailModal } from '../components/DetailModals';
import type { StoreMode, StoreSortMode, StoreWallpaperItem } from '../types';
import { formatDownloads, getCategoryLabel, getTypeLabel } from '../utils/format';

const CAT_ICON: Record<string, React.ReactNode> = {
  all: <LayoutGrid size={14} />,
  abstract: <Sparkles size={14} />,
  cyber: <Cpu size={14} />,
  space: <Orbit size={14} />,
  nature: <Leaf size={14} />,
  minimal: <CircleDot size={14} />,
  anime: <Cat size={14} />,
};

export const DiscoverPage: React.FC<{ active?: boolean }> = ({ active = true }) => {
  const app = useApp();
  const storeMode = (app.settings.storeMode || 'cloud') as StoreMode;
  const [category, setCategory] = useState('all');
  const [kind, setKind] = useState<DiscoverKindFilter>('all');
  const [sort, setSort] = useState<StoreSortMode>('popular');

  const cat = useStoreCatalog({ storeMode, storeBaseUrl: app.settings.storeBaseUrl, category, kind, sort, query: app.search });
  const filtersActive = category !== 'all' || kind !== 'all' || cat.searching;

  const catItems = useMemo(
    () => cat.categories.map((c) => ({ value: c.id, label: c.name, icon: CAT_ICON[c.id] ?? <Sparkles size={14} /> })),
    [cat.categories]
  );

  return (
    <>
      <div className="page-head">
        <div>
          <h1>发现</h1>
          <p role="status">{cat.offlineAt ? (cat.loading ? '正在同步，先浏览上次保存的目录' : '当前显示 '+new Date(cat.offlineAt).toLocaleString('zh-CN')+' 的目录，联网后可刷新') : cat.error ?? '精选动态与静态壁纸，一键下载并应用'}</p>
        </div>
        <div className="page-head__actions">
          <span className="cloud-pill">
            <Cloud size={14} />
            <span>{cat.loading ? '正在同步…' : cat.cloudOnline ? '云端库已连接' : cat.offlineAt ? '离线目录' : '未连接'}</span>
          </span>
          <Button variant="glass" size="md" icon={<RefreshCw size={14} />} loading={cat.loading} onClick={() => void cat.reload()} aria-label="刷新云端库" title="刷新云端壁纸库" />
        </div>
      </div>

      {!filtersActive && cat.featured.length > 0 && <Hero items={cat.featured} baseUrl={cat.endpoint} active={active && !app.storeDetail && !app.downloadStats.active} />}

      <div className="toolbar toolbar--frameless">
        <ChipGroup items={catItems} value={category} onChange={setCategory} />
        <div className="toolbar__grow" />
        <div className="toolbar__group">
          {/* Keep the sliding highlight without compiling the WebGL lens before the first covers. */}
          <Segmented<DiscoverKindFilter>
            webgl={false}
            size="sm"
            value={kind}
            onChange={setKind}
            label="壁纸类型"
            items={[
              { value: 'all', label: '全部' },
              { value: 'dynamic', label: '动态壁纸', icon: <Film size={12} /> },
              { value: 'static', label: '静态壁纸', icon: <ImageIcon size={12} /> },
            ]}
          />
          <Select<StoreSortMode>
            value={sort}
            onChange={setSort}
            icon={<ArrowDownWideNarrow size={14} />}
            label="排序"
            width={180}
            items={[
              { value: 'popular', label: '最受欢迎', icon: <Flame size={14} /> },
              { value: 'latest', label: '最新上架', icon: <Clock size={14} /> },
              { value: 'size_asc', label: '轻量优先', icon: <Feather size={14} /> },
              { value: 'size_desc', label: '高清优先', icon: <Gem size={14} /> },
            ]}
          />
        </div>
      </div>

      {cat.loading && cat.items.length === 0 ? (
        <div className="empty">
          <Spinner size={28} />
          <p>正在连接官方云端库…</p>
        </div>
      ) : cat.error ? (
        <Empty icon={<Cloud size={28} />} title="云端库连接失败" desc="已下载的壁纸仍可在「我的壁纸」使用">
          <Button variant="glass" onClick={() => void cat.reload()}>重试</Button>
        </Empty>
      ) : cat.items.length === 0 && !filtersActive ? (
        <Empty icon={<SearchX size={28} />} title="云端库暂无壁纸" desc="请稍后刷新目录" />
      ) : cat.items.length === 0 ? (
        <Empty icon={<SearchX size={28} />} title="没有找到匹配的壁纸" desc="换个分类、类型，或者试试其他关键词">
          <Button
            variant="glass"
            onClick={() => {
              setCategory('all');
              setKind('all');
              app.setSearch('');
            }}
          >
            清除筛选
          </Button>
        </Empty>
      ) : (
        <>
          <div className="section-title">
            <h2>
              {cat.searching
                ? `“${app.search.trim()}” 的搜索结果`
                : kind === 'dynamic'
                  ? '精选动态壁纸'
                  : kind === 'static'
                    ? '精选静态壁纸'
                    : category === 'all'
                      ? '全部壁纸'
                      : getCategoryLabel(category)}
            </h2>
            <span>{cat.total} 款</span>
          </div>
          <StoreGrid items={cat.items} baseUrl={cat.endpoint} active={active}
            key={JSON.stringify([cat.endpoint, category, kind, sort, app.search.trim()])} />
        </>
      )}

      {active && <StoreDetailModal baseUrl={cat.endpoint} isPublic={!cat.cloudOnline} />}
    </>
  );
};

// Build the first screen immediately, then mount the next rows near the viewport.
// Counts, filtering and sorting always operate on the entire live catalog.
const StoreGrid: React.FC<{ items: StoreWallpaperItem[]; baseUrl: string; active: boolean }> = ({ items, baseUrl, active }) => {
  const [limit, setLimit] = useState(12);
  const marker = useRef<HTMLDivElement>(null);
  useEffect(() => {
    const el = marker.current;
    if (!el || !active) return;
    const observer = new IntersectionObserver(([entry]) => {
      if (entry.isIntersecting) {
        observer.disconnect();
        setLimit(prev => prev + 12);
      }
    }, { root: el.closest('.page-pane'), rootMargin: '0px 0px 650px' });
    observer.observe(el);
    return () => observer.disconnect();
  }, [active, limit, items.length]);
  return (
    <div className="store-grid">
      <motion.div className="grid" initial="initial" animate="animate">
        {items.slice(0, limit).map((it, idx) =>
          <StoreCard key={it.id} item={it} baseUrl={baseUrl} priority={idx < 6} />)}
      </motion.div>
      {limit < items.length && <div ref={marker} className="store-grid__more" aria-hidden="true" />}
    </div>
  );
};

/* ---------------------------------------------------------------- hero carousel */

const HERO_MS = 7000;

const Hero: React.FC<{ items: StoreWallpaperItem[]; baseUrl: string; active: boolean }> = ({ items, baseUrl, active }) => {
  const app = useApp();
  const [idx, setIdx] = useState(0);
  const [hover, setHover] = useState(false);
  const [visible, setVisible] = useState(false);
  const hero = useRef<HTMLDivElement>(null);
  useEffect(() => {
    const el = hero.current;
    if (!el) return;
    const observer = new IntersectionObserver(([entry]) => setVisible(entry.isIntersecting));
    observer.observe(el);
    return () => observer.disconnect();
  }, []);
  const item = items[idx % items.length];

  useEffect(() => {
    if (!active || !visible || hover || items.length < 2) return;
    const t = window.setTimeout(() => setIdx((i) => (i + 1) % items.length), HERO_MS);
    return () => window.clearTimeout(t);
  }, [idx, hover, active, visible, items.length]);

  const installed = app.libraryMap.get(item.id);
  const media = useStoreMedia(item, baseUrl, installed);
  const preview = item.type === 'video' && !app.perfMode ? media.preview : '';

  return (
    <div ref={hero} className="hero" onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}>
      <AnimatePresence initial={false}>
        <motion.div
          key={item.id}
          className="hero__slide"
          initial={{ opacity: 0, scale: 1.06 }}
          animate={{ opacity: 1, scale: 1 }}
          exit={{ opacity: 0 }}
          transition={{ duration: 1.1, ease: [0.22, 1, 0.36, 1] }}
        >
          <Thumb {...media.cover} priority id={item.id} title={item.title} />
          {active && visible && preview && <HeroVideo src={preview} onError={media.retryOnline} />}
        </motion.div>
      </AnimatePresence>
      <div className="hero__shade" />

      <AnimatePresence mode="wait">
        <motion.div
          key={item.id}
          className="hero__content"
          initial="hidden"
          animate="show"
          exit="hidden"
          variants={{ show: { transition: { staggerChildren: 0.06 } }, hidden: {} }}
        >
          {[
            <div key="e" className="hero__eyebrow">
              <Flame size={12} /> 本周精选 · {formatDownloads(item.downloads)} 次下载
            </div>,
            <h2 key="t" className="hero__title">
              {item.title}
            </h2>,
            <p key="d" className="hero__desc">
              {item.description}
            </p>,
            <div key="m" className="hero__meta">
              <span className="badge">
                <TypeIcon type={item.type} />
                {getTypeLabel(item)}
              </span>
              <span className="badge">{getCategoryLabel(item.category)}</span>
              <span className="badge">{item.resolution}</span>
            </div>,
            <div key="a" className="hero__actions">
              {installed ? (
                <Button variant="primary" size="lg" icon={<Check size={16} />} onClick={() => void app.applyWallpaper(installed.id)}>
                  设为壁纸
                </Button>
              ) : (
                <Button variant="primary" size="lg" icon={<Play size={16} fill="currentColor" />} onClick={() => void app.downloadWallpaper(item, app.targetMonitorId)}>
                  下载并应用
                </Button>
              )}
              <Button variant="glass" size="lg" icon={<Info size={16} />} onClick={() => app.setStoreDetail(item)}>
                详情
              </Button>
            </div>,
          ].map((el, i) => (
            <motion.div
              key={i}
              variants={{ hidden: { opacity: 0, y: 14 }, show: { opacity: 1, y: 0, transition: spring.soft } }}
            >
              {el}
            </motion.div>
          ))}
        </motion.div>
      </AnimatePresence>

      {items.length > 1 && (
        <div className="hero__dots">
          {items.map((it, i) => (
            <button key={it.id} type="button" className={`hero__dot ${i === idx ? 'is-active' : ''}`} onClick={() => setIdx(i)} aria-label={`第 ${i + 1} 张`}>
              {i === idx && (
                <motion.span
                  key={`${idx}-${hover}`}
                  className="hero__dot-fill"
                  initial={{ scaleX: 0 }}
                  animate={{ scaleX: hover ? 0 : 1 }}
                  transition={{ duration: hover ? 0.2 : HERO_MS / 1000, ease: 'linear' }}
                />
              )}
            </button>
          ))}
        </div>
      )}
    </div>
  );
};

// Exiting and entering slides can coexist during a crossfade.
const HeroVideo: React.FC<{src: string; onError?: () => void}> = ({ src, onError }) => {
  const ref = usePreviewVideo();
  return <video ref={ref} src={src} onError={onError} autoPlay muted loop playsInline />;
};
