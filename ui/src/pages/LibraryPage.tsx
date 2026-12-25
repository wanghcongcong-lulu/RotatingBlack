import React, { useEffect, useMemo, useState } from 'react';
import { AnimatePresence, motion } from 'motion/react';
import {
  Plus,
  Compass,
  Images,
  Heart,
  Film,
  Image as ImageIcon,
  LayoutGrid,
  ArrowDownWideNarrow,
  Clock,
  ArrowDownAZ,
  HardDrive,
  Monitor,
  Square,
  SearchX,
  HardDriveDownload,
  FolderInput,
  History,
  Trash2,
  ListChecks,
  CheckCheck,
  X,
} from 'lucide-react';
import { useApp } from '../lib/AppContext';
import { isDynamicItem } from '../lib/useStoreCatalog';
import { gridContainer } from '../lib/motion';
import { Button, ChipGroup, ConfirmDialog, Empty, Select, Thumb } from '../components/ui';
import { LibraryCard } from '../components/Cards';
import type { LibraryView } from '../types';

type Filter = 'all' | 'dynamic' | 'static' | 'favorite';
type Source = 'any' | 'store' | 'local';
type Sort = 'recent' | 'name' | 'size';

const TITLES = { library: '我的壁纸', favorites: '收藏夹', recent: '最近使用' };

export const LibraryPage: React.FC<{ view: LibraryView }> = ({ view }) => {
  const app = useApp();
  const { monitors, search } = app;
  const library = app[view];
  const isLibrary = view === 'library';
  const [selecting, setSelecting] = useState(false);
  const [selected, setSelected] = useState(new Set<string>());
  const [clearOpen, setClearOpen] = useState(false);
  const [filter, setFilter] = useState<Filter>('all');
  const [source, setSource] = useState<Source>('any');
  const [sort, setSort] = useState<Sort>('recent');

  const counts = useMemo(
    () => ({
      all: library.length,
      dynamic: library.filter((w) => isDynamicItem(w)).length,
      static: library.filter((w) => !isDynamicItem(w)).length,
      favorite: library.filter((w) => w.favorite).length,
    }),
    [library]
  );

  const items = useMemo(() => {
    const q = search.trim().toLowerCase();
    const list = library.filter((w) => {
      if (filter === 'favorite' && !w.favorite) return false;
      if (filter === 'dynamic' && !isDynamicItem(w)) return false;
      if (filter === 'static' && isDynamicItem(w)) return false;
      if (source !== 'any' && w.source !== source) return false;
      if (!q) return true;
      return w.title.toLowerCase().includes(q) || w.tags.some((t) => t.toLowerCase().includes(q)) || (w.author || '').toLowerCase().includes(q);
    });
    const s = [...list];
    if (sort === 'name') s.sort((a, b) => a.title.localeCompare(b.title, 'zh-CN'));
    else if (sort === 'size') s.sort((a, b) => (b.fileSize || 0) - (a.fileSize || 0));
    else if (view !== 'recent') s.sort((a, b) => (b.createdAt || '').localeCompare(a.createdAt || ''));
    return s;
  }, [library, filter, source, sort, search, view]);

  const selection = items.filter(w => selected.has(w.id));
  const allSelected = items.length > 0 && selection.length === items.length;
  const toggle = (id: string) => setSelected(prev => {
    const next = new Set(prev);
    if (next.has(id)) next.delete(id);
    else next.add(id);
    return next;
  });
  const exitSelection = () => { setSelecting(false); setSelected(new Set()); };
  useEffect(() => {
    // Never remove a card hidden by a new search or filter.
    setSelected(new Set());
  }, [search, filter, source]);
  useEffect(() => {
    if (app.page !== view || !library.length) exitSelection();
  }, [app.page, view, library.length]);
  useEffect(() => {
    if (selected.size && ![...selected].some(id => app.libraryMap.has(id))) exitSelection();
  }, [selected, app.libraryMap]);
  useEffect(() => {
    if (!selecting || app.removalItems.length) return;
    const cancel = (e: KeyboardEvent) => {
      if (e.key === 'Escape' && !(e.target instanceof HTMLInputElement)) exitSelection();
    };
    window.addEventListener('keydown', cancel);
    return () => window.removeEventListener('keydown', cancel);
  }, [selecting, app.removalItems]);

  if (!library.length && !isLibrary) {
    const favorites = view === 'favorites';
    return <>
      <div className="page-head"><h1>{TITLES[view]}</h1></div>
      <Empty icon={favorites ? <Heart size={28} /> : <History size={28} />}
        title={favorites ? '还没有收藏' : '还没有使用记录'}
        desc={favorites ? '点壁纸卡片上的爱心，就能在这里找到它。' : '成功应用的壁纸会按使用顺序出现在这里。'}>
        <Button variant="primary" icon={<Images size={15} />} onClick={() => app.navigate('library')}>查看我的壁纸</Button>
      </Empty>
    </>;
  }

  if (library.length === 0) {
    return (
      <>
        <div className="page-head">
          <div>
            <h1>我的壁纸</h1>
            <p>下载或导入的壁纸都会出现在这里</p>
          </div>
        </div>
        <Empty icon={<Images size={30} />} title="壁纸库还是空的" desc="去「发现」挑一张喜欢的动态壁纸，或者把你自己的视频、网页、动图导入进来。">
          <Button variant="primary" icon={<Compass size={15} />} onClick={() => app.navigate('discover')}>
            去发现
          </Button>
          <Button variant="glass" icon={<Plus size={15} />} onClick={() => app.setImportOpen(true)}>
            导入本地文件
          </Button>
        </Empty>
      </>
    );
  }

  return (
    <>
      <div className="page-head">
        <div>
          <h1>{TITLES[view]}</h1>
          <p>
            {isLibrary ? `共 ${library.length} 张 · ${app.activeCount} 块屏幕应用中 · 双击卡片直接应用`
              : view === 'favorites' ? `已收藏 ${library.length} 张 · 点击爱心可取消收藏` : '按最近应用的时间排列，最多保留 50 张'}
          </p>
        </div>
        <div className="page-head__actions">
          {view === 'recent' && <Button icon={<Trash2 size={15} />} onClick={() => setClearOpen(true)}>清空记录</Button>}
          {isLibrary && !selecting && <>
            <Button icon={<ListChecks size={16} />} onClick={() => setSelecting(true)}>批量管理</Button>
            <Button variant="primary" icon={<Plus size={16} />} onClick={() => app.setImportOpen(true)}>导入</Button>
          </>}
          {selecting && <Button icon={<X size={15} />} onClick={exitSelection}>退出多选</Button>}
        </div>
      </div>

      {/* currently playing on each monitor */}
      {isLibrary && !selecting && <div className="now-strip">
        {monitors.map((m) => {
          const wp = m.activeWallpaperId ? app.libraryMap.get(m.activeWallpaperId) : undefined;
          return (
            <div key={m.id} className="now-card">
              <div className="now-card__thumb">
                <AnimatePresence>
                  {wp ? (
                    <motion.div key={wp.id} style={{ position: 'absolute', inset: 0 }} initial={{ opacity: 0, scale: 1.1 }} animate={{ opacity: 1, scale: 1 }} exit={{ opacity: 0 }}>
                      <Thumb src={app.thumbUrl(wp.thumbnailUrl)} id={wp.id} title={wp.title} />
                    </motion.div>
                  ) : (
                    <motion.div key="idle" className="screen__idle" initial={{ opacity: 0 }} animate={{ opacity: 1 }}>
                      <Monitor size={18} />
                    </motion.div>
                  )}
                </AnimatePresence>
              </div>
              <div className="now-card__body">
                <div className="now-card__mon">
                  <Monitor size={12} />
                  {app.monitorLabel(m.id)} · {m.width}×{m.height}
                </div>
                <div className={`now-card__title ${wp ? '' : 'now-card__idle'}`}>{wp ? wp.title : '未设置动态壁纸'}</div>
              </div>
              {wp && <Button variant="ghost" size="sm" icon={<Square size={13} />} aria-label="停止" title="停止此屏壁纸" onClick={() => void app.stopWallpaper(m.id)} />}
            </div>
          );
        })}
      </div>}

      <div className="toolbar toolbar--frameless">
        <ChipGroup<Filter>
          value={filter}
          onChange={setFilter}
          items={[
            { value: 'all', label: '全部', icon: <LayoutGrid size={14} />, count: counts.all },
            { value: 'dynamic', label: '动态壁纸', icon: <Film size={14} />, count: counts.dynamic },
            { value: 'static', label: '静态壁纸', icon: <ImageIcon size={14} />, count: counts.static },
            ...(view === 'favorites' ? [] : [{ value: 'favorite' as const, label: '收藏', icon: <Heart size={14} />, count: counts.favorite }]),
          ]}
        />
        <div className="toolbar__grow" />
        <div className="toolbar__group">
          <Select<Source>
            value={source}
            onChange={setSource}
            label="来源"
            width={170}
            items={[
              { value: 'any', label: '全部来源', icon: <LayoutGrid size={14} /> },
              { value: 'store', label: '商店下载', icon: <HardDriveDownload size={14} /> },
              { value: 'local', label: '本地导入', icon: <FolderInput size={14} /> },
            ]}
          />
          <Select<Sort>
            value={sort}
            onChange={setSort}
            icon={<ArrowDownWideNarrow size={14} />}
            label="排序"
            width={170}
            items={[
              { value: 'recent', label: view === 'recent' ? '最近使用' : '最近添加', icon: <Clock size={14} /> },
              { value: 'name', label: '按名称', icon: <ArrowDownAZ size={14} /> },
              { value: 'size', label: '按大小', icon: <HardDrive size={14} /> },
            ]}
          />
        </div>
      </div>

      {selecting && (
        <div className="selection-bar">
          <Button size="sm" icon={<CheckCheck size={14} />} disabled={!items.length}
            onClick={() => setSelected(new Set(allSelected ? [] : items.map(w => w.id)))}>
            {allSelected ? '取消全选' : '全选当前结果'}
          </Button>
          <span aria-live="polite">已选 {selection.length} / {items.length} 张</span>
          <Button size="sm" variant="danger" icon={<Trash2 size={14} />}
            disabled={!selection.length} onClick={() => app.setRemovalItems(selection)}>移除所选</Button>
          <Button size="sm" variant="ghost" onClick={exitSelection}>取消</Button>
        </div>
      )}

      {items.length === 0 ? (
        <Empty icon={filter === 'favorite' ? <Heart size={28} /> : <SearchX size={28} />} title={filter === 'favorite' ? '还没有收藏' : '没有匹配的壁纸'} desc={filter === 'favorite' ? '点卡片右上角的爱心，就能把喜欢的壁纸放到这里。' : '试试别的筛选条件或关键词。'}>
          <Button
            variant="glass"
            onClick={() => {
              setFilter('all');
              setSource('any');
              app.setSearch('');
            }}
          >
            显示全部
          </Button>
        </Empty>
      ) : (
        <motion.div className="grid" variants={gridContainer} initial="initial" animate="animate">
          <AnimatePresence>
            {items.map((w) => (
              <LibraryCard key={w.id} item={w} selected={selecting && selected.has(w.id)}
                onSelect={selecting ? () => toggle(w.id) : undefined} />
            ))}
          </AnimatePresence>
        </motion.div>
      )}
      <ConfirmDialog open={clearOpen} title="清空最近使用记录？"
        message="壁纸、收藏和轮播计划都会保留。"
        confirmText="清空记录" onCancel={() => setClearOpen(false)}
        onConfirm={() => { setClearOpen(false); void app.clearRecent(); }} />
    </>
  );
};
