import { useLayoutEffect, useRef, useState } from 'react';
import { ArrowLeft, ArrowRight, Check, ChevronRight, Clock3, Image, Plus, Repeat2 } from 'lucide-react';
import { useApp } from '../lib/AppContext';
import alps from '../assets/tour/alps.webp';
import dunes from '../assets/tour/dunes.webp';
import orbit from '../assets/tour/orbit.webp';
import '../styles/guide.css';

const lessons = [
  {
    title: '把喜欢的画面变成壁纸',
    text: '在「我的壁纸」中导入图片、视频或网页。',
    tip: '只想加入壁纸库？关掉「导入后立即应用」即可。',
  },
  {
    title: '每块屏幕，各有风景',
    text: '打开壁纸详情，选择要应用的屏幕，再点「设为壁纸」。',
    tip: '想让多台显示器使用同一张壁纸，选择「全部屏幕」即可。',
  },
  {
    title: '让壁纸按时换新',
    text: '在「轮播计划」里添加几张壁纸，选好切换间隔，再打开轮播。',
    tip: '拖动壁纸可以调整顺序，也可以开启「随机顺序」。',
  },
];

// Artwork is only for the walkthrough. It is never imported, downloaded, or
// applied to the desktop, even when the user clicks through every step.
function Illustration({ step }: { step: number }) {
  if (step === 0) return (
    <div className="tour-cards">
      <img className="tour-card tour-card--left" alt="" src={dunes} />
      <img className="tour-card tour-card--right" alt="" src={orbit} />
      <div className="tour-card tour-card--main">
        <img alt="" src={alps} />
        <span className="tour-file"><Image size={14} /> JPG</span>
      </div>
      <span className="tour-add"><Plus strokeWidth={1.7} /></span>
    </div>
  );
  if (step === 1) return (
    <div className="tour-displays">
      {[alps, dunes].map((src, index) => (
        <div key={src} className="tour-display">
          <div className="tour-screen">
            <img alt="" src={src} />
            <span>{index + 1}</span>
          </div>
          <div className="tour-leg" />
        </div>
      ))}
    </div>
  );
  return (
    <div className="tour-cycle">
      <div className="tour-strip">
        {[dunes, alps, orbit].map((src, index) => (
          <div key={src} className={index === 1 ? 'tour-current' : ''}>
            <img alt="" src={src} />
            {index === 1 && <span><Check size={14} strokeWidth={2.6} /></span>}
          </div>
        ))}
      </div>
      <div className="tour-interval"><Repeat2 size={17} /><i /><Clock3 size={14} />每 15 分钟</div>
    </div>
  );
}

export function FirstRunGuide() {
  const { settings, setGuideOpen, saveSettings, navigate, setImportOpen, library } = useApp();
  const [step, setStep] = useState(0);
  const dialog = useRef<HTMLDialogElement>(null);
  const next = useRef<HTMLButtonElement>(null);
  const closed = useRef(false);
  const last = step === lessons.length - 1;

  useLayoutEffect(() => {
    const node = dialog.current!;
    node.showModal();
    next.current?.focus({ preventScroll: true });
    return () => node.close();
  }, []);

  function finish(importNow = false) {
    if (closed.current) return;
    closed.current = true;
    setGuideOpen(false);
    if (!settings.onboardingComplete) {
      void saveSettings({ onboardingComplete: true });
      if (!library.length) navigate('library');
    }
    if (importNow) {
      navigate('library');
      setImportOpen(true);
    }
  }

  return (
    <dialog ref={dialog} className="tour" aria-labelledby="tour-heading" aria-describedby="tour-text"
      onCancel={(event) => { event.preventDefault(); finish(); }}
      onKeyDown={(event) => {
        // Keep app shortcuts (including search) behind the native modal.
        event.stopPropagation();
        if (event.altKey || event.ctrlKey || event.metaKey) return;
        if (event.key === 'ArrowRight' || event.key === 'ArrowLeft') {
          event.preventDefault();
          setStep((i) => Math.max(0, Math.min(lessons.length - 1, i + (event.key === 'ArrowRight' ? 1 : -1))));
        }
        if (event.key === 'Escape') { event.preventDefault(); finish(); }
      }}
    >
      <div className={'tour-art tour-art--' + step}>
        <div className="tour-top">
          <span><img src="./icon-512.png" alt="" /> Rotating Black</span>
          <button type="button" className="tour-skip" onClick={() => finish()} title="退出引导 (Esc)">
            {last ? '完成' : '跳过'} <ChevronRight size={14} />
          </button>
        </div>
        <div key={step} className="tour-scene" aria-hidden="true"><Illustration step={step} /></div>
      </div>
      <div className="tour-body">
        <div aria-live="polite" aria-atomic="true">
          <h2 id="tour-heading">{lessons[step].title}</h2>
          <p id="tour-text">{lessons[step].text}<br />{lessons[step].tip}</p>
        </div>
        <div className="tour-foot">
          <div className="tour-progress" role="group" aria-label="引导步骤">
            {lessons.map((item, i) => (
              <button key={item.title} type="button" onClick={() => setStep(i)}
                aria-label={'第 ' + (i + 1) + ' 步，' + item.title}
                aria-current={i === step ? 'step' : undefined}><span /></button>
            ))}
          </div>
          {step > 0 && <button className="tour-back" type="button" onClick={() => {
            if (step === 1) next.current?.focus({ preventScroll: true });
            setStep((i) => Math.max(0, i - 1));
          }}><ArrowLeft size={16} /> 上一步</button>}
          <button ref={next} type="button" className="tour-next"
            onClick={() => last ? finish(true) : setStep((i) => Math.min(lessons.length - 1, i + 1))}>
            {last ? '导入本地壁纸' : '下一步'} <ArrowRight size={17} />
          </button>
        </div>
      </div>
    </dialog>
  );
}
