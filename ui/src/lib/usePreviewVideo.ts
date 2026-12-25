import { useCallback, useRef } from 'react';

// WebView can continue buffering an autoplay video after React removes it.
// Release the request as soon as a card, carousel slide or detail preview goes away.
export function usePreviewVideo() {
  const current = useRef<HTMLVideoElement | null>(null);
  return useCallback((node: HTMLVideoElement | null) => {
    const previous = current.current;
    if (previous && previous !== node) {
      previous.pause();
      previous.removeAttribute('src');
      previous.load();
    }
    current.current = node;
  }, []);
}
