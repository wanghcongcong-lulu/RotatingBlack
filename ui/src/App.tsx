import React, { useCallback, useEffect, useState } from 'react';
import { MotionConfig, motion } from 'motion/react';
import { AppProvider, useApp } from './lib/AppContext';
import { warmStoreList } from './lib/useStoreCatalog';
import { Ambient } from './components/Ambient';
import { SplashScreen } from './components/SplashScreen';
import { FirstRunGuide } from './components/FirstRunGuide';
import { Sidebar } from './components/Sidebar';
import { TopBar } from './components/TopBar';
import { Toaster } from './components/ui';
import { LibraryDetailModal } from './components/DetailModals';
import { ImportSheet } from './components/ImportSheet';
import { DiscoverPage } from './pages/DiscoverPage';
import { LibraryPage } from './pages/LibraryPage';
import { DownloadsPage } from './pages/DownloadsPage';
import { UpdateDialog } from './components/UpdateDialog';
import { RemovalDialog } from './components/RemovalDialog';
import { PlaylistPage } from './pages/PlaylistPage';
import { DisplaysPage } from './pages/DisplaysPage';
import { SettingsPage } from './pages/SettingsPage';
import { StudioPage } from './pages/StudioPage';
import type { NavPage } from './types';

const PAGE_ORDER: NavPage[] = ['discover', 'library', 'studio', 'favorites', 'recent', 'downloads', 'playlist', 'displays', 'settings'];

const Shell: React.FC = () => {
  const { page, toasts, dismissToast, ready, guideOpen, settings } = useApp();
  const [splashDone, setSplashDone] = useState(false);
  const finishSplash = useCallback(() => setSplashDone(true), []);
  // Wait for the saved store and initial page before mounting the catalog.
  const [visited, setVisited] = useState<Set<NavPage>>(() => new Set<NavPage>());

  useEffect(() => {
    if (ready && !splashDone && page === 'library' && !visited.has('discover')) warmStoreList(settings.storeBaseUrl);
  }, [ready, splashDone, page, visited, settings.storeBaseUrl]);

  useEffect(() => {
    if (!ready) return;
    setVisited((prev) => {
      if (prev.has(page)) return prev;
      const next = new Set(prev);
      next.add(page);
      return next;
    });
  }, [page, ready]);

  return (
    <>
      <Ambient />
      <motion.div
        className="app"
        initial={{ opacity: 0, scale: 0.99 }}
        animate={ready ? { opacity: 1, scale: 1 } : undefined}
        transition={{ duration: 0.36, ease: [0.22, 1, 0.36, 1] }}
      >
        <Sidebar />
        <main className="main">
          <TopBar />
          <div className="viewport">
            {PAGE_ORDER.map((id) => {
              if (!ready || (id !== page && !visited.has(id))) return null;
              const isActive = page === id;
              return (
                <div
                  key={id}
                  className={`page page-pane ${isActive ? 'is-active' : 'is-hidden'}`}
                  aria-hidden={!isActive}
                >
                  {id === 'discover' && <DiscoverPage active={isActive} />}
                  {(id === 'library' || id === 'favorites' || id === 'recent') && <LibraryPage view={id} />}
                  {id === 'downloads' && <DownloadsPage />}
                  {id === 'studio' && <StudioPage active={isActive} />}
                  {id === 'playlist' && <PlaylistPage />}
                  {id === 'displays' && <DisplaysPage />}
                  {id === 'settings' && <SettingsPage />}
                </div>
              );
            })}
          </div>
        </main>
      </motion.div>
      <LibraryDetailModal />
      <RemovalDialog />
      {splashDone && <UpdateDialog />}
      <ImportSheet />
      <Toaster toasts={toasts} onDismiss={dismissToast} />
      <SplashScreen ready={ready} onFinished={finishSplash} />
      {splashDone && guideOpen && <FirstRunGuide />}
    </>
  );
};

export const App: React.FC = () => (
  <MotionConfig reducedMotion="user">
    <AppProvider>
      <Shell />
    </AppProvider>
  </MotionConfig>
);

export default App;
