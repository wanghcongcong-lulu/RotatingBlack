import React, { useEffect, useState } from 'react';
import { Film, Globe, Image as ImageIcon, FolderOpen, CheckCircle2, Upload } from 'lucide-react';
import { motion } from 'motion/react';
import { bridge } from '../bridge';
import { useApp } from '../lib/AppContext';
import { Button, Modal, Select, Switch, TextField } from './ui';
import type { WallpaperType } from '../types';
import { STORE_CATEGORIES } from '../utils/format';
import { spring } from '../lib/motion';

const TYPES: { id: WallpaperType; title: string; desc: string; icon: React.ReactNode; pick: string }[] = [
  { id: 'video', title: '视频', desc: 'MP4 / MOV · 硬件解码', icon: <Film size={18} />, pick: '选择视频文件' },
  { id: 'web', title: '网页', desc: 'HTML5 / WebGL 目录', icon: <Globe size={18} />, pick: '选择网页文件夹' },
  { id: 'image', title: '图片', desc: 'GIF / PNG / JPG / WebP', icon: <ImageIcon size={18} />, pick: '选择图片或动图' },
];

export const ImportSheet: React.FC = () => {
  const app = useApp();
  const open = app.importOpen;
  const [type, setType] = useState<WallpaperType>('video');
  const [path, setPath] = useState('');
  const [fileName, setFileName] = useState('');
  const [title, setTitle] = useState('');
  const [category, setCategory] = useState('abstract');
  const [tags, setTags] = useState('');
  const [entry, setEntry] = useState('index.html');
  const [autoApply, setAutoApply] = useState(true);
  const [picking, setPicking] = useState(false);
  const [submitting, setSubmitting] = useState(false);

  useEffect(() => {
    if (open) {
      setPath('');
      setFileName('');
      setTitle('');
      setTags('');
      setEntry('index.html');
    }
  }, [open]);

  const meta = TYPES.find((t) => t.id === type)!;

  const pick = async () => {
    setPicking(true);
    try {
      const r = await bridge.pickLocalFile(type);
      if (r.cancelled || !r.path) return;
      setPath(r.path);
      const name = r.fileName || r.path.split(/[\\/]/).filter(Boolean).pop() || '本地壁纸';
      setFileName(name);
      if (!title.trim() || title === fileName.replace(/\.[^.]+$/, '')) setTitle(name.replace(/\.[^.]+$/, ''));
    } catch (err) {
      app.pushToast('error', `打开文件选择器失败：${err instanceof Error ? err.message : String(err)}`);
    } finally {
      setPicking(false);
    }
  };

  const submit = async () => {
    if (picking || submitting) return;
    if (!path) return app.pushToast('warning', '请先选择文件');
    if (!title.trim()) return app.pushToast('warning', '请填写壁纸名称');
    setSubmitting(true);
    try {
      const res = await bridge.importLocalWallpaper({
        type,
        sourcePath: path,
        title: title.trim(),
        category,
        tags: tags.split(/[,，\s]+/).map((t) => t.trim()).filter(Boolean),
        description: '',
        entryFile: type === 'web' ? entry.trim() || 'index.html' : undefined,
      });
      app.pushToast('success', `已导入「${res.item.title}」`);
      if (!Array.isArray(res.library)) await app.refreshLibrary();
      if (autoApply) void app.applyWallpaper(res.item.id);
      app.setImportOpen(false);
      app.navigate('library');
    } catch (err) {
      app.pushToast('error', `导入失败：${err instanceof Error ? err.message : String(err)}`);
    } finally {
      setSubmitting(false);
    }
  };

  return (
    <Modal open={open} onClose={() => { if (!submitting && !picking) app.setImportOpen(false); }} width={600} label="导入本地壁纸">
      <div className="sheet-head">
        <h2>导入本地壁纸</h2>
        <p>把你自己的视频、网页动效或图片变成桌面壁纸</p>
      </div>
      <div className="sheet-body">
        <div className="import-types">
          {TYPES.map((t) => (
            <motion.button
              key={t.id}
              disabled={picking || submitting}
              type="button"
              className={`import-type ${type === t.id ? 'is-active' : ''}`}
              whileTap={{ scale: 0.96 }}
              transition={spring.snappy}
              onClick={() => {
                if (t.id === type) return;
                if (title === fileName.replace(/\.[^.]+$/, '')) setTitle('');
                setType(t.id);
                setPath('');
                setFileName('');
              }}
            >
              <div className="import-type__icon">{t.icon}</div>
              <strong>{t.title}</strong>
              <span>{t.desc}</span>
            </motion.button>
          ))}
        </div>

        <button type="button" className={`dropzone ${path ? 'has-file' : ''}`} onClick={pick} disabled={picking || submitting}>
          <span className="dropzone__icon">{path ? <CheckCircle2 size={20} /> : <FolderOpen size={20} />}</span>
          <span className="dropzone__text">
            <strong>{path ? fileName : meta.pick}</strong>
            <span>{path || '点击打开 Windows 文件选择器'}</span>
          </span>
          <span className="btn btn--glass btn--sm">{path ? '重新选择' : '浏览…'}</span>
        </button>

        <div className="form-grid">
          <div className="full">
            <label className="form-label">名称</label>
            <TextField value={title} onChange={(e) => setTitle(e.target.value)} placeholder="给壁纸起个名字" />
          </div>
          <div>
            <label className="form-label">分类</label>
            <Select
              value={category}
              onChange={setCategory}
              width={200}
              items={STORE_CATEGORIES.filter((c) => c.id !== 'all').map((c) => ({ value: c.id, label: c.name }))}
            />
          </div>
          <div>
            <label className="form-label">标签</label>
            <TextField value={tags} onChange={(e) => setTags(e.target.value)} placeholder="用逗号或空格分隔" />
          </div>
          {type === 'web' && (
            <div className="full">
              <label className="form-label">入口文件</label>
              <TextField value={entry} onChange={(e) => setEntry(e.target.value)} placeholder="index.html" />
            </div>
          )}
        </div>
      </div>
      <div className="sheet-foot">
        <label className="sheet-foot__info" style={{ display: 'flex', alignItems: 'center', gap: 10 }}>
          <Switch checked={autoApply} onChange={setAutoApply} label="导入后立即应用" />
          导入后立即应用
        </label>
        <Button variant="ghost" disabled={picking || submitting} onClick={() => app.setImportOpen(false)}>
          取消
        </Button>
        <Button variant="primary" icon={<Upload size={15} />} loading={submitting} onClick={submit} disabled={!path}>
          导入
        </Button>
      </div>
    </Modal>
  );
};
