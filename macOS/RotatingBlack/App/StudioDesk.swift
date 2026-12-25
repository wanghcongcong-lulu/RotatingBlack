import AppKit
import SwiftUI
import UniformTypeIdentifiers

enum StudioMode:String, CaseIterable, Identifiable {
    case preview, brush, erase
    var id:String {rawValue}
    var title:String {
        switch self { case .preview: return tr("预览","Preview"); case .brush: return tr("画笔","Brush"); case .erase: return tr("擦除","Erase") }
    }
    var icon:String {
        switch self { case .preview: return "play"; case .brush: return "paintbrush"; case .erase: return "eraser" }
    }
}

enum StudioSample {
    case midnight
    var title:String {tr("午夜来雪","Midnight Snow")}
    var symbol:String {"snowflake"}

    // Render an editable document locally from the built-in Nocturne shader.
    func project() throws -> StudioDocument {
        var look=Look.tide
        look.offset = -0.08;look.luminance=1.19;look.scale=0.94
        let image=try OrbitEngine.shared.get().still(width:2240,height:1400,look:look,seconds:17.4)
        var doc=try StudioDocument(photo:image,title:title)
        let w=Double(doc.mask.width),h=Double(doc.mask.height)
        doc.mask.draw(from:CGPoint(x:w*0.32,y:h*0.41),to:CGPoint(x:w*0.55,y:h*0.63),radius:h*0.48,layer:.breath,erase:false)
        doc.options.depth=23;doc.options.glow=18
        doc.options.breath=45;doc.options.speed=0.70
        doc.options.particles = .snow;doc.options.count=37
        doc.options.tint="#c1f3f5";doc.options.clock=false
        return doc
    }
}

/// Resolve a long-running save against its original intent, never against
/// whichever screen happens to be selected after encoding finishes.
struct StudioSaveIntent {
    let screen:String
    let section:SectionID
    let draft:Choice
    let apply:Bool
    var revision:UInt64=0
    func resolve(connected:[String],active:String,page:SectionID,preview:Choice,revision current:UInt64=0)
        -> (target:String?,follow:Bool,detached:Bool,superseded:Bool) {
        let present=connected.contains(screen)
        let superseded=revision != current
        return (apply && present && !superseded ? screen:nil,
                !superseded && screen==active && section==page && draft==preview,
                apply && !present,apply && superseded)
    }
}

/// A non-destructive workbench. The editor survives navigation and closing the
/// control center, while its GPU surface exists only when the page is visible.
@MainActor
final class StudioDesk: ObservableObject {
    @Published private(set) var document:StudioDocument?
    @Published private(set) var dirty=false
    /// The paint version below tracks texture uploads only. An exit approval
    /// must also expire for title edits, option changes and file operations.
    private(set) var activity:UInt64=0
    @Published private(set) var busy=false {
        didSet {
            if busy && !oldValue {activity &+= 1}
            if !busy && clearRetiredDocument {
                clearRetiredDocument=false
                clearIfClean()
            }
        }
    }
    @Published private(set) var version:UInt64=0
    @Published var paused=false
    @Published var mode:StudioMode = .preview { didSet { lastPoint=nil } }
    @Published var layer:MotionLayer = .water { didSet { lastPoint=nil } }
    @Published var diameter=58.0
    @Published var issue:String?
    private var previous:[MotionMask]=[]
    private var future:[MotionMask]=[]
    private var lastPoint:CGPoint?
    private var preparedDemo=false
    private var latestSavedID:String?
    // A photo can be an editing source but never an already saved .rbscene.
    // Retire a pending open on removal, even if the item is restored before
    // decoding finishes. A later explicit open is a new user decision.
    private var openingSourceID:String?
    func cancelPendingLibraryOpen() {openingSourceID=nil}
    private var displayedSourceID:String?
    private var clearRetiredDocument=false
    private var cleanTitle:String?
    private var cleanOptions:StudioOptions?
    private var cleanPixels:[UInt8]?
    var onExport:((String)->Void)?
    var canUndo:Bool { !previous.isEmpty }
    var canRedo:Bool { !future.isEmpty }
    var title:Binding<String> {
        Binding(get:{self.document?.title ?? ""},set:{ v in
            guard self.document != nil, !self.busy else {return}
            let new=String(v.prefix(60))
            guard self.document?.title != new else {return}
            self.document?.title=new
            self.markEdited()
        })
    }
    func option<T:Equatable>(_ path:WritableKeyPath<StudioOptions,T>) -> Binding<T> {
        Binding(get:{ self.document?.options[keyPath:path] ?? StudioOptions()[keyPath:path] },set:{ value in
            guard self.document != nil, !self.busy else {return}
            guard self.document?.options[keyPath:path] != value else {return}
            self.document?.options[keyPath:path]=value
            self.markEdited()
        })
    }
    var tint:Binding<Color> {
        Binding(get:{
            let c=self.document?.options.rgb ?? StudioOptions().rgb
            return Color(.sRGB,red:Double(c.x),green:Double(c.y),blue:Double(c.z))
        },set:{color in
            guard !self.busy, self.document != nil, let rgb=NSColor(color).usingColorSpace(.sRGB) else {return}
            self.document?.options.tint=String(format:"#%02x%02x%02x",Int((rgb.redComponent*255).rounded().clamped(to:0...255)),Int((rgb.greenComponent*255).rounded().clamped(to:0...255)),Int((rgb.blueComponent*255).rounded().clamped(to:0...255)))
            self.markEdited()
        })
    }
    /// Use a copy-on-write baseline, independent of the undo stack. Undoing a
    /// stroke must not forget an unrelated title change. A return to precisely
    /// the persisted state can reuse its library edition without a duplicate.
    private func rememberClean(_ doc:StudioDocument, libraryID:String?) {
        cleanTitle=doc.title;cleanOptions=doc.options
        cleanPixels=doc.mask.pixels
        latestSavedID=libraryID
        displayedSourceID=libraryID
        if libraryID != nil {clearRetiredDocument=false}
        dirty=false
    }
    private func reconcile() {
        guard let doc=document else {return}
        let changed=doc.title != cleanTitle || doc.options != cleanOptions || doc.mask.pixels != cleanPixels
        if changed != dirty {dirty=changed}
    }
    private func markEdited(drawing:Bool=false) {
        activity &+= 1
        if drawing {
            // Compare the full mask at stroke boundaries, never per mouse move.
            if !dirty {dirty=true}
        } else {reconcile()}
    }

    private func replace(_ value:StudioDocument, openingLayer:MotionLayer, libraryID:String?=nil) {
        clearRetiredDocument=false
        document=value
        preparedDemo=true
        previous.removeAll();future.removeAll()
        rememberClean(value,libraryID:libraryID)
        paused=false;mode = .preview;layer=openingLayer;lastPoint=nil
        version &+= 1
        issue=nil
    }
    func forgetLibraryEdition(_ id:String) {
        if openingSourceID==id {openingSourceID=nil}
        guard displayedSourceID==id || latestSavedID==id else {return}
        // A new edit is still the user's work. Only drop an unchanged copy
        // and its undo buffers, never carry a removed UUID into a later save.
        displayedSourceID=nil;latestSavedID=nil
        guard !dirty else {return}
        if busy {clearRetiredDocument=true} else {clearIfClean()}
    }
    func clearIfClean() {
        guard !dirty,!busy else {return}
        previous.removeAll();future.removeAll()
        document=nil;preparedDemo=false;lastPoint=nil
        clearRetiredDocument=false;displayedSourceID=nil
        cleanTitle=nil;cleanOptions=nil;cleanPixels=nil;latestSavedID=nil
    }
    func approveReplacement(quitting:Bool=false) -> Bool {
        guard !busy else { return false }
        guard dirty else {return true}
        let alert=NSAlert()
        alert.messageText=tr("保留创作中的改动？","Keep your work in progress?")
        alert.informativeText=tr("这份草稿还没有保存到壁纸库或工程文件。","This draft hasn’t been saved to your library or a project file.")
        alert.addButton(withTitle:tr("继续编辑","Keep editing"))
        let discard=alert.addButton(withTitle:quitting ? tr("放弃并退出","Discard and Quit") : tr("放弃并打开","Discard and Open"))
        discard.hasDestructiveAction=true
        return alert.runModal() == .alertSecondButtonReturn
    }

    func demoIfNeeded() async {
        if document==nil && !busy && !preparedDemo { await loadDemo() }
    }
    func loadDemo(_ sample:StudioSample = .midnight) async {
        guard approveReplacement() else {return}
        busy=true; defer {busy=false}
        do {
            let doc=try await Task.detached(priority:.userInitiated) {try sample.project()}.value
            replace(doc,openingLayer:.breath)
        } catch { issue=error.localizedDescription }
    }
    func selectFile() {
        guard !busy else {return}
        busy=true
        let panel=NSOpenPanel()
        panel.allowsMultipleSelection=false
        panel.canChooseDirectories=false
        panel.allowedContentTypes=[.image,MediaLibrary.sceneType,.json,.html]
        panel.title=tr("打开照片或动态壁纸工程","Open a photo or wallpaper project")
        panel.message=tr("选择照片、.rbscene 或 Rotating Black 导出的 HTML。只读取工程数据。","Choose a photo, .rbscene, or HTML exported by Rotating Black. Only project data is read.")
        panel.prompt=tr("打开","Open")
        let done:(NSApplication.ModalResponse)->Void={ [weak self] response in
            guard let self else {return}
            self.busy=false
            if response == .OK,let url=panel.url {self.open(url)}
        }
        if let window=NSApp.keyWindow {panel.beginSheetModal(for:window,completionHandler:done)}
        else {panel.begin(completionHandler:done)}
    }
    func open(_ url:URL, libraryID:String?=nil,photoTitle:String?=nil,sourceID:String?=nil,
              then afterLoad:(()->Void)?=nil) {
        guard approveReplacement() else {return}
        let source=sourceID ?? libraryID
        openingSourceID=source
        busy=true
        Task {
            defer {openingSourceID=nil;busy=false}
            guard source==openingSourceID else {return}
            do {
                let (doc,openingLayer)=try await Task.detached(priority:.userInitiated) {
                    var project=try StudioDocument.load(url:url)
                    // Managed copies are named content.jpg, not the user's title.
                    // Change only new photo projects before setting the clean snapshot.
                    if let photoTitle,!photoTitle.isEmpty,libraryID==nil {
                        project.title=String(photoTitle.prefix(60))
                    }
                    return (project,project.mask.openingLayer)
                }.value
                guard source==openingSourceID else {return}
                replace(doc,openingLayer:openingLayer,libraryID:libraryID)
                displayedSourceID=source
                afterLoad?()
            } catch {
                if source==openingSourceID {issue=error.localizedDescription}
            }
        }
    }
    private func record() {
        guard let mask=document?.mask else {return}
        if previous.count>=10 {previous.removeFirst()}
        previous.append(mask)
        future.removeAll()
    }
    func beginOrMove(_ location:CGPoint,in size:CGSize) {
        guard !busy,mode != .preview,size.width>1,size.height>1,let w=document?.mask.width,let h=document?.mask.height else {return}
        let px=Double(w)*location.x/size.width
        let py=Double(h)*location.y/size.height
        let pt=CGPoint(x:px.clamped(to:0...Double(w-1)),y:py.clamped(to:0...Double(h-1)))
        if lastPoint==nil {record()}
        let start=lastPoint ?? pt
        document?.mask.draw(from:start,to:pt,radius:diameter*Double(w)/size.width/2,layer:layer,erase:mode == .erase)
        lastPoint=pt
        markEdited(drawing:true)
        version &+= 1
    }
    func endStroke() {lastPoint=nil;reconcile()}
    func fill(_ value:Bool) {
        guard !busy,document != nil else {return}
        record()
        document?.mask.fill(layer,value)
        markEdited(); version &+= 1
        mode=value ? .preview : .brush
    }
    func undo() {
        guard !busy,let current=document?.mask,let snapshot=previous.popLast() else { return }
        future.append(current)
        document?.mask=snapshot; markEdited(); version &+= 1; lastPoint=nil
    }
    func redo() {
        guard !busy,let current=document?.mask,let snapshot=future.popLast() else { return }
        previous.append(current)
        document?.mask=snapshot; markEdited(); version &+= 1; lastPoint=nil
    }
    func requestCommit(model:Controller,apply:Bool) {
        let intent=StudioSaveIntent(screen:model.target,section:model.section,draft:model.draft,apply:apply,revision:model.orders.marker(model.target))
        Task {await commit(model:model,apply:apply,origin:intent)}
    }
    func commit(model:Controller,apply:Bool, origin:StudioSaveIntent?=nil) async {
        guard !busy,let doc=document else {return}
        let intent=origin ?? StudioSaveIntent(screen:model.target,section:model.section,draft:model.draft,apply:apply,revision:model.orders.marker(model.target))
        guard !model.store.locked else {issue=ImportIssue.locked.localizedDescription;return}
        busy=true;defer {busy=false}
        do {
            let item:Artwork
            if !dirty,let latestSavedID,let existing=model.profile.item(latestSavedID) {
                item=existing
            } else {
                item=try await MediaLibrary.saveScene(doc,to:model.store.directory)
                try model.adopt(item)
            }
            rememberClean(doc,libraryID:item.id)
            let result=intent.resolve(connected:model.screens.map(\.id),active:model.target,page:model.section,preview:model.draft,
                                      revision:model.orders.marker(intent.screen))
            if result.follow {
                model.navigate(.gallery);model.choose(item.id)
            }
            if let target=result.target {
                model.apply(model.profile.choice(for:item.id,on:target),to:target,follow:result.follow)
            } else if result.superseded {
                model.inform(tr("作品已保存。已保留你刚选择的播放状态。","Saved. Your newer playback choice was kept."))
            } else if result.detached {
                model.inform(tr("作品已保存。原显示器已断开，未更改其他桌面。","Saved. The original display disconnected; no other desktop was changed."))
            } else {
                model.inform(tr("已存到壁纸库，可随时继续编辑。","Saved to your library. You can edit it again anytime."))
            }
        } catch {issue=error.localizedDescription}
    }

    // A save sheet belongs to the document that opened it. Hold Studio's
    // file-operation lock continuously, so that Finder's next Open event
    // is queued until the chosen snapshot is written (or the sheet cancels).
    struct ExportTicket {
        fileprivate let document:StudioDocument
        fileprivate let revision:UInt64
    }
    private var pendingExport:UInt64?
    func beginExport() -> ExportTicket? {
        guard !busy,let document else {return nil}
        busy=true
        pendingExport=activity
        return ExportTicket(document:document,revision:activity)
    }
    func export(to url:URL, asHTML:Bool) async throws {
        guard let ticket=beginExport() else {throw StudioProblem.noPhoto}
        try await finishExport(ticket,to:url,asHTML:asHTML)
    }
    func finishExport(_ ticket:ExportTicket,to destination:URL?,asHTML:Bool) async throws {
        guard busy,pendingExport==ticket.revision else {throw StudioProblem.noPhoto}
        pendingExport=nil
        defer {busy=false}
        guard let url=destination else {return}
        let doc=ticket.document
        guard document?.identity==doc.identity,activity==ticket.revision else {throw StudioProblem.noPhoto}
        try await Task.detached(priority:.userInitiated) {
            let data:Data
            if asHTML {
                guard let player=Bundle.main.url(forResource:"OfflinePlayer",withExtension:"js",subdirectory:"Scenes") else {throw StudioProblem.missingPlayer}
                data=try doc.standaloneHTML(player:player)
            } else {data=try doc.encodeProject()}
            let hasAccess=url.startAccessingSecurityScopedResource()
            defer { if hasAccess {url.stopAccessingSecurityScopedResource()} }
            try data.write(to:url,options:.atomic)
        }.value
        if !asHTML {
            // Exporting an edit does not overwrite the older library item.
            rememberClean(doc,libraryID:dirty ? nil:latestSavedID)
        }
        onExport?(url.lastPathComponent)
    }

    func export(asHTML:Bool) {
        guard let ticket=beginExport() else {return}
        let doc=ticket.document
        let panel=NSSavePanel()
        panel.nameFieldStringValue=asHTML ? "index.html" : doc.filename+".rbscene"
        panel.allowedContentTypes=asHTML ? [.html] : [MediaLibrary.sceneType]
        panel.canCreateDirectories=true
        panel.isExtensionHidden=false
        panel.title=asHTML ? tr("导出独立网页壁纸","Export offline wallpaper") : tr("保存可编辑工程","Save editable project")
        let done:(NSApplication.ModalResponse)->Void={ [weak self] response in
            guard let self else {return}
            let destination=response == .OK ? panel.url:nil
            Task {
                do {try await self.finishExport(ticket,to:destination,asHTML:asHTML)}
                catch {self.issue=error.localizedDescription}
            }
        }
        if let window=NSApp.keyWindow {panel.beginSheetModal(for:window,completionHandler:done)}
        else {panel.begin(completionHandler:done)}
    }
}
