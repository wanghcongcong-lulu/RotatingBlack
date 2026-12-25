import React, { useEffect, useMemo, useState } from 'react';
import { AnimatePresence, Reorder, motion, useDragControls } from 'motion/react';
import { Repeat, Shuffle, SkipForward, Plus, GripVertical, X, Check, Monitor, ListVideo, Timer, Images } from 'lucide-react';
import { useApp } from '../lib/AppContext';
import { spring } from '../lib/motion';
import { Button, Empty, Modal, Panel, Row, Segmented, Switch, Thumb } from '../components/ui';
import { TypeIcon } from '../components/Cards';
import type { PlaylistConfig, WallpaperItem } from '../types';
import { getTypeShortLabel } from '../utils/format';

const INTERVALS = [
  { v: 5, l: '5 分钟' },
  { v: 15, l: '15 分钟' },
  { v: 30, l: '30 分钟' },
  { v: 60, l: '1 小时' },
  { v: 180, l: '3 小时' },
  { v: 1440, l: '每天' },
];

export const PlaylistPage: React.FC = () => {
  const app = useApp();
  const { monitors, playlists, library } = app;
  const [monId, setMonId] = useState<string>(() => (app.targetMonitorId !== 'all' ? app.targetMonitorId : monitors[0]?.id ?? ''));
  const [picker, setPicker] = useState(false);

  useEffect(() => {
    if (!monitors.find((m) => m.id === monId) && monitors[0]) setMonId(monitors[0].id);
  }, [monitors, monId]);

  const cfg = useMemo<PlaylistConfig>(() => playlists[monId] ?? {
    monitorId: monId, enabled: false, intervalMinutes: 15, shuffle: false, wallpaperIds: [], currentIndex: 0,
  }, [playlists, monId]);
  const queue = useMemo(() => cfg.wallpaperIds.map((id) => app.libraryMap.get(id)).filter(Boolean) as WallpaperItem[], [cfg.wallpaperIds, app.libraryMap]);

  // local order state so dragging stays 60fps; persist on drop
  const [order, setOrder] = useState<string[]>(cfg.wallpaperIds);
  useEffect(() => setOrder(queue.map((q) => q.id)), [queue]);

  const save = async (patch: Partial<PlaylistConfig>) => {
    const ids = patch.wallpaperIds ?? cfg.wallpaperIds;
    const currentIndex = Math.max(0, ids.indexOf(cfg.wallpaperIds[cfg.currentIndex]));
    if (!await app.savePlaylist({ ...cfg, ...patch, currentIndex })) setOrder(queue.map(q => q.id));
  };

  const mon = monitors.find((m) => m.id === monId);
  const current = mon?.activeWallpaperId;

  if (monitors.length === 0) {
    return <Empty icon={<Monitor size={28} />} title="没有检测到显示器" />;
  }

  return (
    <>
      <div className="page-head">
        <div>
          <h1>轮播计划</h1>
          <p>为每块屏幕设定一组壁纸，按时间自动切换</p>
        </div>
        {monitors.length > 1 && (
          <Segmented
            value={monId}
            onChange={setMonId}
            label="选择显示器"
            items={monitors.map((m) => ({ value: m.id, label: app.monitorLabel(m.id), icon: <Monitor size={13} /> }))}
          />
        )}
      </div>

      <div className="pl">
        <div className="pl__side">
          <Panel>
            <div className="pl__status">
              <div className={`pl__status-icon ${cfg.enabled ? 'is-on' : ''}`}>
                <Repeat size={20} />
              </div>
              <div style={{ flex: 1, minWidth: 0 }}>
                <div style={{ fontWeight: 700 }}>{cfg.enabled ? '轮播进行中' : '轮播已关闭'}</div>
                <div style={{ fontSize: 12, color: 'var(--text-2)' }}>
                  {queue.length} 张 · 每 {INTERVALS.find((i) => i.v === cfg.intervalMinutes)?.l ?? `${cfg.intervalMinutes} 分钟`}
                </div>
              </div>
              <Switch checked={cfg.enabled} onChange={(enabled) => save({ enabled })} label="启用轮播" disabled={queue.length === 0} />
            </div>

            <Row icon={<Timer size={15} />} title="切换间隔" />
            <div className="interval-grid">
              {INTERVALS.map((i) => {
                const active = cfg.intervalMinutes === i.v;
                return (
                  <motion.button key={i.v} type="button" className={`interval-btn ${active ? 'is-active' : ''}`} whileTap={{ scale: 0.94 }} onClick={() => save({ intervalMinutes: i.v })}>
                    {active && <motion.span layoutId={`interval-${monId}`} layoutDependency={cfg.intervalMinutes} className="chip__bg" transition={spring.glide} />}
                    <span>{i.l}</span>
                  </motion.button>
                );
              })}
            </div>
            <div style={{ height: 8 }} />
            <Row icon={<Shuffle size={15} />} title="随机顺序" desc="打乱列表顺序播放">
              <Switch checked={cfg.shuffle} onChange={(shuffle) => save({ shuffle })} label="随机顺序" />
            </Row>
            <Button variant="glass" block icon={<SkipForward size={15} />} disabled={queue.length === 0} onClick={() => void app.nextPlaylist(monId)} style={{ marginTop: 8 }}>
              立即切换下一张
            </Button>
          </Panel>
        </div>

        <Panel
          icon={<ListVideo size={17} />}
          title="播放列表"
          desc={queue.length ? '拖动排序 · 当前播放的壁纸会高亮显示' : undefined}
          action={
            <Button variant="primary" size="sm" icon={<Plus size={14} />} onClick={() => setPicker(true)}>
              添加壁纸
            </Button>
          }
        >
          {queue.length === 0 ? (
            <Empty icon={<Images size={26} />} title="列表是空的" desc="从壁纸库挑选几张，让桌面自动换新。">
              <Button variant="primary" icon={<Plus size={15} />} onClick={() => setPicker(true)} disabled={library.length === 0}>
                从壁纸库添加
              </Button>
            </Empty>
          ) : (
            <Reorder.Group axis="y" values={order} onReorder={setOrder} className="queue" as="ul">
              <AnimatePresence initial={false}>
                {order.map((id, idx) => {
                  const w = app.libraryMap.get(id);
                  if (!w) return null;
                  return (
                    <QueueItem
                      key={id}
                      w={w}
                      idx={idx}
                      current={current === id}
                      onDrop={() => order.join() !== cfg.wallpaperIds.join() && save({ wallpaperIds: order })}
                      onRemove={() => save({ wallpaperIds: cfg.wallpaperIds.filter((x) => x !== id), enabled: cfg.wallpaperIds.length > 1 ? cfg.enabled : false })}
                      onApply={() => void app.applyWallpaper(id, monId)}
                    />
                  );
                })}
              </AnimatePresence>
            </Reorder.Group>
          )}
        </Panel>
      </div>

      <PickerModal
        open={picker}
        onClose={() => setPicker(false)}
        existing={cfg.wallpaperIds}
        onConfirm={(ids) => {
          save({ wallpaperIds: [...cfg.wallpaperIds, ...ids] });
          setPicker(false);
          app.pushToast('success', `已添加 ${ids.length} 张到轮播`);
        }}
      />
    </>
  );
};

const QueueItem: React.FC<{ w: WallpaperItem; idx: number; current: boolean; onDrop: () => void; onRemove: () => void; onApply: () => void }> = ({ w, idx, current, onDrop, onRemove, onApply }) => {
  const app = useApp();
  const controls = useDragControls();
  return (
    <Reorder.Item
      value={w.id}
      as="li"
      className={`queue__item ${current ? 'is-current' : ''}`}
      dragListener={false}
      dragControls={controls}
      onDragEnd={onDrop}
      initial={{ opacity: 0, y: 10 }}
      animate={{ opacity: 1, y: 0 }}
      exit={{ opacity: 0, x: -30, transition: { duration: 0.18 } }}
      whileDrag={{ scale: 1.03, boxShadow: '0 20px 40px -10px rgba(0,0,0,.5)', zIndex: 5 }}
      transition={spring.layout}
      onPointerDown={(e) => {
        if ((e.target as HTMLElement).closest('button')) return;
        controls.start(e);
      }}
    >
      <GripVertical size={16} className="queue__grip" />
      <span className="queue__idx">{idx + 1}</span>
      <div className="queue__thumb">
        <Thumb src={app.thumbUrl(w.thumbnailUrl)} id={w.id} title={w.title} />
      </div>
      <div className="queue__body">
        <div className="queue__title">{w.title}</div>
        <div className="queue__sub" style={{ display: 'flex', alignItems: 'center', gap: 5 }}>
          <TypeIcon type={w.type} size={11} />
          {getTypeShortLabel(w)} · {w.resolution}
          {current && <span style={{ color: 'var(--accent)', fontWeight: 650 }}> · 应用中</span>}
        </div>
      </div>
      <Button variant="ghost" size="sm" onClick={onApply}>
        播放
      </Button>
      <Button variant="ghost" size="sm" icon={<X size={14} />} aria-label="移出列表" onClick={onRemove} />
    </Reorder.Item>
  );
};

const PickerModal: React.FC<{ open: boolean; onClose: () => void; existing: string[]; onConfirm: (ids: string[]) => void }> = ({ open, onClose, existing, onConfirm }) => {
  const app = useApp();
  const [sel, setSel] = useState<string[]>([]);
  useEffect(() => {
    if (open) setSel([]);
  }, [open]);
  const toggle = (id: string) => setSel((s) => (s.includes(id) ? s.filter((x) => x !== id) : [...s, id]));
  return (
    <Modal open={open} onClose={onClose} width={760} label="添加到轮播">
      <div className="sheet-head">
        <h2>添加到轮播</h2>
        <p>选择要加入播放列表的壁纸</p>
      </div>
      <div className="sheet-body">
        <div className="picker-grid">
          {app.library.map((w) => {
            const already = existing.includes(w.id);
            const on = sel.includes(w.id);
            return (
              <motion.button
                key={w.id}
                type="button"
                className={`picker-item ${on ? 'is-selected' : ''} ${already ? 'is-disabled' : ''}`}
                disabled={already}
                whileTap={{ scale: 0.95 }}
                transition={spring.snappy}
                onClick={() => toggle(w.id)}
              >
                <Thumb src={app.thumbUrl(w.thumbnailUrl)} id={w.id} title={w.title} />
                <span className="picker-item__title">{already ? `${w.title}（已在列表）` : w.title}</span>
                <span className="picker-item__check">{(on || already) && <Check size={13} strokeWidth={3} />}</span>
              </motion.button>
            );
          })}
        </div>
      </div>
      <div className="sheet-foot">
        <span className="sheet-foot__info">已选 {sel.length} 张</span>
        <Button variant="ghost" onClick={onClose}>
          取消
        </Button>
        <Button variant="primary" disabled={sel.length === 0} onClick={() => onConfirm(sel)}>
          添加
        </Button>
      </div>
    </Modal>
  );
};
