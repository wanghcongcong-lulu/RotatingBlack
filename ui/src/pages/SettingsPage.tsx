import React, { useCallback, useEffect, useRef, useState } from 'react';
import { motion } from 'motion/react';
import {
  Palette,
  Power,
  HardDrive,
  Info,
  Sun,
  Moon,
  Sparkles,
  Rocket,
  PanelBottomClose,
  FolderOpen,
  Trash2,
  RefreshCw,
  Zap,
  BookOpen,
} from 'lucide-react';
import { bridge } from '../bridge';
import { useApp } from '../lib/AppContext';
import { spring } from '../lib/motion';
import { Button, Panel, Row, Switch } from '../components/ui';
import type { ActiveRendererInfo, CacheScope, CacheStats } from '../types';
import { formatBytes } from '../utils/format';
import { useFps } from '../lib/useFps';

const SECTIONS = [
  { id: 'appearance', label: '外观', icon: <Palette size={15} /> },
  { id: 'system', label: '系统', icon: <Power size={15} /> },
  { id: 'storage', label: '存储空间', icon: <HardDrive size={15} /> },
  { id: 'about', label: '关于', icon: <Info size={15} /> },
];

export const SettingsPage: React.FC = () => {
  const app = useApp();
  const { settings } = app;
  const [active, setActive] = useState('appearance');
  const refs = useRef<Record<string, HTMLElement | null>>({});

  const jump = (id: string) => {
    setActive(id);
    refs.current[id]?.scrollIntoView({ behavior: 'smooth', block: 'start' });
  };

  // scroll-spy
  useEffect(() => {
    const io = new IntersectionObserver(
      (entries) => {
        const vis = entries.filter((e) => e.isIntersecting).sort((a, b) => a.boundingClientRect.top - b.boundingClientRect.top)[0];
        if (vis) setActive(vis.target.id);
      },
      { rootMargin: '-10% 0px -70% 0px' }
    );
    Object.values(refs.current).forEach((el) => el && io.observe(el));
    return () => io.disconnect();
  }, []);

  const reg = (id: string) => (el: HTMLElement | null) => {
    refs.current[id] = el;
  };

  return (
    <>
      <div className="page-head">
        <div>
          <h1>设置</h1>
          <p>个性化外观、系统行为与存储空间</p>
        </div>
      </div>
      <div className="settings">
        <nav className="settings__nav">
          {SECTIONS.map((s) => (
            <button key={s.id} type="button" className={active === s.id ? 'is-active' : ''} onClick={() => jump(s.id)}>
              {active === s.id && <motion.span layoutId="settings-nav" layoutDependency={active} className="settings__nav-bg" transition={spring.glide} />}
              {s.icon}
              <span>{s.label}</span>
            </button>
          ))}
        </nav>

        <div className="settings__body">
          <Panel id="appearance" ref={reg('appearance')} icon={<Palette size={17} />} title="外观" desc="纯黑 / 纯白极简底板与液态玻璃效果">
            <Row title="底板主题" desc="仅保留纯黑 OLED 与纯白两套极简高对比液态玻璃主题">
              <div className="theme-cards">
                {(['dark', 'light'] as const).map((t) => (
                  <motion.button key={t} type="button" className={`theme-card ${settings.theme === t ? 'is-active' : ''}`} whileTap={{ scale: 0.95 }} onClick={() => void app.saveSettings({ theme: t })}>
                    <div className={`theme-card__preview theme-card__preview--${t}`}>
                      <i />
                      <b />
                    </div>
                    <span style={{ display: 'inline-flex', alignItems: 'center', gap: 5 }}>
                      {t === 'dark' ? <Moon size={12} /> : <Sun size={12} />}
                      {t === 'dark' ? '纯黑' : '纯白'}
                    </span>
                  </motion.button>
                ))}
              </div>
            </Row>
            <Row icon={<Sparkles size={15} />} title="液态玻璃折射" desc="真实 WebGL2 光学折射与色散效果；关闭后使用普通磨砂玻璃，更省 GPU">
              <Switch checked={!app.perfMode} onChange={(v) => app.setPerfMode(!v)} label="液态玻璃折射" />
            </Row>
          </Panel>

          <Panel id="system" ref={reg('system')} icon={<Power size={17} />} title="系统">
            <Row icon={<Rocket size={15} />} title="开机自动启动" desc="登录 Windows 后自动恢复上次的壁纸">
              <Switch checked={settings.autoStart} onChange={(autoStart) => void app.saveSettings({ autoStart })} label="开机自启" />
            </Row>
            <Row icon={<PanelBottomClose size={15} />} title="关闭时最小化到托盘" desc="关闭窗口后壁纸继续运行，并释放界面内存">
              <Switch checked={settings.minimizeToTray} onChange={(minimizeToTray) => void app.saveSettings({ minimizeToTray })} label="最小化到托盘" />
            </Row>
          </Panel>

          {/* Online store source/URL capabilities remain active in AppContext & DiscoverPage; UI card intentionally hidden */}
          <StorageSection reg={reg('storage')} />
          <AboutSection reg={reg('about')} />
        </div>
      </div>
    </>
  );
};

/* ---------------------------------------------------------------- storage */

const StorageSection: React.FC<{ reg: (el: HTMLElement | null) => void }> = ({ reg }) => {
  const app = useApp();
  const [stats, setStats] = useState<CacheStats | null>(null);
  const [loading, setLoading] = useState(false);
  const [loadError, setLoadError] = useState(false);
  const request = useRef(0);
  const [clearing, setClearing] = useState<CacheScope | null>(null);

  const load = useCallback(async () => {
    const id = ++request.current;
    setLoading(true);
    try {
      const result = await bridge.getCacheStats();
      if (id === request.current) { setStats(result); setLoadError(false); }
    } catch {
      if (id === request.current) setLoadError(true);
    } finally {
      if (id === request.current) setLoading(false);
    }
  }, []);
  useEffect(() => {
    if (app.page === 'settings') void load();
  }, [load, app.page, app.library.length]);

  const clear = async (scope: CacheScope) => {
    if (loading || clearing) return;
    ++request.current;
    setClearing(scope);
    try {
      setStats(await bridge.clearCache(scope));
      setLoadError(false);
      app.pushToast('success', scope === 'temp' ? '已清理断点临时文件' : '已清理全部缓存');
    } catch (err) {
      app.pushToast('error', `清理失败：${err instanceof Error ? err.message : String(err)}`);
    } finally {
      setClearing(null);
    }
  };

  const total = Math.max(stats?.totalBytes ?? 0, 1);
  const parts = stats
    ? [
        { label: '壁纸', bytes: stats.wallpapersBytes, color: 'var(--storage-1)' },
        { label: '断点临时文件', bytes: stats.tempDownloadsBytes, color: 'var(--storage-2)' },
        { label: '缩略图缓存', bytes: stats.thumbnailsBytes, color: 'var(--storage-3)' },
      ]
    : [];

  return (
    <Panel
      id="storage"
      ref={reg}
      icon={<HardDrive size={17} />}
      title="存储空间"
      desc={loadError ? '存储统计读取失败，请点击刷新' : stats ? `已使用 ${formatBytes(stats.totalBytes)} · 磁盘剩余 ${formatBytes(stats.freeDiskBytes)}` : '统计中…'}
      action={<Button variant="ghost" size="sm" icon={<RefreshCw size={14} />} loading={loading} disabled={Boolean(clearing)} onClick={() => void load()} aria-label="刷新" />}
    >
      {stats && (
        <>
          <div className="storage-bar">
            {parts.map((p) => (
              <div key={p.label} style={{ width: `${(p.bytes / total) * 100}%`, background: p.color }} title={`${p.label} ${formatBytes(p.bytes)}`} />
            ))}
          </div>
          <div className="legend">
            {parts.map((p) => (
              <span key={p.label}>
                <i style={{ background: p.color }} />
                {p.label} {formatBytes(p.bytes)}
                {p.label === '壁纸' && ` · ${stats.wallpapersCount} 张`}
              </span>
            ))}
          </div>
        </>
      )}
      <div style={{ height: 8 }} />
      {app.appInfo.installDir && <Row icon={<FolderOpen size={15} />} title="安装目录" desc={<span className="mono" style={{overflowWrap:'anywhere'}}>{app.appInfo.installDir}</span>}><span>程序文件</span></Row>}
      <Row icon={<FolderOpen size={15} />} title="数据目录" desc={<><span className="mono" style={{overflowWrap:'anywhere'}}>{stats?.dataDir || app.appInfo.dataDir}</span><br />{app.appInfo.dataNotice || '壁纸库、设置、轮播计划和缓存保存在这里。'}</>}>
        <Button variant="glass" size="sm" onClick={() => void app.openDataFolder()}>
          打开
        </Button>
      </Row>
      <Row icon={<Trash2 size={15} />} title="清理缓存" desc="不会删除已安装的壁纸">
        <Button variant="glass" size="sm" disabled={loading || Boolean(clearing)} loading={clearing === 'temp'} onClick={() => void clear('temp')}>
          清理临时文件
        </Button>
        <Button variant="glass" size="sm" disabled={loading || Boolean(clearing)} loading={clearing === 'all_cache'} onClick={() => void clear('all_cache')}>
          全部清理
        </Button>
      </Row>
    </Panel>
  );
};

/* ---------------------------------------------------------------- about */

const FpsStatusPill: React.FC = () => {
  const fps = useFps(800, useApp().page === 'settings');
  return (
    <span className="status-pill">
      <Zap size={11} />
      界面 {fps} fps
    </span>
  );
};

const AboutSection: React.FC<{ reg: (el: HTMLElement | null) => void }> = ({ reg }) => {
  const app = useApp();
  const info = app.appInfo;
  const renderers = Array.isArray(info.activeRenderers)
    ? info.activeRenderers.map((r) => (typeof r === 'string' ? r : `${app.monitorLabel((r as ActiveRendererInfo).monitorId)} · ${(r as ActiveRendererInfo).renderer || (r as ActiveRendererInfo).type || 'renderer'}`))
    : Object.entries(info.activeRenderers || {}).map(([k, v]) => `${k} · ${v}`);

  return (
    <Panel id="about" ref={reg} icon={<Info size={17} />} title="关于">
      <div className="about">
        <img src="./icon-512.png" alt="Rotating Black" />
        <div>
          <h3>Rotating Black</h3>
          <p>版本 {info.version} · 开发者：爱运动的Cc · 原生 C++20 引擎 + WebGL2 液态玻璃</p>
          <div style={{ display: 'flex', gap: 6, marginTop: 8, flexWrap: 'wrap' }}>
            <span className={`status-pill ${app.isNative ? '' : 'is-warn'}`}>
              <i />
              {app.isNative ? '已连接原生引擎' : '浏览器预览模式'}
            </span>
            <FpsStatusPill />
            <Button size="sm" icon={<RefreshCw size={14} />} loading={app.updates.checking}
              onClick={() => void app.updates.check(true)}>
              检查更新
            </Button>
            <Button size="sm" icon={<BookOpen size={14} />} onClick={() => app.setGuideOpen(true)}>
              重新查看引导
            </Button>
          </div>
        </div>
      </div>
      <div className="specs" style={{ marginTop: 12 }}>
        <div className="spec">
          <div className="spec__label">开发者</div>
          <div className="spec__value">爱运动的Cc</div>
        </div>
        <div className="spec">
          <div className="spec__label">操作系统</div>
          <div className="spec__value">{info.osBuild}</div>
        </div>
        <div className="spec" style={{ gridColumn: '1 / -1' }}>
          <div className="spec__label">桌面挂载模式</div>
          <div className="spec__value" title={info.desktopMode}>
            {info.desktopMode}
          </div>
        </div>
        <div className="spec" style={{ gridColumn: '1 / -1' }}>
          <div className="spec__label">活跃渲染器（{renderers.length}）</div>
          <div className="spec__value" style={{ whiteSpace: 'normal' }}>
            {renderers.length ? renderers.join('  ·  ') : '无'}
          </div>
        </div>
      </div>
    </Panel>
  );
};
