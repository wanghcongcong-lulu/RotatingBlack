import SwiftUI
import AppKit

private struct StudioProjection:NSViewRepresentable {
    let document:StudioDocument
    let policy:RuntimePolicy
    let guide:MotionLayer?
    let version:UInt64
    let error:(String)->Void

    func makeNSView(context:Context) -> NSView {
        do {
            let v=try StudioSurface(document:document)
            v.reportFailure = { issue in DispatchQueue.main.async {error(issue)} }
            return v
        } catch { let why=error.localizedDescription; DispatchQueue.main.async {self.error(why)};return NSView() }
    }
    func updateNSView(_ view:NSView,context:Context) {
        guard let surface=view as? StudioSurface else {return}
        do { try surface.update(document,version:version,guide:guide,policy:policy) }
        catch { let why=error.localizedDescription; DispatchQueue.main.async {self.error(why)} }
    }
    static func dismantleNSView(_ view:NSView,coordinator:()) { (view as? StudioSurface)?.retire() }
}

struct StudioPane:View {
    @ObservedObject var model:Controller
    @ObservedObject var desk:StudioDesk
    @State private var cursor:CGPoint?
    @State private var advanced=false
    private var policy:RuntimePolicy {
        model.previewPolicy(manualPause:desk.paused)
    }

    var body: some View {
        HStack(spacing:0) {
            VStack(spacing:16) {
                HStack(spacing:10) {
                    Button { desk.selectFile() } label: { Label(tr("打开…","Open…"),systemImage:"folder") }
                        .help(tr("打开照片、.rbscene 或旧版导出的 HTML","Open a photo, .rbscene or a Studio HTML export"))
                    Button { Task { await desk.loadDemo() } } label: {
                        Label(StudioSample.midnight.title,systemImage:StudioSample.midnight.symbol)
                    }
                    .fixedSize()
                    .help(tr("载入可编辑的示例，原作始终保留。","Load an editable copy of an example."))
                    if let message=model.message {
                        Text(message).font(.callout).foregroundStyle(.secondary)
                            .lineLimit(1).truncationMode(.middle).help(message).layoutPriority(-1)
                    }
                    Spacer(minLength:0)
                    Button { desk.undo() } label: {Image(systemName:"arrow.uturn.backward")}
                        .disabled(!desk.canUndo).help(tr("撤销笔画","Undo mask change")).accessibilityLabel(tr("撤销笔画","Undo mask change"))
                    Button { desk.redo() } label: {Image(systemName:"arrow.uturn.forward")}
                        .disabled(!desk.canRedo).help(tr("重做笔画","Redo mask change")).accessibilityLabel(tr("重做笔画","Redo mask change"))
                }
                if let doc=desk.document {
                    stage(doc)
                    HStack(spacing:12) {
                        Picker(tr("工作模式","Mode"),selection:$desk.mode) {
                            ForEach(StudioMode.allCases) { mode in
                                Text(mode.title).tag(mode)
                            }
                        }.pickerStyle(.segmented).labelsHidden().frame(maxWidth:230)
                        Spacer(minLength:6)
                        if desk.mode == .preview {
                            Button {desk.paused.toggle()} label: {
                                Label(desk.paused ? tr("继续","Resume") : tr("暂停","Pause"),systemImage:desk.paused ? "play.fill" : "pause.fill")
                            }
                        } else {
                            Image(systemName:"circle.dashed").foregroundStyle(.secondary)
                            Slider(value:$desk.diameter,in:5...220).labelsHidden().frame(maxWidth:118)
                                .accessibilityLabel(tr("笔刷直径","Brush diameter"))
                            Text("\(Int(desk.diameter.rounded())) pt").font(.caption.monospacedDigit()).frame(width:46,alignment:.trailing)
                        }
                    }
                    HStack(alignment:.firstTextBaseline,spacing:6) {
                        Image(systemName:desk.mode == .preview ? "cursorarrow.motionlines" : "paintbrush")
                        Text(desk.mode == .preview
                             ? tr("移动指针查看视差，点击画面泛起涟漪。桌面不监听点击。","Move for parallax or click to ripple here. Desktop clicks stay private.")
                             : tr("青色显示「\(desk.layer.name)」生效的范围。其余两层不受影响。","Mint marks the \(desk.layer.name) mask. Other layers stay intact."))
                        Spacer(minLength:0)
                    }.font(.caption).foregroundStyle(.secondary)
                } else {
                    Spacer()
                    if desk.busy {ProgressView()}
                    else { ContentUnavailableView(tr("用一张照片开始","Start with a photo"),systemImage:"photo.on.rectangle.angled") }
                    Spacer()
                }
            }
            .padding(24)
            Divider()
            VStack(spacing:0) {
                ScrollView {
                    VStack(alignment:.leading,spacing:17) {
                        HStack {
                            Text(tr("作品名称","Title")).font(.headline)
                            Spacer()
                            if desk.dirty {Text(tr("未保存","Unsaved")).font(.caption).foregroundStyle(.secondary)}
                        }
                        TextField(tr("输入名称","Name your work"),text:desk.title).textFieldStyle(.roundedBorder)
                        Divider()
                        Text(tr("局部动效","Local motion")).font(.headline)
                        Picker(tr("蒙版图层","Mask"),selection:$desk.layer) {
                            ForEach(MotionLayer.allCases) { l in Text(l.name).tag(l) }
                        }.labelsHidden().pickerStyle(.segmented)
                        value(tr("强度","Strength"),desk.option(desk.layer.intensity),0...100,suffix:"%")
                        HStack {
                            Button(tr("涂抹","Paint")) {desk.mode = .brush}
                            Button(tr("填满","Fill")) {desk.fill(true)}
                            Button(tr("清空","Clear")) {desk.fill(false)}
                        }.controlSize(.small)
                        Divider()
                        Text(tr("气氛","Atmosphere")).font(.headline)
                        value(tr("速度","Speed"),desk.option(\.speed),0.1...3,suffix:"×")
                        value(tr("光照脉动","Glow"),desk.option(\.glow),0...100,suffix:"%")
                        Picker(tr("粒子","Particles"),selection:desk.option(\.particles)) {
                            ForEach(ParticleStyle.allCases) { kind in Text(kind.name).tag(kind) }
                        }
                        if desk.document?.options.particles != ParticleStyle.none {
                            let count=desk.option(\.count)
                            value(tr("数量","Count"),Binding(get:{Double(count.wrappedValue)},set:{count.wrappedValue=Int($0.rounded())}),0...400,suffix:"")
                        }
                        if desk.document?.options.particles != ParticleStyle.none || desk.document?.options.clock==true {
                            ColorPicker(tr("颜色","Color"),selection:desk.tint,supportsOpacity:false)
                        }
                        Toggle(tr("显示时钟","Show clock"),isOn:desk.option(\.clock)).toggleStyle(.switch).controlSize(.small)
                        DisclosureGroup(tr("互动与画质","Interaction & quality"),isExpanded:$advanced) {
                            VStack(spacing:14) {
                                value(tr("预览视差","Preview depth"),desk.option(\.depth),0...100,suffix:"%")
                                Toggle(tr("点击涟漪","Click ripple"),isOn:desk.option(\.ripple))
                                Picker(tr("帧率上限","FPS cap"),selection:desk.option(\.fps)) {
                                    ForEach([15,24,30,60],id:\.self){n in Text("\(n) FPS").tag(n)}
                                }
                                Picker(tr("渲染比例","Scale"),selection:desk.option(\.quality)) {
                                    ForEach([1.0,0.75,0.5],id:\.self){n in Text("\(Int(n*100))%").tag(n)}
                                }
                            }.padding(.top,13)
                        }
                        if desk.document?.options.audio==true {
                            Text(tr("已保留原工程的音频设置。在 Mac 上播放时不采集系统声音。","Audio settings are preserved for export. Mac playback never records system sound."))
                                .font(.caption).foregroundStyle(.secondary)
                        }
                    }.padding(19)
                }
                Divider()
                VStack(spacing:11) {
                    Button { desk.requestCommit(model:model,apply:false) } label: {
                        Text(tr("存入壁纸库","Save to Library")).fontWeight(.semibold).frame(maxWidth:.infinity)
                    }.buttonStyle(.borderedProminent).controlSize(.large).keyboardShortcut("s",modifiers:.command).disabled(model.store.locked)
                    HStack {
                        Menu {
                            Button(tr("可编辑工程 (.rbscene)…","Editable project (.rbscene)…")) {desk.export(asHTML:false)}
                            Button(tr("独立网页 (.html)…","Offline page (.html)…")) {desk.export(asHTML:true)}
                        } label:{Text(tr("导出","Export"))}
                        .fixedSize().menuStyle(.borderlessButton)
                        Spacer()
                        Button(tr("保存并应用","Save & Apply")) {desk.requestCommit(model:model,apply:true)}
                            .disabled(model.display==nil || model.store.locked)
                    }.controlSize(.small)
                }.padding(17)
            }.frame(width:260).disabled(desk.document==nil)
        }
        .disabled(desk.busy)
        .overlay {
            if desk.busy && desk.document != nil {
                ProgressView().padding(18).background(.regularMaterial,in:RoundedRectangle(cornerRadius:14))
            }
        }
        .task {await desk.demoIfNeeded()}

    }
    private func value(_ title:String,_ setting:Binding<Double>,_ range:ClosedRange<Double>,suffix:String) -> some View {
        let caption=suffix=="×" ? String(format:"%.2f×",setting.wrappedValue) : "\(Int(setting.wrappedValue.rounded()))\(suffix)"
        return VStack(spacing:4) {
            HStack {
                Text(title).font(.system(size:12.5))
                Spacer()
                Text(caption).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
            }
            Slider(value:Binding(get:{setting.wrappedValue},set:{number in
                let k=suffix=="×" ? 100.0 : 1.0
                setting.wrappedValue=(number*k).rounded()/k
            }),in:range)
            .labelsHidden().controlSize(.small).accessibilityLabel(title).accessibilityValue(caption)
        }
    }
    private func stage(_ doc:StudioDocument) -> some View {
        GeometryReader { area in
            let ratio=Double(doc.photo.width)/Double(doc.photo.height)
            let width=min(area.size.width,area.size.height*ratio)
            let height=width/ratio
            ZStack {
                Color.black.opacity(0.85)
                ZStack {
                    StudioProjection(document:doc,policy:policy,guide:desk.mode == .preview ? nil : desk.layer,version:desk.version,error:{ model.alert=$0 })
                        .id(doc.identity)
                    if desk.mode != .preview {
                        Color.clear.contentShape(Rectangle())
                            .onContinuousHover { phase in
                                switch phase {case .active(let p):cursor=p;case .ended:cursor=nil}
                            }
                            .gesture(DragGesture(minimumDistance:0).onChanged{ sample in
                                cursor=sample.location
                                desk.beginOrMove(sample.location,in:CGSize(width:width,height:height))
                            }.onEnded{ _ in desk.endStroke() })
                        if let cursor {
                            Circle().stroke(.white,lineWidth:1.5).frame(width:desk.diameter,height:desk.diameter)
                                .shadow(color:.black,radius:1.5)
                                .position(cursor).allowsHitTesting(false)
                        }
                    }
                }.frame(width:width,height:height).clipped()
            }
            .clipShape(RoundedRectangle(cornerRadius:14,style:.continuous))
            .overlay(RoundedRectangle(cornerRadius:14,style:.continuous).strokeBorder(.primary.opacity(0.12)))
        }
    }
}
