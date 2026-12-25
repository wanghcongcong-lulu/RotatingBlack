import AppKit
import WebKit

/// A content renderer, never the control panel. It has no native message bridge,
/// no shared cookies or persistent site data, and no remote subresources.
@MainActor
final class WebSurface: Surface, WKNavigationDelegate {
    private let browser: WKWebView
    private let stage=NSView()
    private let file: URL
    private var loaded = false
    private var startup: Task<Void, Never>?
    private var crashed = false
    private var lastSent: String?
    private static let blockList = """
    [
        {"trigger":{"url-filter":"^http:"},"action":{"type":"block"}},
        {"trigger":{"url-filter":"^https:"},"action":{"type":"block"}},
        {"trigger":{"url-filter":"^ws:"},"action":{"type":"block"}},
        {"trigger":{"url-filter":"^wss:"},"action":{"type":"block"}},
        {"trigger":{"url-filter":"^ftp:"},"action":{"type":"block"}}
    ]
    """
    private static var filter: WKContentRuleList?
    private static let bootstrap = #"""
    (() => {
        'use strict';
        const request = window.requestAnimationFrame.bind(window);
        const cancel = window.cancelAnimationFrame.bind(window);
        const pending = new Map();
        const playing = new Set(), running = new Set();
        let sequence=0, ticket=0, deadline=0, fps=30, frozen=false, drawn=0;
        Object.defineProperty(window,'__k12ticks',{get:()=>drawn});
        function schedule() { if (!frozen && !ticket && pending.size) ticket=request(tick); }
        function tick(now) {
            ticket=0;
            if (frozen) return;
            if (now >= deadline-0.8) {
                const step=1000/fps;
                deadline = deadline > now-step ? deadline+step : now+step;
                drawn++; const current=Array.from(pending.keys());
                for (const key of current) {
                    const callback=pending.get(key);
                    pending.delete(key);
                    if (callback) try { callback(now); } catch(_) {}
                }
            }
            schedule();
        }
        window.requestAnimationFrame = callback => {
            const id=++sequence; pending.set(id,callback); schedule(); return id;
        };
        window.cancelAnimationFrame = id => { pending.delete(id); };
        Object.defineProperty(window,'__k12', { value: (pause, limit) => {
            if(fps!==limit) {fps=limit;deadline=0;}
            // Author-paused media and CSS must remain paused. A settings
            // change is not a lifecycle transition; do not replay callbacks.
            for(const element of document.querySelectorAll('audio,video')) element.muted=true;
            if(frozen===pause) return;
            frozen=pause;
            if(pause) {
                if(ticket) cancel(ticket);
                ticket=0;
                try { window.__wallpaperPause?.(); } catch(_) {}
                for(const element of document.querySelectorAll('audio,video')) {
                    if(!element.paused) {playing.add(element);element.pause();}
                }
                for(const animation of document.getAnimations()) {
                    if(animation.playState==='running') {running.add(animation);animation.pause();}
                }
            } else {
                deadline=0;
                try { window.__wallpaperResume?.(); } catch(_) {}
                for(const element of playing) {
                    if(element.isConnected) {element.muted=true;element.play().catch(()=>{});}
                }
                for(const animation of running) {
                    if(animation.playState==='paused' && animation.effect?.target?.isConnected!==false)
                        try {animation.play();} catch(_) {}
                }
                playing.clear();running.clear();schedule();
            }
        }});
    })();
    """#

    init(url: URL) {
        file = url.standardizedFileURL
        let cfg = WKWebViewConfiguration()
        cfg.websiteDataStore = .nonPersistent()
        cfg.mediaTypesRequiringUserActionForPlayback = .all
        cfg.preferences.javaScriptCanOpenWindowsAutomatically = false
        cfg.userContentController.addUserScript(WKUserScript(source: Self.bootstrap, injectionTime: .atDocumentStart, forMainFrameOnly: true))
        browser = WKWebView(frame: .zero, configuration: cfg)
        super.init()
        wantsLayer = true
        layer?.backgroundColor = NSColor.black.cgColor
        stage.wantsLayer=true
        stage.layer?.masksToBounds=true
        stage.frame=bounds
        stage.autoresizingMask=[.width,.height]
        addSubview(stage)
        browser.frame = bounds
        browser.autoresizingMask = []
        browser.allowsBackForwardNavigationGestures = false
        browser.navigationDelegate = self
        stage.addSubview(browser)
        startup = Task { [weak self] in
            do {
                let rules: WKContentRuleList
                if let existing = WebSurface.filter { rules = existing }
                else {
                    guard let compiled = try await WKContentRuleListStore.default().compileContentRuleList(forIdentifier: "K12-local-only-v1", encodedContentRuleList: WebSurface.blockList)
                    else { throw RasterProblem.unreadable }
                    WebSurface.filter = compiled
                    rules = compiled
                }
                guard let self, !self.retired, !Task.isCancelled else { return }
                self.browser.configuration.userContentController.add(rules)
                self.start()
            } catch {
                self?.fail(tr("离线网页渲染器无法启动。", "The offline web renderer could not start."))
            }
        }
    }
    required init?(coder: NSCoder) { nil }
    private func start() {
        loaded = false; lastSent = nil
        browser.loadFileURL(file, allowingReadAccessTo: file.deletingLastPathComponent())
    }
    override func layout() {
        super.layout()
        matchViewport()
    }
    private func matchViewport() {
        guard !retired, bounds.width>1,bounds.height>1 else {return}
        // Preserve the logical CSS viewport and native font metrics. Page
        // zoom alone changes font minimums, clamp() and the original clock's
        // relative size. Let Core Animation scale the finished viewport.
        let target=policy.reference ?? bounds.size
        guard target.width>1,target.height>1 else {return}
        let rect=CGRect(origin:.zero,size:target)
        withoutActions {
            if stage.frame != bounds {stage.frame=bounds}
            if stage.bounds != rect {stage.bounds=rect}
            if browser.frame != rect {browser.frame=rect}
        }
    }
    override func apply(look: Look, policy: RuntimePolicy) {
        super.apply(look: look, policy: policy)
        matchViewport()
        update()
    }
    private func update() {
        guard loaded, !retired else { return }
        let script = "window.__k12?.(\(policy.paused ? "true" : "false"),\(max(1,policy.fps)))"
        if script != lastSent {
            lastSent = script
            browser.evaluateJavaScript(script, completionHandler: nil)
        }
    }
    func webView(_ webView: WKWebView, decidePolicyFor navigationAction: WKNavigationAction,
                 decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
        let onlyPage = navigationAction.targetFrame?.isMainFrame == true &&
            navigationAction.request.url?.standardizedFileURL == file
        decisionHandler(onlyPage ? .allow : .cancel)
    }
    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        guard !retired else { return }
        loaded = true
        if policy.paused {
            // The first frame remains visible when a paused scene is selected.
            DispatchQueue.main.asyncAfter(deadline: .now()+0.12) { [weak self] in
                self?.update(); self?.framePresented()
            }
        } else { update(); framePresented() }
    }
    func webView(_ webView: WKWebView, didFail navigation: WKNavigation!, withError error: Error) { fail(error.localizedDescription) }
    func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) { fail(error.localizedDescription) }
    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
        guard !retired else { return }
        guard !crashed else { fail(tr("网页场景已停止。请切换壁纸后重试。", "This page stopped. Switch scenes and try again.")); return }
        crashed = true; start()
    }
    override func retire() {
        startup?.cancel(); startup = nil
        browser.navigationDelegate = nil
        browser.stopLoading()
        browser.removeFromSuperview()
        super.retire()
    }
}
