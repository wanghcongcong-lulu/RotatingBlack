import SwiftUI
import ServiceManagement

/// Local to the title strip. Rotations already have a 1 Hz heartbeat; do
/// not keep a second timer or re-render the library to update a tiny label.
private struct QueueTiming: View {
    @ObservedObject var model: Controller
    @State private var instant=ProcessInfo.processInfo.systemUptime
    var body:some View {
        let seconds=model.fleet.remaining(for:model.target,at:instant) ?? model.plan.queue.interval*60
        let paused=model.effectivePause
        let subtitle=paused ? tr("轮播已暂停","Playlist paused"):model.upNext
        HStack(spacing:6) {
            Image(systemName:paused ? "pause.circle":"timer").accessibilityHidden(true)
            Text(PlaylistClock.durationLabel(seconds)).monospacedDigit().foregroundStyle(.primary)
                .accessibilityLabel(tr("轮播剩余时间","Time remaining"))
                .accessibilityValue(PlaylistClock.durationLabel(seconds))
            Text(subtitle).lineLimit(1).truncationMode(.middle).help(subtitle)
        }
        .font(.callout).foregroundStyle(.secondary)
        .onReceive(model.queuePulse) {instant=$0}
    }
}

struct QueuePane: View {
    @ObservedObject var model: Controller
    private var queue: Playlist { model.plan.queue }
    private var targetID: String { model.target }
    var body: some View {
        ScrollView {
            VStack(alignment:.leading,spacing:22) {
                HStack(alignment:.center,spacing:16) {
                    VStack(alignment:.leading,spacing:5) {
                        Text(model.display?.name ?? tr("当前屏幕","Current display")).font(.title2.weight(.semibold))
                        if queue.running && model.plan.enabled {
                            QueueTiming(model:model).id(model.target)
                        } else {
                            Text(queue.ids.count < 2 ? tr("选择至少两张壁纸即可轮播。","Choose at least two artworks to start.") : tr("暂停播放时，轮播也会停下。","The timer stops when playback pauses."))
                                .font(.callout).foregroundStyle(.secondary)
                        }
                    }
                    Spacer()
                    Button { model.advance() } label: { Label(model.advanceLabel,systemImage:queue.ids.count == 1 && model.plan.canPlayFromQueue ? "play.fill":"forward.end.fill") }
                        .disabled(!model.plan.canPlayFromQueue)
                    Toggle(tr("自动轮播","Auto play"),isOn:Binding(get:{queue.running},set:{ model.setRunning($0) }))
                        .toggleStyle(.switch).disabled(queue.ids.count<2)
                }
                HStack(spacing:24) {
                    Picker(tr("每隔","Every"),selection:Binding(get:{queue.interval},set:{ value in model.changePlan(targetID){$0.queue.interval=value} })) {
                        ForEach([1,5,10,15,30,60,120,360,720,1440],id:\.self) { n in
                            Text(n < 60 ? tr("\(n) 分钟","\(n) min") : tr("\(n/60) 小时","\(n/60) hr")).tag(n)
                        }
                    }.frame(width:176)
                    Toggle(tr("随机且不连续重复","Shuffle without repeats"),isOn:Binding(get:{queue.random},set:{new in model.changePlan(targetID){$0.queue.random=new}}))
                    Spacer()
                }
                Divider()
                if !queue.ids.isEmpty {
                    VStack(alignment:.leading,spacing:11) {
                        Text(tr("当前顺序","Play order")).font(.headline)
                        ForEach(Array(queue.ids.enumerated()),id:\.element) { index,id in
                            if let item=model.profile.item(id) {
                                HStack(spacing:13) {
                                    Text("\(index+1)").font(.callout.monospacedDigit()).foregroundStyle(.secondary).frame(width:18)
                                    Poster(item:item,directory:model.store.directory,radius:5,look:model.profile.choice(for:id,on:targetID).look,reference:model.display?.bounds.size).frame(width:72)
                                    Text(item.displayName).lineLimit(1)
                                    if model.activeItem?.id == id { Image(systemName:"display").foregroundStyle(Color.accentColor) }
                                    Spacer()
                                    Button { move(index, -1) } label: { Image(systemName:"chevron.up") }.disabled(index==0).help(tr("上移","Move up")).accessibilityLabel(tr("上移：","Move up: ")+item.displayName)
                                    Button { move(index, 1) } label: { Image(systemName:"chevron.down") }.disabled(index+1 == queue.ids.count).help(tr("下移","Move down")).accessibilityLabel(tr("下移：","Move down: ")+item.displayName)
                                    Button { model.toggleQueue(id) } label: { Image(systemName:"minus.circle") }.help(tr("从轮播移除","Remove from playlist")).accessibilityLabel(tr("从轮播移除：","Remove from playlist: ")+item.displayName)
                                }.buttonStyle(.borderless)
                            }
                        }
                    }
                    Divider()
                }
                Text(tr("选取壁纸","Choose wallpapers")).font(.headline)
                LazyVGrid(columns:[GridItem(.adaptive(minimum:155,maximum:235),spacing:15)],spacing:18) {
                    ForEach(model.catalog) { item in
                        let checked = queue.ids.contains(item.id)
                        Button { model.toggleQueue(item.id) } label: {
                            VStack(alignment:.leading,spacing:8) {
                                Poster(item:item,directory:model.store.directory,look:model.profile.choice(for:item.id,on:targetID).look,reference:model.display?.bounds.size)
                                Label(item.displayName,systemImage:checked ? "checkmark.circle.fill":"plus.circle")
                                    .lineLimit(1).foregroundStyle(checked ? Color.accentColor : .secondary)
                            }
                        }.buttonStyle(.plain).accessibilityAddTraits(checked ? .isSelected : [])
                    }
                }
            }.padding(28).frame(maxWidth:905)
        }
    }
    func move(_ index:Int,_ delta:Int) {
        let to=index+delta
        guard queue.ids.indices.contains(to) else { return }
        model.changePlan(targetID) { $0.queue.ids.swapAt(index,to) }
    }
}

struct ScreenPane: View {
    @ObservedObject var model: Controller
    var body: some View {
        ScrollView {
            VStack(alignment:.leading,spacing:24) {
                HStack {
                    VStack(alignment:.leading,spacing:5) {
                        Text(tr("每一块屏幕，独立播放","Independent playback")).font(.title2.weight(.semibold))
                        Text(tr("关闭后会露出原有桌面，不会修改系统壁纸。","Stop playback to reveal your original desktop. System wallpaper settings stay untouched."))
                            .foregroundStyle(.secondary)
                    }
                    Spacer()
                    if model.screens.count > 1 {
                        Button(tr("应用到全部","Apply to all")) { model.applyToAll() }.buttonStyle(.borderedProminent)
                    }
                }
                ForEach(model.screens) { screen in
                    let plan = model.profile.plans[screen.id] ?? DisplayPlan()
                    let chosen = model.profile.item(plan.choice.id) ?? .signature
                    let aspect=screen.bounds.width/max(1,screen.bounds.height)
                    let width=min(215,146*aspect)
                    HStack(spacing:25) {
                        VStack(spacing:0) {
                            Group {
                                if plan.enabled { Poster(item:chosen,directory:model.store.directory,radius:7,look:plan.choice.look,reference:screen.bounds.size,monitor:true) }
                                else {
                                    Rectangle().fill(.secondary.opacity(0.15)).aspectRatio(aspect,contentMode:.fit)
                                        .overlay { Label(tr("未启用","Off"),systemImage:"display").foregroundStyle(.secondary) }.clipShape(RoundedRectangle(cornerRadius:7))
                                }
                            }.frame(width:width).overlay(RoundedRectangle(cornerRadius:7).stroke(.primary.opacity(0.68),lineWidth:4))
                            Rectangle().fill(.secondary).frame(width:18,height:13)
                            Capsule().fill(.secondary).frame(width:66,height:4)
                        }.frame(width:215)
                        VStack(alignment:.leading,spacing:9) {
                            HStack(spacing:7) {
                                Text(screen.name).font(.headline)
                                if screen.primary { Text(tr("主屏幕","Main")).font(.caption.weight(.medium)).foregroundStyle(.secondary) }
                            }
                            Text("\(screen.resolution)   ·   \(screen.refresh) Hz   ·   \(Int(screen.scale))×").font(.callout.monospacedDigit()).foregroundStyle(.secondary)
                            if plan.enabled { Text(chosen.displayName).lineLimit(1) }
                            HStack(spacing:10) {
                                Button(tr("选择壁纸","Choose artwork")) { model.selectDisplay(screen.id);model.navigate(.gallery) }
                                if plan.enabled {
                                    if model.profile.canPause(screen.id) {
                                        Button((model.profile.paused || plan.paused) ? tr("继续","Resume"):tr("暂停","Pause")) { model.toggleTarget(screen.id) }
                                    }
                                    Button(tr("停用","Stop")) { model.disable(screen.id) }
                                } else {
                                    Button(tr("启用","Start")) { model.startDisplay(screen.id) }
                                }
                            }.padding(.top,5)
                        }
                        Spacer()
                    }.padding(.vertical,7)
                    Divider()
                }
                if model.activeCount > 0 {
                    HStack {
                        if model.hasTimedPlayback {
                            Button(model.allPaused ? tr("全部继续","Resume all") : tr("全部暂停","Pause all")) { model.toggleAll() }
                        }
                        Button(tr("全部停用","Stop all")) { model.stopAll() }
                    }
                }
            }.padding(28).frame(maxWidth:890)
        }
    }
}

/// Explain the *policy limit*, not inaccurate instantaneous FPS. Use the
/// same decision function as DesktopFleet so settings never promise 60 when
/// the current power policy requests 24.
enum PlaybackGuide {
    static func text(_ options:Options,energy e:EnergyState,refresh:Int) -> String? {
        let policy=RuntimePolicy.make(options:options,paused:e.suspended,occluded:false,battery:e.battery,lowPower:e.lowPower,hot:e.hot,refresh:refresh,preview:false)
        if e.suspended {return tr("屏幕休眠或会话暂停中。","Playback is suspended while the display or session is asleep.")}
        if policy.paused {return tr("电池供电，桌面已暂停。接入电源后自动继续。","Paused on battery. Playback resumes on external power.")}
        let reason:String
        if e.hot {reason=tr("设备正在降温","Thermal protection")}
        else if e.lowPower && options.conserveEnergy {reason=tr("低电量模式","Low Power Mode")}
        else if e.battery && options.conserveEnergy {reason=tr("电池供电","On battery")}
        else if policy.fps<options.fps {reason=tr("受显示器刷新率限制","Display refresh limit")}
        else {return nil}
        let cap=tr("\(reason) · 实时场景上限 \(policy.fps) FPS。","\(reason) · Live scenes capped at \(policy.fps) FPS.")
        if options.fullResolution && policy.resolutionLimit==2_000_000 {
            return cap + tr("节能期间暂不提高分辨率。"," Higher resolution is suspended to save energy.")
        }
        return cap
    }
}

struct Preferences: View {
    @ObservedObject var model: Controller
    @State private var reset = false
    var body: some View {
        Form {
            Section {
                Picker(tr("目标帧率","Target frame rate"),selection:model.option(\.fps)) {
                    ForEach([24,30,60],id:\.self) { rate in Text("\(rate) FPS").tag(rate) }
                }.pickerStyle(.segmented)
                Toggle(tr("提高实时场景分辨率","Higher resolution for live scenes"),isOn:model.option(\.fullResolution))
                    .help(tr("曜环会尽量使用原生分辨率。其他场景受素材、屏幕与节能策略限制。","Nocturne aims for native resolution. Artwork, the display and power settings may limit other scenes."))
                Toggle(tr("电池或低电量模式时节能","Conserve energy on battery or Low Power Mode"),isOn:model.option(\.conserveEnergy))
                Toggle(tr("使用电池时暂停桌面壁纸","Pause desktop wallpaper on battery"),isOn:model.option(\.pauseOnBattery))
                Toggle(tr("桌面完全被遮挡时暂停","Pause when the desktop is fully covered"),isOn:model.option(\.pauseOccluded))
            } header: { Text(tr("性能与电源","Performance & power")) } footer: {
                VStack(alignment:.leading,spacing:5) {
                    if let text=PlaybackGuide.text(model.profile.options,energy:model.energy,refresh:model.display?.refresh ?? 60) {
                        Label(text,systemImage:"leaf").foregroundStyle(.primary).fixedSize(horizontal:false,vertical:true)
                    }
                    Text(tr("帧率适用于实时场景与动图。视频使用原始时间轴，休眠时暂停。","Frame limits apply to live scenes and animated images. Movies retain their own timing. Playback pauses during sleep."))
                }
              }
            Section {
                Toggle(tr("视频静音","Mute videos"),isOn:model.option(\.muted))
                Slider(value:model.option(\.volume),in:0...1) { Text(tr("音量","Volume")) }.disabled(model.profile.options.muted)
            } header: { Text(tr("声音","Sound")) } footer: { Text(tr("预览始终静音。","Previews are always muted.")) }
            Section {
                Toggle(tr("登录时打开 Rotating Black","Open Rotating Black at login"),isOn:Binding(get:{model.login == .enabled || model.login == .requiresApproval},set:{ model.setLogin($0) }))
                if model.login == .requiresApproval {
                    Button(tr("在系统设置中检查登录项","Review Login Items in System Settings")) { SMAppService.openSystemSettingsLoginItems() }
                }
                HStack {
                    Text(tr("资料库","Library"))
                    Spacer()
                    Text(tr("\(model.profile.userMedia.count) 项本地作品","\(model.profile.userMedia.count) local artworks")).foregroundStyle(.secondary)
                    Button(tr("在访达中打开","Show in Finder")) {
                        do {
                            try FileManager.default.createDirectory(at:model.store.directory,withIntermediateDirectories:true)
                            model.flush()
                            // Backups require Profile.json and Media together.
                            if !NSWorkspace.shared.open(model.store.libraryFolder) {
                                model.alert=tr("未能打开资料库文件夹。","Could not open the library folder.")
                            }
                        } catch { model.alert=error.localizedDescription }
                    }
                }
                StorageRow(model:model,source:model.discovery)
                Button(tr("恢复播放默认值…","Restore playback defaults…")) { reset=true }
            } header: { Text(tr("通用","General")) }
            Section {
                HStack(spacing:13) {
                    Image(nsImage:NSApp.applicationIconImage).resizable().frame(width:55,height:55)
                    VStack(alignment:.leading,spacing:4) {
                        Text("Rotating Black").font(.headline)
                        let version=(Bundle.main.object(forInfoDictionaryKey:"CFBundleShortVersionString") as? String) ?? ""
                        let build=(Bundle.main.object(forInfoDictionaryKey:"CFBundleVersion") as? String) ?? ""
                        Text("\(version) (\(build))  ·  \(tr("原作","Original"))  爱运动的Cc")
                            .foregroundStyle(.secondary).font(.callout)
                    }
                    Spacer(minLength:12)
                    Button(tr("检查更新","Check for Updates")) {
                        Task { await model.updates.check(model, manual: true) }
                    }
                    Button(tr("使用指南与快捷键…","Guide & Shortcuts…")) {model.showGuide()}
                }
            } header: { Text(tr("关于","About")) }
        }
        .formStyle(.grouped)
        .frame(maxWidth:790)
        .onAppear { model.login = SMAppService.mainApp.status }
        .confirmationDialog(tr("恢复默认播放设置？","Restore playback defaults?"),isPresented:$reset,titleVisibility:.visible) {
            Button(tr("恢复默认值","Restore defaults")) { model.change { $0.options=Options() } }
            Button(tr("取消","Cancel"),role:.cancel) {}
        } message: { Text(tr("不会删除壁纸、预设和轮播，也不会更改登录项。","Your library, presets, playlists and login setting will not change.")) }
    }
}
