'use strict';

const select = selector => document.querySelector(selector);
const root = document.documentElement;
const languageButton = select('#language');
const poster = select('.vista img');
const preview = select('.preview');
const sceneButtons = document.querySelectorAll('[data-select]');
const dialog = select('#film');
const video = select('video');
const watch = select('#watch');
const sceneNames = {
  sunset: { en: 'Golden sunset over a lake', zh: '金色落日映在湖面上' },
  moon: { en: 'A crescent moon above a mountain lake', zh: '山间湖泊上空的月牙' }
};
const localLabels = [...document.querySelectorAll('[data-label-zh]')].map(element => ({
  element, en: element.getAttribute('aria-label'), zh: element.dataset.labelZh
}));
const originalTitle = document.title;
const originalAlt = poster.alt;
const description = select('meta[name="description"]');
const originalDescription = description.content;
let language = initialLanguage;

function chooseScene(scene) {
  preview.dataset.scene = scene;
  select('.landscape').setAttribute('aria-label', sceneNames[scene][language]);
  sceneButtons.forEach(button => {
    button.setAttribute('aria-pressed', String(button.dataset.select === scene));
  });
}

function translate(next) {
  language = next;
  const chinese = next === 'zh';
  root.lang = chinese ? 'zh-CN' : 'en';
  document.title = chinese ? 'Rotating Black — Windows 与 macOS 动态壁纸' : originalTitle;
  description.content = chinese
    ? '为每块屏幕独立设置动态壁纸，按喜欢的间隔轮播。适用于 Windows 和 macOS。'
    : originalDescription;
  poster.alt = chinese ? poster.dataset.altZh : originalAlt;
  localLabels.forEach(item => item.element.setAttribute('aria-label', item[next]));
  chooseScene(preview.dataset.scene);
}

translate(initialLanguage);
languageButton.addEventListener('click', () => {
  translate(language === 'en' ? 'zh' : 'en');
  if (location.protocol === 'https:' || location.protocol === 'http:') {
    const url = new URL(location.href);
    url.searchParams.set('lang', language);
    history.replaceState(history.state, '', url);
  }
});
sceneButtons.forEach(button => {
  button.addEventListener('click', () => chooseScene(button.dataset.select));
});

// Keep the film off the initial network path and preserve the user's play gesture.
watch.addEventListener('click', () => {
  if (typeof dialog.showModal !== 'function') {
    location.assign(video.dataset.src);
    return;
  }
  dialog.showModal();
  if (!video.hasAttribute('src')) video.src = video.dataset.src;
  video.play().catch(() => {
    // Native controls remain available if the browser requires a second tap.
  });
});
select('#dismiss').addEventListener('click', () => dialog.close());
dialog.addEventListener('click', event => {
  if (event.target === dialog) dialog.close();
});
dialog.addEventListener('close', () => {
  video.pause();
  video.currentTime = 0;
  watch.focus({ preventScroll: true });
});
