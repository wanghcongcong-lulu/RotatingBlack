import { useCallback, useEffect, useRef, useState } from 'react';
import type { ToastPayload } from '../types';

const SITE = 'https://rotating-black.pages.dev';
const PERIOD = 30 * 60_000;
const PREF = 'rotating-black.update.preference';
const LAST_CHECK = 'rotating-black.update.last-check';

export interface Release {
  version: string;
  url: string;
  size: number;
  sha256: string;
  signature: string;
  platform: 'windows-x64';
  notes: string[];
  publishedAt: string;
}

// Only stable major.minor.patch packages are published for Windows x64.
function versionParts(version: string) {
  if (typeof version !== 'string' || !/^(0|[1-9]\d{0,8})(\.(0|[1-9]\d{0,8})){2}$/.test(version))
    throw new Error('Invalid version');
  return version.split('.').map(Number);
}

async function newerRelease(current: string) {
  const installed = versionParts(current);
  const response = await fetch(SITE + '/release.json', {
    cache: 'no-store', credentials: 'omit', redirect: 'error', referrerPolicy: 'no-referrer',
    signal: AbortSignal.timeout(12_000),
  });
  if (!response.ok) throw new Error('Unavailable');
  const release: Release = await response.json();
  const next = versionParts(release.version);
  if (release.url !== SITE + '/downloads/RotatingBlack-v' + release.version + '-Setup-x64.exe'
      || typeof release.sha256 !== 'string' || !/^[a-f0-9]{64}$/.test(release.sha256)
      || !Number.isSafeInteger(release.size) || release.size <= 0 || release.size > 128 * 1024 * 1024
      || release.platform !== 'windows-x64' || typeof release.signature !== 'string'
      || !/^[0-9a-f]{128}$/.test(release.signature)
      || typeof release.publishedAt !== 'string' || !Number.isFinite(Date.parse(release.publishedAt))
      || !Array.isArray(release.notes) || release.notes.length > 50
      || !release.notes.every(note => typeof note === 'string' && note.length <= 1000))
    throw new Error('Invalid release');
  const index = next.findIndex((n, i) => n !== installed[i]);
  return index >= 0 && next[index] > installed[index] ? release : null;
}

function read(key: string) {
  try { return localStorage.getItem(key) ?? ''; } catch { return ''; }
}

function save(key: string, value: string) {
  try { localStorage.setItem(key, value); } catch { /* The panel may use a temporary profile. */ }
}

function suppressed(version: string) {
  const [target, until] = read(PREF).split('/');
  return target === version && (until === 'skip' || Number(until) > Date.now());
}

export function useUpdates(current: string, toast: (level: ToastPayload['level'], message: string) => void) {
  const [release, setRelease] = useState<Release | null>(null);
  const [checking, setChecking] = useState(false);
  const busy = useRef(false);
  const lastAttempt = useRef(0);
  const check = useCallback(async (manual = false) => {
    if (busy.current || !current) return;
    const now = Date.now();
    const elapsed = now - Math.max(lastAttempt.current, Number(read(LAST_CHECK)) || 0);
    if (!manual && elapsed >= 0 && elapsed < 5 * 60_000) return;
    lastAttempt.current = now;
    busy.current = true;
    setChecking(true);
    try {
      const available = await newerRelease(current);
      if (available && (manual || !suppressed(available.version))) setRelease(previous => previous ?? available);
      else if (!available && manual) toast('success', '已是最新版本');
      save(LAST_CHECK, String(now));
    } catch {
      if (manual) toast('error', '暂时无法检查更新，请稍后重试');
    } finally {
      busy.current = false;
      setChecking(false);
    }
  }, [current, toast]);

  useEffect(() => {
    if (!current) return;
    const resume = () => { if (!document.hidden) void check(); };
    const startup = window.setTimeout(resume, 1500);
    const interval = window.setInterval(() => void check(), PERIOD);
    window.addEventListener('focus', resume);
    window.addEventListener('online', resume);
    document.addEventListener('visibilitychange', resume);
    return () => {
      window.clearTimeout(startup);
      window.clearInterval(interval);
      window.removeEventListener('focus', resume);
      window.removeEventListener('online', resume);
      document.removeEventListener('visibilitychange', resume);
    };
  }, [current, check]);

  function dismiss(skip = false) {
    if (release) save(PREF, release.version + '/' + (skip ? 'skip' : Date.now() + 24 * 60 * 60_000));
    setRelease(null);
  }

  return { release, checking, check, dismiss };
}
