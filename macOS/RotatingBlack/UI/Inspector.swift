import SwiftUI

extension Finish {
    var name: String {
        switch self {
        case .obsidian: return tr("曜石","Onyx")
        case .moonstone: return tr("月白","Lunar")
        case .champagne: return tr("琥珀","Amber")
        case .abyss: return tr("深海","Tide")
        }
    }
    var recipe: Look {
        switch self {
        case .obsidian: return .original
        case .moonstone: return .lunar
        case .champagne: return .tea
        case .abyss: return .tide
        }
    }
    var swatch: Color { Color(red:Double(color.x),green:Double(color.y),blue:Double(color.z)) }
}

private struct Gauge: View {
    let name: String
    let value: String
    @Binding var position: Double
    let bounds: ClosedRange<Double>
    let step: Double
    init(_ name: String,_ binding: Binding<Double>, _ bounds: ClosedRange<Double>, step: Double = 0.01, unit: String = "%") {
        self.name = name
        self._position = binding
        self.bounds = bounds
        self.step = step
        self.value = unit == "×" ? String(format:"%.2f×",binding.wrappedValue) : "\(Int((binding.wrappedValue*100).rounded()))\(unit)"
    }
    var body: some View {
        VStack(spacing:4) {
            HStack {
                Text(name).font(.system(size:12.5))
                Spacer()
                Text(value).font(.system(size:11.5).monospacedDigit()).foregroundStyle(.secondary)
            }
            Slider(value:Binding(get:{position},set:{ value in
                let stepped = bounds.lowerBound + ((value - bounds.lowerBound) / step).rounded() * step
                position = min(bounds.upperBound,max(bounds.lowerBound,stepped))
            }),in:bounds)
                .labelsHidden().controlSize(.small)
                .accessibilityLabel(name).accessibilityValue(value)
        }
    }
}

struct Inspector: View {
    @ObservedObject var model: Controller
    @State private var naming = false
    @State private var editing: UUID?
    @State private var presetSubject: Choice?
    @State private var name = ""
    @State private var presetError:String?
    @State private var extras = false
    @State private var deleting: Preset?
    private var queued: Bool { model.plan.queue.ids.contains(model.draft.id) }
    private var presets: [Preset] { model.profile.presets.filter { $0.choice.id == model.draft.id } }
    var body: some View {
        VStack(spacing:0) {
            ScrollView {
                VStack(alignment:.leading,spacing:16) {
                    HStack {
                        Text(tr("调整","Adjust")).font(.system(size:15,weight:.semibold))
                        Spacer()
                        Button(tr("还原","Reset")) { model.setLook(.original) }.buttonStyle(.link).font(.callout)
                            .disabled(model.draft.look == .original)
                    }
                    if model.selected.kind == .orbit { materials }
                    else {
                        HStack(spacing:6) {
                            Image(systemName:model.selected.kind.icon)
                            Text(model.selected.kind.name)
                            Spacer()
                            if model.selected.badge != model.selected.kind.name { Text(model.selected.badge).lineLimit(1) }
                        }.font(.callout).foregroundStyle(.secondary)
                    }
                    Divider()
                    if model.selected.kind.allowsSpeed {
                        Gauge(tr("速度","Speed"),model.parameter(\.speed),0.25...2,step:0.05,unit:"×")
                    }
                    if model.selected.kind == .orbit {
                        Gauge(tr("亮度","Light"),model.parameter(\.luminance),0.4...1.7)
                        Gauge(tr("纹理","Texture"),model.parameter(\.relief),0...1)
                        Toggle(tr("反向旋转","Reverse rotation"),isOn:model.parameter(\.reversed))
                            .toggleStyle(.switch).controlSize(.small)
                        Divider()
                        DisclosureGroup(tr("构图","Composition"),isExpanded:$extras) {
                            VStack(spacing:12) {
                                Gauge(tr("缩放","Scale"),model.parameter(\.scale),0.60...1.5)
                                Gauge(tr("水平位置","Horizontal offset"),model.parameter(\.offset),-0.3...0.3)
                            }.padding(.top,12)
                        }
                    }
                    if model.selected.kind.allowsFraming {
                        Picker(tr("画面","Fit"),selection:model.parameter(\.framing)) {
                            Text(tr("填满","Fill")).tag(Framing.fill)
                            Text(tr("适应","Fit")).tag(Framing.fit)
                            Text(tr("拉伸","Stretch")).tag(Framing.stretch)
                        }.pickerStyle(.segmented)
                    }
                    if model.selected.kind == .studio || model.selected.kind == .image {
                        Button { model.edit(model.selected) } label: {
                            Label(tr("在创作室编辑","Edit in Studio"),systemImage:"paintpalette")
                        }.buttonStyle(.link)
                    }
                    if model.selected.kind != .orbit { Gauge(tr("调暗","Dim"),model.parameter(\.dim),0...0.8) }
                    Gauge(tr("右侧柔暗","Icon shade"),model.parameter(\.margin),0...1,step:0.05)
                        .help(tr("柔和压暗画面右侧，便于辨认桌面文件名。","Darken the right edge to make desktop labels easier to read."))
                    Divider()
                    savedPresets
                    Button {
                        model.toggleQueue(model.draft.id)
                    } label: {
                        Label(queued ? tr("已加入轮播","In playlist") : tr("加入轮播","Add to playlist"),systemImage:queued ? "checkmark.circle":"plus.rectangle.on.rectangle")
                    }
                    .buttonStyle(.plain).foregroundStyle(.secondary)
                    .help(queued ? tr("从轮播移除","Remove from playlist") : tr("加入此显示器的轮播","Add to this display’s playlist"))
                }
                .padding(.horizontal,19).padding(.vertical,21)
            }
            Divider()
            VStack(spacing:10) {
                if model.applied {
                    HStack(spacing:6) {
                        Image(systemName:"checkmark.circle.fill").foregroundStyle(.green)
                        Text(model.status).font(.callout.weight(.medium)).lineLimit(1)
                        Spacer(minLength:0)
                        if model.profile.canPause(model.target) {
                            let held=model.profile.paused || model.plan.paused
                            let action=held ? tr("继续播放","Resume") : tr("暂停播放","Pause")
                            Button { model.toggleTarget() } label: {
                                Image(systemName:held ? "play.fill" : "pause.fill")
                            }.accessibilityLabel(action).help(action)
                        }
                        Button { model.disable() } label: {Image(systemName:"stop.fill")}
                            .accessibilityLabel(tr("停用此显示器的壁纸","Stop on this display")).help(tr("恢复原桌面","Restore original desktop"))
                    }.controlSize(.small)
                    Text(tr("调整会实时同步到桌面","Changes appear live on your desktop"))
                        .font(.caption).foregroundStyle(.secondary).frame(maxWidth:.infinity,alignment:.leading)
                } else {
                    Button { model.apply() } label: {
                        Text(tr("应用到桌面","Apply to Desktop")).fontWeight(.semibold).frame(maxWidth:.infinity)
                    }
                    .buttonStyle(.borderedProminent).controlSize(.large).disabled(model.display == nil)
                    .keyboardShortcut(.return,modifiers:.command)
                    if model.screens.count > 1 {
                        Button(tr("应用到全部显示器","Apply to All Displays")) { model.applyToAll() }.buttonStyle(.link).font(.callout)
                    }
                }
            }.padding(.horizontal,18).frame(height:85)
        }
        .sheet(isPresented:$naming) {
            VStack(alignment:.leading,spacing:16) {
                Text(editing == nil ? tr("将当前效果保存为预设","Save a new preset") : tr("重命名预设","Rename preset")).font(.headline)
                TextField(tr("预设名称","Preset name"),text:$name).textFieldStyle(.roundedBorder)
                if let presetError {
                    Text(presetError).font(.callout).foregroundStyle(.red).fixedSize(horizontal:false,vertical:true)
                }
                HStack {
                    Spacer()
                    Button(tr("取消","Cancel")) { naming=false }.keyboardShortcut(.cancelAction)
                    Button(tr("保存","Save")) {
                        if model.savePreset(name:name,replacing:editing,snapshot:presetSubject) {naming=false}
                        else {
                            presetError=model.alert ?? tr("预设未保存，请检查名称和作品。","Couldn’t save. Check the name and artwork.")
                            model.alert=nil
                        }
                    }
                        .keyboardShortcut(.defaultAction).disabled(name.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty)
                }
            }.padding(22).frame(width:330)
        }
        .confirmationDialog(tr("要删除这个预设吗？","Delete this preset?"),isPresented: Binding(get:{deleting != nil},set:{if !$0 {deleting=nil}}),titleVisibility:.visible,presenting:deleting) { preset in
            Button(tr("删除","Delete"),role:.destructive) { model.deletePreset(preset.id) }
            Button(tr("取消","Cancel"),role:.cancel) {}
        } message: { Text($0.name) }
    }

    private var materials: some View {
        HStack(spacing:9) {
            ForEach(Finish.allCases) { finish in
                let selected = model.draft.look.finish == finish
                Button {
                    model.setLook(finish.recipe)
                } label: {
                    VStack(spacing:6) {
                        Circle().fill(LinearGradient(colors:[.black,finish.swatch.opacity(0.90),finish.swatch.opacity(0.25),.black],startPoint:.bottomLeading,endPoint:.topTrailing))
                            .background(.black,in:Circle()).frame(width:30,height:30)
                            .overlay { Circle().inset(by:-3).stroke(selected ? Color.accentColor : .clear,lineWidth:1.75) }
                        Text(finish.name).font(.caption.weight(selected ? .semibold : .regular)).lineLimit(1)
                            .foregroundStyle(selected ? .primary : .secondary)
                    }.frame(maxWidth:.infinity)
                }.buttonStyle(.plain).accessibilityAddTraits(selected ? .isSelected : [])
            }
        }.padding(.top,3)
    }
    private var savedPresets: some View {
        VStack(alignment:.leading,spacing:9) {
            HStack {
                Text(tr("我的预设","My presets")).font(.callout.weight(.semibold))
                Spacer()
                Button { presetError=nil; name = ""; editing=nil; presetSubject=model.draft; naming=true } label: {
                    Image(systemName:"plus.circle").imageScale(.large)
                }.buttonStyle(.plain).foregroundStyle(.secondary)
                    .disabled(model.store.locked)
                    .help(model.store.locked ? ImportIssue.locked.localizedDescription : tr("保存当前设置为预设","Save current settings as a preset"))
                    .accessibilityLabel(tr("保存当前设置为预设","Save current settings as a preset"))
            }
            if model.store.locked {
                Text(ImportIssue.locked.localizedDescription).font(.caption).foregroundStyle(.secondary)
            } else if presets.isEmpty {
                Text(tr("点 + 保存这组参数。","Click + to save these settings.")).font(.caption).foregroundStyle(.secondary)
            }
            ForEach(presets) { preset in
                HStack(spacing:5) {
                    Button { model.setPreset(preset.choice) } label: {
                        Text(preset.name).font(.callout).frame(maxWidth:.infinity,alignment:.leading).lineLimit(1).contentShape(Rectangle())
                    }.buttonStyle(.plain)
                    if model.draft == preset.choice { Image(systemName:"checkmark").foregroundStyle(Color.accentColor).font(.caption) }
                    Menu {
                        Button(tr("重命名…","Rename…")) { presetError=nil;name=preset.name;editing=preset.id;presetSubject=preset.choice;naming=true }
                        Button(tr("删除…","Delete…"),role:.destructive) { deleting=preset }
                    } label: {
                        Image(systemName:"ellipsis").accessibilityLabel(tr("管理预设「\(preset.name)」","Manage preset “\(preset.name)”"))
                    }
                    .disabled(model.store.locked)
                    .help(tr("管理预设「\(preset.name)」","Manage preset “\(preset.name)”"))
                    .accessibilityLabel(tr("管理预设「\(preset.name)」","Manage preset “\(preset.name)”"))
                    .fixedSize().menuStyle(.borderlessButton).menuIndicator(.hidden)
                }
            }
        }
    }
}
