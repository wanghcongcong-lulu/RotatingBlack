// Theme colors shared by every canvas glass control; light/dark match the hero slider.
export type GlassThemeName = 'light' | 'dark'

export type GlassTokens = {
  /** Page color the glass refracts where nothing is drawn beneath it. */
  surface: string
  track: string
  accent: string
  accentDeep: string
  frostCenter: string
  frostEdge: string
  text: string
  textMuted: string
  well: string
}

export const glassTokens: Record<GlassThemeName, GlassTokens> = {
  light: {
    surface: '#f5f5f7',
    track: '#d4d4d8',
    accent: '#111111',
    accentDeep: '#000000',
    frostCenter: '#ffffff',
    frostEdge: '#e4e4e7',
    text: '#111111',
    textMuted: '#666666',
    well: 'rgba(0, 0, 0, 0.05)',
  },
  dark: {
    surface: '#08080a',
    track: '#34343c',
    accent: '#f4f4f5',
    accentDeep: '#d4d4d8',
    frostCenter: '#f4f4f5',
    frostEdge: '#d4d4d8',
    text: '#f5f5f7',
    textMuted: '#8e8e93',
    well: 'rgba(255, 255, 255, 0.07)',
  },
}

export function hexToRgb(hex: string): [number, number, number] {
  const h = hex.replace('#', '')
  const n = parseInt(h.length === 3 ? h.replace(/./g, '$&$&') : h.slice(0, 6), 16)
  return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255]
}
