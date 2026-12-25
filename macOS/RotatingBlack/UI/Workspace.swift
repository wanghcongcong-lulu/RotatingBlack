import AppKit
import SwiftUI
import UniformTypeIdentifiers

struct FrostedRail: NSViewRepresentable {
    func makeNSView(context: Context) -> NSVisualEffectView {
        let view = NSVisualEffectView()
        view.material = .sidebar
        view.blendingMode = .behindWindow
        view.state = .followsWindowActiveState
        return view
    }
    func updateNSView(_ nsView: NSVisualEffectView, context: Context) {}
}

struct PreviewPanel: NSViewRepresentable {
    let item: Artwork
    let directory: URL
    let look: Look
    let policy: RuntimePolicy
    let retryToken:UInt64
    let onResult: (String?) -> Void

    final class Coordinator {
        var lastRetry:UInt64=0
    }
    func makeCoordinator()->Coordinator {Coordinator()}
    func makeNSView(context: Context) -> SceneHost {SceneHost()}
    func updateNSView(_ host: SceneHost, context: Context) {
        // One asynchronous result, positive or negative, belongs to a
        // specific renderer. Ignore callbacks after a retry or dismantle.
        let report: (String?)->Void = { [weak host] text in
            guard let serial=host?.generation else {return}
            DispatchQueue.main.async { [weak host] in
                guard let host,host.generation==serial,host.failed==(text != nil) else {return}
                onResult(text)
            }
        }
        host.failure={report($0)}
        host.ready={report(nil)}
        let restart=context.coordinator.lastRetry != retryToken
        context.coordinator.lastRetry=retryToken
        host.show(item,directory:directory,look:look,policy:policy,retry:restart)
    }
    static func dismantleNSView(_ host: SceneHost, coordinator: Coordinator) {
        host.failure=nil;host.ready=nil
        host.clear()
    }
}

@MainActor
private enum PosterCache {
    static let cache: NSCache<NSURL,NSImage> = {
        let c = NSCache<NSURL,NSImage>()
        c.totalCostLimit = 12*1024*1024
        c.countLimit = 100
        return c
    }()
    static func poster(at url: URL) -> NSImage? {
        if let image = cache.object(forKey: url as NSURL) { return image }
        guard let src = try? ImageCodec.source(url),
              let raster = try? ImageCodec.thumbnail(src,maxEdge: 456) else { return nil }
        let image = NSImage(cgImage: raster,size: .zero)
        cache.setObject(image,forKey: url as NSURL,cost: raster.bytesPerRow*raster.height)
        return image
    }
}

struct Poster: View {
    @MainActor static func discardMemory() {
        PosterCache.cache.removeAllObjects()
    }
    let item: Artwork
    let directory: URL
    var radius: CGFloat = 9
    var look: Look? = nil
    var reference: CGSize? = nil
    var monitor = false
    @State private var rendered:(item:String,image:NSImage)?
    private var request:PosterRecipe? { PosterRecipe(item,look ?? .original,reference) }
    private var aspect:CGFloat {
        guard monitor,let reference,reference.width>0,reference.height>0 else {return 16.0/9.0}
        return reference.width/reference.height
    }
    @ViewBuilder private func display(_ image:NSImage) -> some View {
        switch item.kind.allowsFraming ? look?.framing ?? .fill : .fill {
        case .fill: Image(nsImage:image).resizable().scaledToFill()
        case .fit: Image(nsImage:image).resizable().scaledToFit()
        case .stretch: Image(nsImage:image).resizable()
        }
    }
    var body: some View {
        Rectangle()
            .fill(Color.black)
            .aspectRatio(aspect, contentMode: .fit)
            .overlay {
                if request != nil, let rendered, rendered.item==item.id {
                    display(rendered.image)
                } else if let url = item.posterURL(in:directory),let image = PosterCache.poster(at:url) {
                    display(image)
                } else {
                    Image(systemName:item.kind.icon).foregroundStyle(.white.opacity(0.65)).font(.title2)
                }
            }
            .overlay {
                if let look {
                    if look.dim > 0 { Color.black.opacity(look.dim) }
                    if look.margin > 0 {
                        LinearGradient(stops:[.init(color:.clear,location:0),
                                              .init(color:.black.opacity(0.08),location:0.42),
                                              .init(color:.black.opacity(0.86),location:1)],
                                       startPoint:UnitPoint(x:0.47,y:0.5),endPoint:.trailing)
                            .opacity(look.margin)
                    }
                }
            }
            .clipShape(RoundedRectangle(cornerRadius: radius,style: .continuous))
            .overlay {RoundedRectangle(cornerRadius:radius,style:.continuous).strokeBorder(.primary.opacity(0.09),lineWidth:0.6)}
            .accessibilityHidden(true)
            .task(id:request) {
                guard let request else { rendered=nil;return }
                // A slider drag should not enqueue one readback per event.
                do {try await Task.sleep(nanoseconds:120_000_000)} catch {return}
                guard let image=await PosterAtelier.shared.image(for:request), !Task.isCancelled else {return}
                rendered=(item.id,NSImage(cgImage:image,size:.zero))
            }
    }
}

struct Workspace: View {
    @ObservedObject var model: Controller
    @State private var removal: Artwork?
    @State private var dragOver = false
    @State private var rebuilding = false
    var body: some View {
        HStack(spacing: 0) {
            if !model.enlarged {
                Rail(model:model)
                    .frame(width: 183)
                    .background(FrostedRail().ignoresSafeArea())
                Divider()
            }
            VStack(spacing:0) {
                if model.enlarged {PreviewStrip(model:model)}
                else {Header(model:model);Divider()}
                if model.store.locked {
                    HStack(spacing:11) {
                        Label(tr("资料库只读，本次调整不会保存。","Library read-only. Changes won’t be saved."),systemImage:"lock.fill")
                        Spacer()
                        Button(tr("在访达中查看","Show in Finder")) {NSWorkspace.shared.open(model.store.libraryFolder)}
                        if model.store.repair != nil {
                            Button(tr("检查恢复方案…","Review recovery…")) {rebuilding=true}
                                .buttonStyle(.borderedProminent)
                        }
                    }
                    .font(.callout).controlSize(.small)
                    .padding(.horizontal,20).padding(.vertical,8).background(.orange.opacity(0.12))
                    Divider()
                }
                if let issue=model.playbackIssue { PlaybackBanner(model:model,issue:issue); Divider() }
                Group {
                    switch model.section {
                    case .gallery,.favorites,.recent:
                        Gallery(model:model, removal:$removal)
                    case .studio: StudioPane(model:model,desk:model.studio)
                    case .discover: DiscoverPane(model:model,source:model.discovery)
                    case .queue: QueuePane(model:model)
                    case .screens: ScreenPane(model:model)
                    case .removed: RemovedPane(model:model)
                    case .preferences: Preferences(model:model)
                    }
                }
                .frame(maxWidth:.infinity,maxHeight:.infinity)
            }
            .background(Color(nsColor:.windowBackgroundColor))
        }
        .background(UpdatePresenter(model: model, updates: model.updates))
        .ignoresSafeArea(.container,edges:.top)
        .frame(minWidth: 1010,minHeight: 650)
        .overlay(alignment:.bottom) {
            if !model.section.isCollection,model.section != .studio,let message = model.message {
                Text(message).font(.callout.weight(.medium)).lineLimit(2)
                    .multilineTextAlignment(.center)
                    .padding(.horizontal,17).padding(.vertical,10)
                    .background(.regularMaterial,in:Capsule())
                    .overlay(Capsule().stroke(.primary.opacity(0.09)))
                    .shadow(color:.black.opacity(0.10),radius:8,y:3)
                    .frame(maxWidth:460)
                    .padding(.bottom,20)
                    .allowsHitTesting(false)
            }
        }
        .overlay {
            if dragOver {
                RoundedRectangle(cornerRadius:17).strokeBorder(Color.accentColor,lineWidth:3)
                    .background(.regularMaterial)
                    .overlay(Label(tr("松开以导入壁纸","Drop to import wallpaper"),systemImage:"square.and.arrow.down").font(.title2))
                    .padding(8).allowsHitTesting(false)
            }
        }
        .dropDestination(for: URL.self) { urls,_ in
            let local = urls.filter(\.isFileURL)
            guard !local.isEmpty, !model.importing else { return false }
            if model.section == .studio,local.count==1,let file=local.first { model.studio.open(file) }
            else { model.importFiles(local) }
            return true
        } isTargeted: { dragOver = $0 }
        .onReceive(model.studio.$issue.compactMap {$0}) { message in
            model.alert=message
            DispatchQueue.main.async { model.studio.issue=nil }
        }
        .alert(tr("无法完成操作","Could not complete this action"),
               isPresented: Binding(get:{ model.alert != nil },set:{ if !$0 { model.alert=nil } })) {
            Button(tr("好","OK")) { model.alert = nil }
        } message: { Text(model.alert ?? "") }
        .confirmationDialog(tr("重建资料库索引？","Rebuild library index?"),isPresented:$rebuilding,titleVisibility:.visible,presenting:model.store.repair) { _ in
            Button(tr("重建索引","Rebuild Index")) {model.restoreLibraryIndex()}
            Button(tr("保持只读","Stay Read-Only"),role:.cancel) {}
        } message: {plan in
            let count=plan.found
            let backup=plan.backedUp ? tr("会先在资料目录另存旧索引。","First, a copy of the prior index will be saved in the library folder.") : tr("未找到原索引。","The previous index is missing.")
            Text(backup+tr("找到 \(count) 份未索引作品，放入“最近移除”供你逐一恢复。无法确认的设置将重置。此操作会停止播放，不删除作品。"," \(count) unindexed items will go to Removed for manual restoration. Invalid settings will reset. Playback stops; no artwork will be deleted."))
        }
        .confirmationDialog(tr("移至“最近移除”？","Move to Removed?"),
                            isPresented:Binding(get:{removal != nil},set:{if !$0 {removal=nil}}),
                            titleVisibility:.visible,presenting:removal) { item in
            Button(tr("移至最近移除","Move to Removed"), role:.destructive) { model.removeImported(item) }
            Button(tr("取消","Cancel"),role:.cancel) {}
        } message: { item in
            Text(tr("「\(item.displayName)」会停止播放，并从壁纸库和轮播列表移除。作品文件、收藏和预设都会保留，你可以随时恢复。","“\(item.displayName)” will stop playing and leave the library and playlists. Its file, favorite and presets can be restored anytime."))
        }
    }
}

private struct PlaybackBanner: View {
    @ObservedObject var model:Controller
    let issue:PlaybackIssue
    var body:some View {
        HStack(spacing:12) {
            Image(systemName:"exclamationmark.triangle").foregroundStyle(.orange)
            VStack(alignment:.leading,spacing:3) {
                Text(model.issueTitle(issue)).font(.callout.weight(.semibold)).lineLimit(1).truncationMode(.middle).help(model.issueTitle(issue))
                Text(issue.reason).font(.caption).foregroundStyle(.secondary).lineLimit(2)
                    .help(issue.reason)
            }
            Spacer()
            Button(issue.rotating && !issue.skipped ? tr("重试轮播","Retry playlist"):tr("重试","Retry")) {model.retryPlayback(issue)}.controlSize(.small)
            Button {model.dismiss(issue)} label: {Image(systemName:"xmark.circle.fill")}
                .buttonStyle(.plain).foregroundStyle(.secondary)
                .accessibilityLabel(tr("关闭提示","Dismiss notice"))
        }.padding(.horizontal,22).padding(.vertical,9)
    }
}

private struct Rail: View {
    @ObservedObject var model: Controller
    var body: some View {
        VStack(alignment:.leading,spacing:0) {
            HStack(spacing:7) {
                Image(nsImage:NSApp.applicationIconImage).resizable().frame(width:34,height:34)
                    .accessibilityHidden(true)
                Text("Rotating Black")
                    .font(.system(size:15.5,weight:.semibold,design:.rounded))
                    .tracking(-0.25).lineLimit(1).minimumScaleFactor(0.84)
            }
            .accessibilityElement(children:.combine)
            .padding(.top,48).padding(.horizontal,12).padding(.bottom,27)
            group(tr("资料库","Collection"),sections:[.gallery,.discover,.favorites,.recent,.studio,.removed])
            group(tr("播放","Playback"),sections:[.queue,.screens])
                .padding(.top,24)
            Spacer(minLength:18)
            if model.importing {
                HStack { ProgressView().controlSize(.small); Text(tr("正在导入…","Importing…")).font(.callout) }.padding(.horizontal,18).padding(.bottom,12)
            }
            if let item = model.activeItem {
                Button {
                    model.showDesktopChoice()
                } label: {
                    HStack(spacing:8) {
                    Poster(item:item,directory:model.store.directory,radius:5,look:model.plan.choice.look,reference:model.display?.bounds.size).frame(width:49)
                    VStack(alignment:.leading,spacing:2) {
                        Text(item.displayName).font(.system(size:12,weight:.medium)).lineLimit(1)
                        Text(model.status).font(.caption).foregroundStyle(.secondary).lineLimit(1)
                    }
                    Spacer(minLength:0)
                    }.contentShape(Rectangle())
                }.buttonStyle(.plain).help(tr("查看正在播放的壁纸","Reveal playing wallpaper"))
                .padding(.horizontal,14).padding(.bottom,11)
            }
            Divider().padding(.horizontal,14).padding(.bottom,8)
            HStack(spacing:0) {
                row(.preferences)
                Button {model.showGuide()} label: {
                    Image(systemName:"questionmark.circle").font(.system(size:16))
                        .frame(width:28,height:30).contentShape(Rectangle())
                }
                .buttonStyle(.borderless).foregroundStyle(.secondary)
                .help(tr("使用指南 (⌘/)","User Guide (⌘/)"))
                .accessibilityLabel(tr("使用指南","User Guide"))
                .padding(.trailing,13)
            }.padding(.bottom,12)
        }
    }
    private func group(_ name: String, sections: [SectionID]) -> some View {
        VStack(alignment:.leading,spacing:3) {
            Text(name).font(.system(size:11,weight:.semibold)).foregroundStyle(.secondary).padding(.leading,21).padding(.bottom,5)
            ForEach(sections) { section in row(section) }
        }
    }
    private func row(_ section: SectionID) -> some View {
        let active = model.section == section
        return Button { model.navigate(section) } label: {
            HStack(spacing:9) {
                Image(systemName:section.icon).symbolVariant(active ? .fill : .none)
                    .font(.system(size:14,weight:.medium)).foregroundStyle(active ? Color.accentColor : Color.secondary)
                    .frame(width:20)
                Text(section.name).font(.system(size:13.5,weight:active ? .semibold : .regular))
                Spacer(minLength:0)
                if section == .removed && !model.profile.removed.isEmpty {
                    Text("\(model.profile.removed.count)").font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                }
                if section == .favorites && !model.profile.favorites.isEmpty {
                    Text("\(model.profile.favorites.count)").font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                }
            }
            .padding(.horizontal,10).frame(height:33)
            .contentShape(Rectangle())
            .background(active ? Color.primary.opacity(0.085) : .clear,in:RoundedRectangle(cornerRadius:8,style:.continuous))
        }
        .buttonStyle(.plain).padding(.horizontal,10)
        .accessibilityAddTraits(active ? .isSelected : [])
    }
}

/// Command-F must install the field editor *during* the menu action. Waiting
/// for a later SwiftUI update could drop a fast first keystroke, especially
/// after Return had just resigned the same field.
@MainActor
final class LibrarySearchFocus {
    weak var field:NSTextField?
    private var wanted=false
    func request() {wanted=true;fulfil()}
    func cancel() {wanted=false}
    func fulfil() {
        guard wanted,let field,let window=field.window,window.attachedSheet==nil,
              window.makeFirstResponder(field) else {return}
        wanted=false
        field.selectText(nil)
    }
}

private final class LibraryField:NSTextField,NSTextFieldDelegate {
    weak var model:Controller?
    override init(frame frameRect:NSRect) {
        super.init(frame:frameRect)
        delegate=self
        font = .systemFont(ofSize:NSFont.systemFontSize)
        isBezeled=false;isBordered=false;drawsBackground=false
        focusRingType = .none
        usesSingleLineMode=true
        cell?.isScrollable=true
        setContentHuggingPriority(.defaultLow,for:.horizontal)
        setContentCompressionResistancePriority(.defaultLow,for:.horizontal)
        placeholderString=tr("搜索壁纸","Search wallpapers")
        setAccessibilityLabel(tr("搜索壁纸","Search wallpapers"))
        toolTip=tr("搜索壁纸 (⌘F)，回车预览首项。","Find (⌘F). Return previews the first result.")
    }
    required init?(coder:NSCoder) {nil}
    override var intrinsicContentSize:NSSize {
        NSSize(width:NSView.noIntrinsicMetric,height:super.intrinsicContentSize.height)
    }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        guard let focus=model?.searchFocus else {return}
        if window != nil {focus.field=self;focus.fulfil()}
        else if focus.field === self {focus.field=nil}
    }
    func controlTextDidChange(_ notification:Notification) {
        guard let model,model.search != stringValue else {return}
        model.search=stringValue
    }
    func control(_ control:NSControl,textView:NSTextView,doCommandBy selector:Selector)->Bool {
        guard let model,!textView.hasMarkedText() else {return false}
        if selector == #selector(NSResponder.insertNewline(_:)) {
            guard !model.search.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty,
                  !model.collection.isEmpty else {return true}
            model.browse(0)
            window?.makeFirstResponder(nil)
            return true
        }
        if selector == #selector(NSResponder.cancelOperation(_:)) {
            if model.search.isEmpty {window?.makeFirstResponder(nil)}
            else {textView.string="";model.search=""}
            return true
        }
        return false
    }
}

private struct LibraryFindField:NSViewRepresentable {
    @ObservedObject var model:Controller
    func makeNSView(context:Context)->LibraryField {
        let field=LibraryField(frame:.zero)
        field.model=model
        return field
    }
    func updateNSView(_ field:LibraryField,context:Context) {
        if field.stringValue != model.search {
            if let editor=field.currentEditor() as? NSTextView {
                if !editor.hasMarkedText() && editor.string != model.search {editor.string=model.search}
            } else {field.stringValue=model.search}
        }
    }
}

private struct Header: View {
    @ObservedObject var model: Controller
    var body: some View {
        HStack(spacing:14) {
            Text(model.section.name).font(.system(size:19,weight:.semibold))
            Spacer(minLength:6)
            if model.section.isCollection {
                HStack(spacing:6) {
                    Image(systemName:"magnifyingglass").foregroundStyle(.secondary).accessibilityHidden(true)
                    LibraryFindField(model:model).frame(height:18)
                    if !model.search.isEmpty {
                        Button { model.search = "" } label: { Image(systemName:"xmark.circle.fill").foregroundStyle(.secondary) }
                            .buttonStyle(.plain).help(tr("清除","Clear")).accessibilityLabel(tr("清除搜索","Clear search"))
                    }
                }
                .padding(.horizontal,10).frame(width:176,height:29)
                .background(.primary.opacity(0.055),in:RoundedRectangle(cornerRadius:9))
                Button { model.showImportPanel() } label: { Label(tr("导入","Import"),systemImage:"plus") }
                    .disabled(model.importing).keyboardShortcut("o",modifiers:.command)
                Divider().frame(height:20)
            }
            if model.section != .preferences && model.section != .discover && model.section != .removed {
                Menu {
                    ForEach(model.screens) { screen in
                        Button { model.selectDisplay(screen.id) } label: {
                            if model.target == screen.id { Label(screen.name,systemImage:"checkmark") }
                            else { Text(screen.name) }
                        }
                    }
                    Divider()
                    Button(tr("管理显示器…","Manage Displays…")) { model.navigate(.screens) }
                } label: {
                    Label(model.display?.name ?? tr("显示器","Display"),systemImage:"display")
                        .lineLimit(1).truncationMode(.middle)
                }
                .frame(maxWidth:200,alignment:.trailing).menuStyle(.borderlessButton)
                .help(model.display?.name ?? tr("显示器","Display"))
            }
        }
        .padding(.horizontal,23).frame(height:62)
    }
}

/// One quiet title strip, outside the artwork. This is an in-window
/// inspection mode, never a second desktop or a separate renderer.
private struct PreviewStrip:View {
    @ObservedObject var model:Controller
    var canStep:Bool {model.collection.count>1 || model.collection.first.map{$0.id != model.draft.id} == true}
    var body:some View {
        HStack(spacing:14) {
            Button {model.enlarged=false} label: {
                Label(tr("返回","Back"),systemImage:"chevron.backward")
            }.buttonStyle(.borderless).keyboardShortcut(.cancelAction)
                .help(tr("返回资料库 (Esc)","Back to library (Esc)"))
                .accessibilityLabel(tr("退出放大预览","Leave large preview"))
            Divider().frame(height:20)
            VStack(alignment:.leading,spacing:3) {
                Text(model.selected.displayName).font(.system(size:15,weight:.semibold))
                    .lineLimit(1).truncationMode(.middle).help(model.selected.displayName)
                if let display=model.display {
                    Text(display.name+"  ·  "+display.resolution)
                        .font(.caption).foregroundStyle(.secondary).lineLimit(1)
                }
            }
            Spacer(minLength:10)
            HStack(spacing:8) {
                Button {model.browse(-1)} label: {Image(systemName:"backward.end.fill").frame(width:28,height:28)}
                    .disabled(!canStep).help(tr("上一张预览 (⌘[)","Previous preview (⌘[)"))
                    .accessibilityLabel(tr("预览上一张","Preview previous"))
                if model.selected.kind != .image {
                    Button {model.previewPaused.toggle()} label: {
                        Image(systemName:model.previewPaused ? "play.fill":"pause.fill").frame(width:30,height:30)
                    }
                    .help(tr("只切换预览播放状态","Toggle preview playback only"))
                    .accessibilityLabel(model.previewPaused ? tr("播放预览","Play preview"):tr("暂停预览","Pause preview"))
                }
                Button {model.browse(1)} label: {Image(systemName:"forward.end.fill").frame(width:28,height:28)}
                    .disabled(!canStep).help(tr("下一张预览 (⌘])","Next preview (⌘])"))
                    .accessibilityLabel(tr("预览下一张","Preview next"))
            }.buttonStyle(.borderless)
            Divider().frame(height:20)
            let liked=model.profile.favorites.contains(model.selected.id)
            Button {model.toggleFavorite(model.selected.id)} label: {
                Image(systemName:liked ? "heart.fill":"heart").frame(width:28,height:28)
            }.buttonStyle(.borderless)
                .help(liked ? tr("取消收藏","Remove from favorites"):tr("收藏壁纸","Add to favorites"))
                .accessibilityLabel(liked ? tr("取消收藏","Remove from favorites"):tr("收藏壁纸","Add to favorites"))
            Group {
                if model.applied {
                    Label(model.status,systemImage:"checkmark.circle.fill")
                        .foregroundStyle(.secondary).lineLimit(1)
                        .accessibilityLabel(tr("已应用，","Applied: ")+model.status)
                } else {
                    Button {model.apply()} label: {Text(tr("应用到桌面","Apply to Desktop")).fontWeight(.medium)}
                        .buttonStyle(.borderedProminent).controlSize(.large).disabled(model.display==nil)
                        .keyboardShortcut(.return,modifiers:.command)
                }
            }.frame(minWidth:132)
        }
        .padding(.leading,93).padding(.trailing,22)
        .frame(height:60)
        .foregroundStyle(.primary)
        .background(Color(white:0.09))
        .environment(\.colorScheme,.dark)
    }
}

enum GalleryGeometry {
    /// Match the target screen, not the shape of the control center. In
    /// particular, Fill must crop along the same axis in preview and on the desktop.
    static func preview(available: CGSize, screen: CGSize?, enlarged:Bool=false) -> CGSize {
        let aspect:CGFloat
        if let screen, screen.width>0, screen.height>0 {aspect=screen.width/screen.height}
        else {aspect=16.0/9.0}
        if enlarged {
            let height=max(1,min(available.width/aspect,available.height))
            return CGSize(width:height*aspect,height:height)
        }
        let limit=min(available.height*0.64,available.height-183)
        let height=min(max(1,available.width-44)/aspect, max(90,limit))
        return CGSize(width:height*aspect,height:height)
    }
}

struct Gallery: View {
    @ObservedObject var model: Controller
    @Binding var removal: Artwork?
    var body: some View {
        HStack(spacing:0) {
            GeometryReader { geometry in
                let size=GalleryGeometry.preview(available:geometry.size,screen:model.display?.bounds.size,enlarged:model.enlarged)
                let items=model.collection
                VStack(alignment:.leading,spacing:0) {
                    // Keep a live reference in view while scrolling a large library.
                    Hero(model:model,compact:size.width<300)
                        .frame(width:size.width,height:size.height)
                        .frame(maxWidth:.infinity,maxHeight:model.enlarged ? .infinity:nil)
                        .padding(.top,model.enlarged ? 0:20)
                    if !model.enlarged {
                    HStack(spacing:7) {
                        Text(!model.search.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty ? tr("搜索结果","Search results") : (model.section == .gallery ? tr("全部作品","All artworks") : model.section.name))
                            .font(.system(size:14,weight:.semibold))
                        Text("\(items.count)").font(.callout.monospacedDigit()).foregroundStyle(.secondary)
                        if let text=model.message {
                            Divider().frame(height:12).padding(.horizontal,3)
                            Text(text).font(.callout).foregroundStyle(.secondary)
                                .lineLimit(1).truncationMode(.middle).help(text).layoutPriority(-1)
                        }
                        Spacer(minLength:0)
                        if model.section == .recent && !model.profile.recent.isEmpty {
                            Button(tr("清空记录","Clear history")) { model.change { $0.recent.removeAll() } }.buttonStyle(.link)
                        }
                    }
                    .padding(.horizontal,22).padding(.top,17).padding(.bottom,11)
                    if items.isEmpty {
                        VStack(spacing:7) {
                            Image(systemName: model.search.isEmpty ? model.section.icon : "magnifyingglass").font(.title)
                            Text(model.search.isEmpty ? tr("这里暂时没有作品","No artwork here yet") : tr("没有匹配的壁纸","No matching wallpaper"))
                                .font(.headline)
                            Button(model.search.isEmpty ? tr("浏览壁纸库","Browse Library") : tr("清除搜索","Clear search")) {
                                if model.search.isEmpty { model.navigate(.gallery) } else { model.search="" }
                            }.buttonStyle(.link)
                        }.foregroundStyle(.secondary).frame(maxWidth:.infinity,maxHeight:.infinity)
                    } else {
                        ScrollViewReader { scroll in
                            ScrollView {
                                LazyVGrid(columns:[GridItem(.adaptive(minimum:117,maximum:210),spacing:13)],alignment:.leading,spacing:4) {
                                    ForEach(items) { item in
                                        Tile(model:model,item:item,remove:{removal=item})
                                            .padding(.vertical,5).id(item.id)
                                    }
                                }.padding(.horizontal,22).padding(.top,1).padding(.bottom,13)
                            }
                            .onAppear { if items.contains(where:{$0.id==model.draft.id}) {scroll.scrollTo(model.draft.id)} }
                            .onChange(of:model.draft.id) { _,id in
                                if items.contains(where:{$0.id==id}) {scroll.scrollTo(id)}
                            }
                            .onChange(of:model.search) { _,_ in
                                if model.search.isEmpty,items.contains(where:{$0.id==model.draft.id}) {
                                    scroll.scrollTo(model.draft.id)
                                } else if let first=items.first {scroll.scrollTo(first.id,anchor:.top)}
                            }
                        }
                    }
                    }
                }
                .background(model.enlarged ? Color.black:Color.clear)
            }
            if !model.enlarged {
                Divider()
                Inspector(model:model).frame(width:250)
            }
        }
    }
}

private struct Hero: View {
    @ObservedObject var model: Controller
    let compact:Bool
    @State private var failure: String?
    @State private var retryToken:UInt64=0
    var body: some View {
        ZStack(alignment:.bottom) {
            Color.black
            PreviewPanel(item:model.selected,directory:model.store.directory,look:model.draft.look,policy:model.previewPolicy(),retryToken:retryToken) { message in if failure != message {failure=message} }
            if let failure {
                VStack(spacing:12) {
                    Label(failure,systemImage:"exclamationmark.triangle")
                        .lineLimit(3).multilineTextAlignment(.center).help(failure)
                    Button(tr("重试预览","Retry preview")) {retryToken &+= 1}
                        .buttonStyle(.bordered).environment(\.colorScheme,.dark)
                }
                .foregroundStyle(.white).padding(20).frame(maxWidth:.infinity,maxHeight:.infinity)
                .background(Color.black.opacity(0.7))
            }
            if !model.enlarged {
                LinearGradient(stops:[.init(color:.clear,location:0),.init(color:.black.opacity(0.65),location:1)],startPoint:.top,endPoint:.bottom)
                    .frame(height:compact ? 106:80).allowsHitTesting(false)
                let arrangement = compact ? AnyLayout(VStackLayout(alignment:.leading,spacing:9)):AnyLayout(HStackLayout(alignment:.center,spacing:10))
                arrangement {
                    Text(model.selected.displayName).font(.system(size:compact ? 16:22,weight:.semibold)).lineLimit(1)
                        .truncationMode(.middle).help(model.selected.displayName)
                    if !compact {Spacer()}
                    HStack(spacing:compact ? 6:10) {
                        Button {model.togglePreviewSize()} label: {
                            Image(systemName:"arrow.up.left.and.arrow.down.right")
                                .font(.system(size:12,weight:.semibold)).frame(width:30,height:30)
                                .background(.white.opacity(0.16),in:Circle())
                        }.buttonStyle(.plain).accessibilityLabel(tr("放大预览","Large preview"))
                            .help(tr("放大预览 (⌘Y)","Large preview (⌘Y)"))
                        if failure==nil && model.selected.kind != .image {
                            Button { model.previewPaused.toggle() } label: {
                                Image(systemName:model.previewPaused ? "play.fill":"pause.fill")
                                    .font(.system(size:12,weight:.semibold)).frame(width:30,height:30)
                                    .background(.white.opacity(0.16),in:Circle())
                            }
                            .buttonStyle(.plain).accessibilityLabel(model.previewPaused ? tr("播放预览","Play preview") : tr("暂停预览","Pause preview"))
                            .help(tr("只切换预览播放状态","Toggle preview playback only"))
                        }
                        let liked=model.profile.favorites.contains(model.selected.id)
                        Button { model.toggleFavorite(model.selected.id) } label: {
                            Image(systemName:liked ? "heart.fill":"heart")
                                .font(.system(size:14,weight:.medium)).frame(width:30,height:30)
                                .background(.white.opacity(0.16),in:Circle())
                        }.buttonStyle(.plain)
                            .accessibilityLabel(liked ? tr("取消收藏","Remove from favorites"):tr("收藏壁纸","Add to favorites"))
                            .help(liked ? tr("取消收藏","Remove from favorites"):tr("收藏壁纸","Add to favorites"))
                    }
                }.foregroundStyle(.white).padding(.horizontal,compact ? 10:18).padding(.bottom,compact ? 10:15)
            }
        }
        .clipShape(RoundedRectangle(cornerRadius:model.enlarged ? 0:16,style:.continuous))
        .overlay {
            if !model.enlarged { RoundedRectangle(cornerRadius:16,style:.continuous).strokeBorder(.white.opacity(0.09),lineWidth:1) }
        }
        .onChange(of:model.selected.id) { _,_ in failure=nil }
    }
}

private struct Tile: View {
    @ObservedObject var model: Controller
    let item: Artwork
    let remove: () -> Void
    @State private var hover = false
    var body: some View {
        let selected = item.id == model.draft.id
        let adjustments=model.stagedLook(item.id)
        let destination=model.target
        let note=tr("有尚未应用的调整，仅保留到本次退出。","Unapplied adjustments are kept until you quit.")
        let favorite = model.profile.favorites.contains(item.id)
        let queued = model.plan.queue.ids.contains(item.id)
        return Button { model.choose(item.id) } label: {
            VStack(alignment:.leading,spacing:7) {
                Poster(item:item,directory:model.store.directory,
                       look:selected ? model.draft.look : adjustments ?? model.profile.choice(for:item.id,on:destination).look,
                       reference:model.display?.bounds.size)
                    .overlay(alignment:.topTrailing) {
                        if favorite {
                            Image(systemName:"heart.fill").font(.caption).foregroundStyle(.white)
                                .shadow(radius:2).padding(7)
                        }
                    }
                    .overlay {
                        RoundedRectangle(cornerRadius:11,style:.continuous)
                            .inset(by:-2.5).stroke(selected ? Color.accentColor : (hover ? .secondary.opacity(0.5) : .clear),lineWidth:2)
                    }
                HStack(spacing:4) {
                    Text(item.displayName).font(.system(size:12.5,weight:selected ? .semibold : .regular)).lineLimit(1).truncationMode(.middle)
                    Spacer(minLength:0)
                    if adjustments != nil {
                        Image(systemName:"slider.horizontal.3").font(.caption).foregroundStyle(.secondary)
                    }
                    if model.activeItem?.id == item.id {
                        Image(systemName:"display").font(.caption).foregroundStyle(Color.accentColor)
                    }
                }
            }.contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .help(adjustments == nil ? item.displayName:item.displayName+" · "+note)
        .accessibilityLabel(item.displayName)
        .accessibilityValue([adjustments != nil ? note:nil,favorite ? tr("已收藏","Favorite") : nil,queued ? tr("已加入轮播","In playlist"):nil,
                             model.activeItem?.id == item.id ? model.status:nil].compactMap{$0}.joined(separator:" · "))
        .accessibilityAddTraits(selected ? .isSelected : [])
        .onHover { hover=$0 }
        .contextMenu {
            Button(tr("应用到此显示器","Apply to this display")) { model.applyTile(item.id) }
            if adjustments != nil {
                Button(tr("舍弃未应用的调整","Discard Unapplied Adjustments")) {
                    model.discardAdjustments(for:item.id,on:destination)
                }
            }
            Button(favorite ? tr("取消收藏","Unfavorite") : tr("收藏","Favorite")) { model.toggleFavorite(item.id) }
            Button(queued ? tr("从轮播移除","Remove from playlist") : tr("加入轮播","Add to playlist")) { model.toggleQueue(item.id) }
            if item.kind == .studio || item.kind == .image {
                Button(tr("在创作室编辑…","Edit in Studio…")) { model.edit(item) }
            }
            if !item.isBuiltIn {
                Divider()
                Button(tr("从壁纸库移除…","Remove from Library…"),role:.destructive,action:remove)
            }
        }
    }
}
