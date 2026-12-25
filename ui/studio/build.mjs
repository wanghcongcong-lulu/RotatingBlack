import { readFileSync, writeFileSync } from 'node:fs'
const read = file => readFileSync(new URL(file, import.meta.url), 'utf8')
const demo = readFileSync(new URL('../src/assets/tour/alps.webp', import.meta.url))
const html = read('studio.html')
  .replace('/* PLAYER_SOURCE */', () => read('player.js'))
  .replace('/* EDITOR_SOURCE */', () => read('editor.js'))
  .replace('DEMO_URL', 'data:image/webp;base64,' + demo.toString('base64'))
writeFileSync(new URL('../public/studio.html', import.meta.url), html)
