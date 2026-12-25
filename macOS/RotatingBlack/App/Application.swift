import AppKit
import SwiftUI
import Combine

@main
struct RotatingBlackApplication {
    @MainActor static func main() {
        let app = NSApplication.shared
        if let identifier = Bundle.main.bundleIdentifier,
           let first = NSRunningApplication.runningApplications(withBundleIdentifier: identifier)
            .first(where: { $0.processIdentifier != ProcessInfo.processInfo.processIdentifier && !$0.isTerminated }) {
            first.activate(options: [])
            return
        }
        let delegate = ApplicationDelegate()
        app.delegate = delegate
        app.setActivationPolicy(.accessory)
        withExtendedLifetime(delegate) { app.run() }
    }
}

@MainActor
final class ApplicationDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate, NSMenuDelegate, NSMenuItemValidation {
    private var panel: NSWindow?
    private var helpPanel:NSPanel?
    private var guideChange:AnyCancellable?
    private var readyForFiles=false
    private var incoming:[URL]=[]
    private var deferredOpen:AnyCancellable?
    private var drainingExit = false
    private var exitWithoutSaving=false
    // An approval is single-use and belongs to one exact draft revision.
    private var approvedDiscard: UInt64?
    private var status: NSStatusItem?
    private let temporary = ProcessInfo.processInfo.arguments.contains("--k12-transient")
    private lazy var model:Controller = {
        return Controller(store:ProfileStore(transient:temporary))
    }()

    func applicationDidFinishLaunching(_ notification: Notification) {
        buildApplicationMenu()
        guideChange=model.$guideOpen.removeDuplicates().receive(on:DispatchQueue.main)
            .sink { [weak self] _ in self?.syncGuide() }
        let icon = NSStatusBar.system.statusItem(withLength:NSStatusItem.squareLength)
        status = icon
        let graphic = NSImage(systemSymbolName:"circle.hexagongrid",accessibilityDescription:"Rotating Black")
        graphic?.size = NSSize(width:18,height:18)
        graphic?.isTemplate = true
        icon.button?.image = graphic
        icon.button?.setAccessibilityLabel("Rotating Black")
        let menu = NSMenu()
        menu.delegate = self
        icon.menu = menu
        model.didChange = { [weak self] in self?.updateIcon() }
        model.start()
        let shouldPresent = !incoming.isEmpty || model.profile.firstRun || model.activeCount == 0 || model.alert != nil ||
            ProcessInfo.processInfo.arguments.contains("--show-library")
        if shouldPresent {
            showPanel()
            model.change { $0.firstRun = false }
        }
        readyForFiles=true
        openIncoming()
        if temporary {
            print("Rotating Black transient: \(model.screens.count) display(s); panel=\(panel?.windowNumber ?? -1)")
            fflush(stdout)
        }
    }

    /// Finder and Open With can deliver a document before didFinishLaunching.
    /// A single project opens in Studio without making a copy or touching the
    /// original. Batch openings follow the normal non-destructive import path.
    func application(_ application:NSApplication,open urls:[URL]) {
        for url in urls where url.isFileURL && !incoming.contains(url) {incoming.append(url)}
        openIncoming()
    }
    private func openIncoming() {
        guard readyForFiles,!incoming.isEmpty,!drainingExit else {return}
        if model.studio.busy || model.importing {
            if deferredOpen==nil {
                deferredOpen=Publishers.CombineLatest(model.studio.$busy,model.$importing)
                    .filter{!$0.0 && !$0.1}.prefix(1).receive(on:DispatchQueue.main)
                    .sink { [weak self] _ in
                        self?.deferredOpen=nil
                        self?.openIncoming()
                    }
            }
            return
        }
        let urls=incoming;incoming=[]
        showPanel()
        if urls.count==1,let file=urls.first,file.pathExtension.lowercased()=="rbscene" {
            model.studio.open(file) { [weak self] in self?.model.navigate(.studio) }
        } else {
            model.importFiles(urls)
        }
    }

    private func updateIcon() {
        let item = model.activeItem?.displayName ?? tr("原有桌面","System desktop")
        let scope=model.screens.count>1 ? tr("\(model.activeCount) 块屏幕启用","\(model.activeCount) active display(s)")+" · "+(model.display?.name ?? "")+" · " : ""
        status?.button?.toolTip = "Rotating Black · \(scope)\(item) · \(model.status)"
        if let problem=model.menuIssue {status?.button?.toolTip?.append("\n"+model.issueTitle(problem))}
        if let failure=model.saveIssue {status?.button?.toolTip?.append("\n"+failure)}
        status?.button?.appearsDisabled = model.allPaused && model.activeCount > 0
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        showPanel(); return true
    }

    @objc private func showPanel() {
        if let panel {
            panel.deminiaturize(nil)
            NSApp.activate()
            panel.makeKeyAndOrderFront(nil)
            return
        }
        let available=NSScreen.main?.visibleFrame.size ?? CGSize(width:1200,height:870)
        let height=min(812,max(650,available.height-26))
        let width=min(height<775 ? 1032.0 : 1160.0,max(1010,available.width-26))
        let frame=NSRect(x:0,y:0,width:width,height:height)
        let window = NSWindow(contentRect:frame,styleMask:[.titled,.closable,.miniaturizable,.resizable,.fullSizeContentView],backing:.buffered,defer:false)
        window.isReleasedWhenClosed = false
        window.title = "Rotating Black"
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true
        window.isMovableByWindowBackground = true
        window.tabbingMode = .disallowed
        window.collectionBehavior = [.fullScreenPrimary]
        window.minSize = NSSize(width:1010,height:650)
        window.delegate = self
        window.contentView = NSHostingView(rootView: Workspace(model:model))
        window.setContentSize(frame.size)
        window.center()
        if !temporary { window.setFrameAutosaveName("K12ControlCenter") }
        self.panel = window
        model.windowVisible = true
        NSApp.activate()
        window.makeKeyAndOrderFront(nil)
    }
    @objc private func settings() { model.navigate(.preferences); showPanel() }
    @objc private func showLibrary() { model.navigate(.gallery); showPanel() }
    @objc private func importFile() { showPanel(); if model.section == .studio {model.studio.selectFile()} else {model.showImportPanel()} }
    @objc private func findWallpaper() {
        guard panel?.attachedSheet==nil else {return}
        if model.enlarged {model.enlarged=false}
        if !model.section.isCollection {model.navigate(.gallery)}
        if panel?.isKeyWindow != true {showPanel()}
        panel?.contentView?.layoutSubtreeIfNeeded()
        model.requestSearch()
    }
    // A document-modal guide. Its presentation lifetime belongs to this window.
    private func syncGuide() {
        guard let panel else {return}
        guard model.guideOpen else {
            if let current=helpPanel,panel.attachedSheet === current {panel.endSheet(current)}
            return
        }
        guard helpPanel == nil,panel.attachedSheet == nil else {return}
        let sheet=NSPanel(contentRect:NSRect(x:0,y:0,width:610,height:425),styleMask:[.titled,.fullSizeContentView],
                          backing:.buffered,defer:false)
        sheet.isReleasedWhenClosed=false
        sheet.title=tr("Rotating Black 使用指南","Rotating Black User Guide")
        sheet.titleVisibility = .hidden
        sheet.titlebarAppearsTransparent=true
        sheet.appearance=panel.appearance
        sheet.contentView=NSHostingView(rootView:GuideSheet(model:model))
        sheet.setContentSize(NSSize(width:610,height:425))
        helpPanel=sheet
        panel.beginSheet(sheet) { [weak self,weak sheet] _ in
            guard let self, let sheet, self.helpPanel === sheet else { return }
            sheet.contentView=nil
            self.helpPanel=nil
            if self.model.guideOpen {self.model.guideOpen=false}
        }
    }
    @objc private func showGuide() {
        guard panel?.attachedSheet == nil else {return}
        showPanel()
        model.showGuide()
    }
    @objc private func closePanel() {
        if model.guideOpen { model.guideOpen=false;return }
        panel?.performClose(nil)
    }
    @objc private func quit() { NSApp.terminate(nil) }

    func windowDidChangeOcclusionState(_ notification: Notification) {
        guard let window = notification.object as? NSWindow, window === panel else { return }
        let visible = window.occlusionState.contains(.visible)
        if model.windowVisible != visible { model.windowVisible = visible }
    }
    func windowWillClose(_ notification: Notification) {
        guard let window = notification.object as? NSWindow, window === panel else { return }
        model.windowVisible = false
        model.searchFocus.cancel()
        panel = nil
        window.contentView = nil
        model.enlarged=false
        model.guideOpen=false
        // Release disposable decoded covers only. Keep the user's Studio
        // draft, undo history, downloads and running wallpapers intact.
        Poster.discardMemory()
        let shelf=model.discovery.shelf
        Task {
            await shelf.discardMemory()
            await PosterAtelier.shared.discardMemory()
        }
        model.flush()
    }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }
    func applicationShouldTerminate(_ sender:NSApplication) -> NSApplication.TerminateReply {
        if drainingExit {return .terminateCancel}
        let approvedRevision=approvedDiscard
        approvedDiscard=nil
        if model.studio.busy {
            showPanel()
            model.inform(tr("正在保存或载入作品，请稍候再退出。","Please finish loading or saving before quitting."))
            return .terminateCancel
        }
        if model.discovery.active>0 {
            let alert=NSAlert()
            alert.messageText=tr("下载还没有完成","Downloads are still in progress")
            alert.informativeText=tr("现在退出会取消未完成的下载，已完成的壁纸不受影响。","Quitting now cancels unfinished downloads. Saved artwork is safe.")
            alert.addButton(withTitle:tr("继续下载","Keep downloading"))
            alert.addButton(withTitle:tr("退出","Quit"))
            if alert.runModal() != .alertSecondButtonReturn {return .terminateCancel}
        }
        if model.studio.dirty && approvedRevision != model.studio.activity {
            model.navigate(.studio);showPanel()
            if !model.studio.approveReplacement(quitting:true) {return .terminateCancel}
        }
        if model.transactionsPending {
            if model.importing {
                model.inform(tr("正在完成本地导入，完成后会自动退出。","Finishing local imports before quitting."))
            }
            // NSApplication.terminate can be invoked on a main-actor task.
            // .terminateLater enters a nested event loop there; waiting on
            // another main-actor task can deadlock. Cancel this request, drain
            // each transaction normally and issue the already-approved quit.
            let revision=model.studio.activity
            drainingExit=true
            Task { [weak self] in
                guard let self else {return}
                let ok=await self.model.finishTransactions()
                self.drainingExit=false
                // Editing remains responsive while local media is copied.
                // Never let an earlier quit request outrun a later edit, save,
                // opening panel or Finder document event.
                let unchanged = self.model.studio.activity == revision && !self.model.studio.busy
                if ok && unchanged && self.incoming.isEmpty && !self.model.transactionsPending {
                    self.approvedDiscard=revision
                    sender.terminate(nil)
                } else {
                    self.showPanel()
                    if !unchanged {
                        if self.model.studio.dirty {self.model.navigate(.studio)}
                        self.model.inform(tr("创作室有新操作，已取消退出。","Quit cancelled because you resumed work in Studio."))
                    }
                    self.openIncoming()
                }
            }
            return .terminateCancel
        }
        return checkSavedBeforeQuit { problem in
            let alert=NSAlert()
            alert.alertStyle = .warning
            alert.messageText=tr("要先保存更改吗？","Save changes before quitting?")
            alert.informativeText=problem+"\n\n"+tr("直接退出后，下次打开可能恢复上一次保存的壁纸和设置。请检查可用空间，或稍后再试。","Quitting now may bring back the previously saved wallpaper and settings on the next launch. Check free disk space or try again later.")
            alert.addButton(withTitle:tr("重试保存","Retry Save"))
            alert.addButton(withTitle:tr("取消退出","Cancel")).keyEquivalent="\u{1b}"
            alert.addButton(withTitle:tr("仍然退出","Quit Without Saving")).hasDestructiveAction=true
            switch alert.runModal() {
            case .alertFirstButtonReturn: return .retry
            case .alertThirdButtonReturn: return .discard
            default: return .stay
            }
        }
    }

    private enum UnsavedDecision {case retry,stay,discard}
    /// A deferred slider write must not turn a menu Stop into a silent
    /// reactivation on the next launch. Make failures actionable before
    /// applicationWillTerminate, while cancellation is still possible.
    private func checkSavedBeforeQuit(choose:(String)->UnsavedDecision) -> NSApplication.TerminateReply {
        exitWithoutSaving=false
        while !model.flush(report:false) {
            let edition=model.profile, revision=model.studio.activity
            let decision=choose(model.saveIssue ?? tr("更改尚未保存。","Changes haven't been saved."))
            guard model.profile==edition,model.studio.activity==revision,!model.studio.busy,
                  !model.transactionsPending,incoming.isEmpty else {return .terminateCancel}
            switch decision {
            case .stay:return .terminateCancel
            case .retry:continue
            case .discard:exitWithoutSaving=true;return .terminateNow
            }
        }
        return .terminateNow
    }
    func applicationWillTerminate(_ notification: Notification) {
        model.finish(save:!exitWithoutSaving)
        if let status { NSStatusBar.system.removeStatusItem(status) }
    }

    private func buildApplicationMenu() {
        let menu = NSMenu()
        func submenu(_ title: String) -> NSMenu {
            let entry = NSMenuItem(title:title,action:nil,keyEquivalent:"")
            let list = NSMenu(title:title)
            menu.addItem(entry);entry.submenu=list
            return list
        }
        let app = submenu("Rotating Black")
        let settings = app.addItem(withTitle:tr("设置…","Settings…"),action:#selector(self.settings),keyEquivalent:",")
        settings.target = self
        app.addItem(.separator())
        app.addItem(withTitle:tr("退出 Rotating Black","Quit Rotating Black"),action:#selector(NSApplication.terminate(_:)),keyEquivalent:"q")
        let file = submenu(tr("文件","File"))
        file.addItem(withTitle:tr("导入…","Import…"),action:#selector(importFile),keyEquivalent:"o").target=self
        file.addItem(withTitle:tr("关闭窗口","Close Window"),action:#selector(closePanel),keyEquivalent:"w").target=self
        let edit = submenu(tr("编辑","Edit"))
        edit.addItem(withTitle:tr("搜索壁纸…","Find Wallpaper…"),action:#selector(findWallpaper),keyEquivalent:"f").target=self
        edit.addItem(.separator())
        edit.addItem(withTitle:tr("撤销","Undo"),action:#selector(editUndo),keyEquivalent:"z").target=self
        let redo=edit.addItem(withTitle:tr("重做","Redo"),action:#selector(editRedo),keyEquivalent:"z")
        redo.target=self;redo.keyEquivalentModifierMask=[.shift,.command]
        edit.addItem(withTitle:tr("剪切","Cut"),action:#selector(NSText.cut(_:)),keyEquivalent:"x")
        edit.addItem(withTitle:tr("复制","Copy"),action:#selector(NSText.copy(_:)),keyEquivalent:"c")
        edit.addItem(withTitle:tr("粘贴","Paste"),action:#selector(NSText.paste(_:)),keyEquivalent:"v")
        edit.addItem(withTitle:tr("全选","Select All"),action:#selector(NSText.selectAll(_:)),keyEquivalent:"a")
        let view = submenu(tr("浏览","Browse"))
        view.addItem(withTitle:tr("预览上一张","Preview Previous"),action:#selector(previewPrevious),keyEquivalent:"[").target=self
        view.addItem(withTitle:tr("预览下一张","Preview Next"),action:#selector(previewNext),keyEquivalent:"]").target=self
        view.addItem(withTitle:tr("放大预览","Large Preview"),action:#selector(toggleLarge),keyEquivalent:"y").target=self
        let full=view.addItem(withTitle:tr("进入全屏幕","Enter Full Screen"),action:#selector(toggleFull),keyEquivalent:"f")
        full.target=self;full.keyEquivalentModifierMask=[.control,.command]
        let help=submenu(tr("帮助","Help"))
        let guide=help.addItem(withTitle:tr("Rotating Black 使用指南","Rotating Black User Guide"),action:#selector(showGuide),keyEquivalent:"/")
        guide.target=self
        NSApp.mainMenu = menu
        NSApp.helpMenu = help
    }

    @objc private func toggleLarge() {
        guard panel?.attachedSheet==nil else {return}
        panel?.makeFirstResponder(nil)
        model.togglePreviewSize()
    }
    @objc private func toggleFull() {panel?.toggleFullScreen(nil)}
    @objc private func previewPrevious() {model.browse(-1)}
    @objc private func previewNext() {model.browse(1)}
    private var textEditor:NSTextView? { NSApp.keyWindow?.firstResponder as? NSTextView }
    private var editingMask:Bool {NSApp.keyWindow === panel && model.section == .studio && !model.studio.busy}
    func validateMenuItem(_ menuItem:NSMenuItem) -> Bool {
        if menuItem.action == #selector(showGuide) || menuItem.action == #selector(findWallpaper) ||
           menuItem.action == #selector(importFile) || menuItem.action == #selector(settings) {
            return panel?.attachedSheet == nil
        }
        if menuItem.action == #selector(toggleLarge) {
            menuItem.title=model.enlarged ? tr("退出放大预览","Leave Large Preview"):tr("放大预览","Large Preview")
            return panel != nil && NSApp.keyWindow === panel && panel?.attachedSheet==nil && model.section.isCollection
        }
        if menuItem.action == #selector(toggleFull) {
            menuItem.title=panel?.styleMask.contains(.fullScreen)==true ? tr("退出全屏幕","Exit Full Screen"):tr("进入全屏幕","Enter Full Screen")
            return panel != nil && NSApp.keyWindow === panel && panel?.attachedSheet==nil
        }
        if menuItem.action == #selector(previewPrevious) || menuItem.action == #selector(previewNext) {
            return panel != nil && NSApp.keyWindow === panel && panel?.attachedSheet==nil &&
                   model.section.isCollection && !model.collection.isEmpty
        }
        if menuItem.action == #selector(editUndo) {
            if let textEditor {return textEditor.undoManager?.canUndo == true}
            return editingMask && model.studio.canUndo
        }
        if menuItem.action == #selector(editRedo) {
            if let textEditor {return textEditor.undoManager?.canRedo == true}
            return editingMask && model.studio.canRedo
        }
        return true
    }
    @objc private func editUndo() {
        if let textEditor {textEditor.undoManager?.undo()}
        else if editingMask {model.studio.undo()}
    }
    @objc private func editRedo() {
        if let textEditor {textEditor.undoManager?.redo()}
        else if editingMask {model.studio.redo()}
    }

    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        menu.autoenablesItems = false
        @discardableResult
        func command(_ title: String, icon: String, action: Selector, key: String = "", in container: NSMenu? = nil) -> NSMenuItem {
            let item = NSMenuItem(title:title,action:action,keyEquivalent:key)
            item.image = NSImage(systemSymbolName:icon,accessibilityDescription:nil)
            item.target = self
            (container ?? menu).addItem(item)
            return item
        }
        if model.screens.count>1 {
            let title=tr("\(model.activeCount) / \(model.screens.count) 块屏幕已启用","\(model.activeCount) of \(model.screens.count) displays active")
            let summary=NSMenuItem(title:title,action:nil,keyEquivalent:"")
            summary.isEnabled=false;menu.addItem(summary)
            let target=command(model.display?.name ?? tr("目标显示器","Target display"),icon:"display.2",action:#selector(showLibrary))
            let monitors=NSMenu()
            target.submenu=monitors
            for screen in model.screens {
                let enabled=model.profile.plans[screen.id]?.enabled == true
                let child=command(screen.name,icon:enabled ? "play.circle" : "display",action:#selector(selectScreen(_:)),in:monitors)
                child.representedObject=screen.id
                child.state=screen.id==model.target ? .on : .off
            }
        }
        let heading = model.activeItem?.displayName ?? "Rotating Black"
        let header = NSMenuItem(title:"\(heading)  ·  \(model.status)",action:nil,keyEquivalent:"")
        header.isEnabled=false; menu.addItem(header)
        if model.saveIssue != nil {
            command(tr("更改未保存，点此重试","Changes not saved. Retry"),icon:"exclamationmark.triangle",action:#selector(retrySave))
        }
        if let issue=model.menuIssue {
            command(model.issueTitle(issue)+"…",icon:"exclamationmark.triangle",action:#selector(playbackHelp(_:))).representedObject=issue
        }
        command(tr("打开壁纸库…","Open Library…"),icon:"square.grid.2x2",action:#selector(showLibrary))
        menu.addItem(.separator())
        command(model.plan.enabled ? tr("停用当前屏幕","Stop on this display") : tr("启用当前屏幕","Start on this display"),icon:model.plan.enabled ? "stop.circle" : "play.circle",action:#selector(toggleDesktop(_:))).representedObject=menuTarget(model.plan.enabled)
        if model.hasTimedPlayback {
            command(model.allPaused ? tr("全部继续","Resume all") : tr("全部暂停","Pause all"),icon:model.allPaused ? "play" : "pause",action:#selector(pauseEverything(_:))).representedObject=model.allPaused
        }
        let playSingle=model.plan.queue.ids.count == 1 && model.plan.canPlayFromQueue
        let nextCommand=command(playSingle ? tr("立即播放","Play now") : tr("下一张","Next wallpaper"),
                icon:playSingle ? "play" : "forward.end",action:#selector(next(_:)))
        nextCommand.representedObject=menuTarget(model.plan.queue.ids)
        nextCommand.isEnabled=model.plan.queue.ids.isEmpty || model.plan.canPlayFromQueue
        let switcher = command(tr("快速切换","Switch wallpaper"),icon:"rectangle.stack",action:#selector(showLibrary))
        let list = NSMenu()
        switcher.submenu=list
        let quick=model.profile.quickChoices(playing:model.activeItem?.id)
        for item in quick {
            let icon=model.profile.favorites.contains(item.id) ? "heart.fill" : item.kind.icon
            let child = command(String(item.displayName.prefix(64)),icon:icon,action:#selector(pick(_:)),in:list)
            child.representedObject = menuTarget(item.id)
            child.state = model.activeItem?.id == item.id ? .on : .off
        }
        if quick.count < model.catalog.count {
            list.addItem(.separator())
            command(tr("查看全部…","Show All…"),icon:"square.grid.2x2",action:#selector(showLibrary),in:list)
        }
        let saved=model.profile.presets.filter {$0.choice.id == model.activeItem?.id}
        if model.activeItem?.kind == .orbit || !saved.isEmpty {
            let selector = command(tr("视觉预设","Presets"),icon:"circle.lefthalf.filled",action:#selector(showLibrary))
            let finishes = NSMenu()
            selector.submenu = finishes
            if model.activeItem?.kind == .orbit {
                for finish in Finish.allCases {
                    let child = command(finish.name,icon:"circle",action:#selector(swatch(_:)),in:finishes)
                    child.representedObject=menuTarget(finish)
                    child.state = model.plan.choice.look == finish.recipe ? .on : .off
                }
                if !saved.isEmpty {finishes.addItem(.separator())}
            }
            for preset in saved {
                let child=command(preset.name,icon:"slider.horizontal.3",action:#selector(savedLook(_:)),in:finishes)
                child.representedObject=MenuPreset(display:model.target,identifier:preset.id)
                child.state = model.plan.choice == preset.choice ? .on : .off
            }
        }
        if model.activeItem?.kind.allowsSpeed == true {
            let speed = command(tr("播放速度","Speed"),icon:"speedometer",action:#selector(showLibrary))
            let selector = NSMenu()
            speed.submenu=selector
            for value in [0.25,0.5,0.75,1,1.25,1.5,2] {
                let child = command("\(value)×",icon:"gauge.with.dots.needle.50percent",action:#selector(setSpeed(_:)),in:selector)
                child.representedObject = menuTarget(value)
                child.state = abs(model.plan.choice.look.speed-value) < 0.001 ? .on : .off
            }
        }
        if model.otherDisplaysActive { command(tr("停用全部壁纸","Stop all wallpapers"),icon:"stop",action:#selector(disableAll)) }
        menu.addItem(.separator())
        command(tr("设置…","Settings…"),icon:"gearshape",action:#selector(settings),key:",")
        command(tr("退出 Rotating Black","Quit Rotating Black"),icon:"power",action:#selector(quit),key:"q")
    }

    @objc private func retrySave() {
        guard model.saveIssue != nil else {return}
        if !model.flush(report:false) {
            showPanel()
            model.alert=model.saveIssue
        } else {model.inform(tr("更改已保存","Changes saved"))}
    }
    // AppKit can keep an open submenu alive across an automatic switch,
    // a display disconnect or a playback failure. A selection must never
    // become a different command on a different wallpaper or display.
    private struct MenuTarget<Value> {
        let display:String,work:String
        let enabled:Bool
        let value:Value
    }
    private func menuTarget<Value>(_ value:Value) -> MenuTarget<Value> {
        MenuTarget(display:model.target,work:model.plan.choice.id,enabled:model.plan.enabled,value:value)
    }
    private func menuValue<Value>(_ sender:NSMenuItem,_ type:Value.Type) -> Value? {
        guard let ref=sender.representedObject as? MenuTarget<Value>,ref.display==model.target,
              ref.work==model.plan.choice.id,ref.enabled==model.plan.enabled else {return nil}
        return ref.value
    }
    @objc private func toggleDesktop(_ sender:NSMenuItem) {
        guard let stop=menuValue(sender,Bool.self) else {return}
        if stop { model.disable() }
        else { model.startDisplay(model.target) }
    }
    @objc private func selectScreen(_ sender:NSMenuItem) {
        guard let id=sender.representedObject as? String else {return}
        model.selectDisplay(id)
    }
    @objc private func playbackHelp(_ sender:NSMenuItem) {
        guard let issue=sender.representedObject as? PlaybackIssue,model.currentIssue(issue),
              model.screens.contains(where:{$0.id==issue.screen}) else {return}
        if model.target != issue.screen {model.selectDisplay(issue.screen)}
        model.navigate(issue.rotating ? .queue : .gallery)
        showPanel()
    }
    @objc private func pauseEverything(_ sender:NSMenuItem) {
        guard let resume=sender.representedObject as? Bool,resume==model.allPaused,model.hasTimedPlayback else {return}
        model.toggleAll()
    }
    @objc private func next(_ sender:NSMenuItem) {
        guard let queue=menuValue(sender,[String].self),queue==model.plan.queue.ids else {return}
        model.advance()
    }
    @objc private func disableAll() { model.stopAll() }
    @objc private func pick(_ sender:NSMenuItem) {
        guard let id=menuValue(sender,String.self) else {return}
        model.applyTile(id)
    }
    private struct MenuPreset { let display:String; let identifier:UUID }
    @objc private func savedLook(_ sender:NSMenuItem) {
        guard let ref=sender.representedObject as? MenuPreset, ref.display==model.target,
              let preset=model.profile.presets.first(where:{$0.id==ref.identifier}),
              preset.choice.id==model.activeItem?.id else {return}
        model.setActiveLook(preset.choice.look)
    }
    @objc private func swatch(_ sender:NSMenuItem) {
        guard let finish=menuValue(sender,Finish.self) else {return}
        guard model.activeItem?.kind == .orbit else {return}
        model.setActiveLook(finish.recipe)
    }
    @objc private func setSpeed(_ sender:NSMenuItem) {
        guard let value=menuValue(sender,Double.self),
              model.activeItem?.kind.allowsSpeed==true else {return}
        var look = model.plan.choice.look
        look.speed = value
        model.setActiveLook(look)
    }
}
