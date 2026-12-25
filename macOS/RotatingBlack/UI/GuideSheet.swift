import SwiftUI

enum GuidePage:String, CaseIterable, Identifiable {
    case desktop, library, studio, keys
    var id:String { rawValue }
    var title:String {
        switch self {
        case .desktop: return tr("桌面播放","Desktop")
        case .library: return tr("资料库","Library")
        case .studio: return tr("创作室","Studio")
        case .keys: return tr("快捷键","Shortcuts")
        }
    }
    init(section:SectionID) {
        switch section {
        case .studio: self = .studio
        case .discover,.removed,.favorites,.recent: self = .library
        case .preferences: self = .keys
        default: self = .desktop
        }
    }
}

/// The first paragraph answers "Why is it not moving?" using only the
/// selected display's real state. No extra polling or telemetry.
enum DesktopHint:Equatable {
    case error, off, photo, paused, sleep, battery, hidden, preview, playing

    static func current(problem:Bool, enabled:Bool, timed:Bool, paused:Bool,
                        suspended:Bool, batteryHold:Bool, held:Bool, previewPaused:Bool) -> Self {
        if problem {return .error}
        if !enabled {return .off}
        if !timed {return .photo}
        if paused {return .paused}
        if suspended {return .sleep}
        if batteryHold {return .battery}
        if held {return .hidden}
        if previewPaused {return .preview}
        return .playing
    }
    @MainActor static func read(_ app:Controller) -> Self {
        .current(problem:app.playbackIssue != nil, enabled:app.plan.enabled,
                 timed:app.profile.canPause(app.target), paused:app.profile.paused || app.plan.paused,
                 suspended:app.energy.suspended, batteryHold:app.energy.battery && app.profile.options.pauseOnBattery,
                 held:app.effectivePause, previewPaused:app.previewPaused && app.section.isCollection && app.selected.kind != .image)
    }
    var advice:String {
        switch self {
        case .error: return tr("查看窗口顶部提示。若文件丢失，先找回文件再重试；轮播会尽量跳过失效项。","Check the notice above your artwork. Restore missing files before retrying. A playlist can skip unavailable items.")
        case .off: return tr("先选右上角的显示器，再点「应用到桌面」。翻看作品和暂停预览都不会改变桌面。","Choose a display at the top right, then select Apply to Desktop. Browsing and pausing a preview leave your desktop alone.")
        case .photo: return tr("这里用的是静态照片。要让局部动起来，右键这张照片，选「在创作室编辑」。","This display uses a still image. To animate a part of it, right-click the photo and choose Edit in Studio.")
        case .paused: return tr("桌面已手动暂停。打开「显示器」，在这块屏幕的作品旁点「继续」。","Playback is paused. Open Displays and click Resume next to this screen’s artwork.")
        case .sleep: return tr("系统或屏幕正处于休眠或暂离状态。会话恢复且屏幕唤醒后再继续。","The Mac, display or current session is inactive. Playback can resume when the session and display return.")
        case .battery: return tr("「使用电池时暂停」正在生效。接通电源，或在设置里关闭这项即可。","Pause on battery is active. Connect power or turn off this option in Settings.")
        case .hidden: return tr("桌面被完全挡住，正在节能。移开遮挡或返回桌面后会继续。","The desktop is fully covered. Reveal it or return to its space to resume playback.")
        case .preview: return tr("暂停的是预览，不是桌面。点大图右下角的播放按钮即可继续预览。","Only the preview is paused. Use the play button on the artwork to resume it.")
        case .playing: return tr("关闭窗口即可专心工作。壁纸会留在桌面上；从菜单栏或再次打开应用就能找回控制窗口。","Close this window to keep just the desktop. Use the menu bar or open the app again to return to the controls.")
        }
    }
}

struct GuideSheet:View {
    @ObservedObject var model:Controller
    private func hint(_ symbol:String,_ title:String,_ text:String) -> some View {
        HStack(alignment:.top,spacing:14) {
            Image(systemName:symbol).font(.system(size:17,weight:.regular))
                .foregroundStyle(.secondary).frame(width:24,height:20).accessibilityHidden(true)
            VStack(alignment:.leading,spacing:4) {
                Text(title).fontWeight(.semibold).lineLimit(1).truncationMode(.middle).help(title)
                Text(text).foregroundStyle(.secondary).lineSpacing(2).fixedSize(horizontal:false,vertical:true)
            }
        }.frame(maxWidth:.infinity,alignment:.leading)
            .accessibilityElement(children:.ignore)
            .accessibilityLabel(title).accessibilityValue(text)
    }
    private func shortcut(_ key:String,_ title:String) -> some View {
        HStack(spacing:14) {
            Text(title)
            Spacer()
            Text(key).font(.system(size:13,weight:.medium,design:.rounded))
                .padding(.horizontal,8).padding(.vertical,3)
                .background(.quaternary,in:RoundedRectangle(cornerRadius:6))
        }.accessibilityElement(children:.ignore)
            .accessibilityLabel(title).accessibilityValue(key)
    }
    @ViewBuilder private var details:some View {
        switch model.guidePage {
        case .desktop:
            let screen=model.display?.name ?? tr("当前显示器","This display")
            let hintState=DesktopHint.read(model)
            hint("display",screen+"  ·  "+model.status,hintState.advice)
            hint("slider.horizontal.3",tr("试调与应用","Preview and apply"),
                 tr("小滑杆表示有未应用的调整，切换作品后仍会保留到本次退出。要留到下次，存成预设。调整已应用的作品时，桌面会实时跟随。",
                    "The sliders symbol marks edits kept until you quit. Save a preset to keep them longer. Editing the applied artwork updates the desktop live."))
            hint("rectangle.stack",tr("轮播只计播放时间","Playlists count active time"),
                 tr("在「轮播」中选至少两件作品，打开自动轮播。每块屏幕单独计时；暂停时倒计时也会停下。","Select two or more works in Playlist, then turn on Auto Play. Each screen has its own timer, which stops when paused."))
            hint("stop.circle",tr("怎样恢复系统桌面？","Return to your original desktop"),
                 tr("在「显示器」点「停用」。仅退出 Rotating Black，下一次打开仍会恢复上次启用的桌面。","Choose Stop in Displays. Quitting alone restores your original desktop only until the next launch."))
        case .library:
            hint("arrow.down.doc",tr("导入自己的作品","Bring your own media"),
                 tr("把照片、动图、视频或自包含网页拖进图库。Rotating Black 复制原件到本机资料库，不会移动原文件。","Drag photos, GIFs, videos or self-contained pages into the library. Rotating Black copies them locally and leaves originals in place."))
            hint("globe",tr("何时会联网？","When does Rotating Black go online?"),
                 tr("本地播放不依赖账号或网络。「探索」需手动连接才会请求目录、在线封面和你选择的内容。只打开可信的本地网页。","Local playback needs no account or network. Discover requests the catalog and online covers when you connect. Import only local web pages you trust."))
            hint("arrow.uturn.backward",tr("误移除可以找回","Restore a removed artwork"),
                 tr("在「最近移除」恢复时会带回收藏和预设，但不会自动替换桌面。永久删除前，请确认创作工程另有备份。","Removed restores favorites and presets without switching your desktop. Back up Studio projects before permanently deleting them."))
            hint("externaldrive",tr("完整备份","Back up everything"),
                 tr("到设置点「在访达中打开」，退出 Rotating Black，再复制整个资料库文件夹。只复制索引不能带走壁纸。","In Settings, choose Show in Finder, quit Rotating Black, then copy the entire library folder. The index alone does not include your media."))
        case .studio:
            hint("photo",tr("从一张照片开始","Start with a photo"),
                 tr("打开自己的底图，或选「午夜来雪」试试粒子效果。","Open a photo or choose Midnight Snow to explore particle effects."))
            hint("paintbrush",tr("只让你画过的地方动","Paint only what should move"),
                 tr("在微风、水波和呼吸中选一层，在涂抹模式拖动画笔。青色是当前层的范围；擦除只影响这一层。","Pick a motion layer, then drag in Paint mode. Cyan shows that layer's mask. The eraser affects just the selected layer."))
            hint("play",tr("先预览，再决定","Preview before applying"),
                 tr("切回预览，调速度、强度和粒子。点击涟漪和视差只用于互动预览，不会监听桌面操作。","Return to Preview to adjust speed, intensity and particles. Interactive ripples and parallax stay in the preview, not on your desktop."))
            hint("square.and.arrow.up",tr("带走可编辑的工程","Keep an editable copy"),
                 tr("存入壁纸库可在本机继续修改；导出 .rbscene 可带走底图、蒙版和参数。分享文件前记得检查底图。","Save to the library to keep editing here. Export an .rbscene file to take the image, masks and settings with you. Check the included photo before sharing."))
        case .keys:
            VStack(spacing:5) {
                shortcut("⌘ F  /  ↩",tr("搜索壁纸  /  预览首项","Find wallpaper  /  Preview first result"))
                shortcut("⌘ [  /  ⌘ ]",tr("预览上一张  /  下一张","Previous  /  Next preview"))
                shortcut("⌘ Y  /  Esc",tr("放大预览  /  返回","Large preview  /  Back"))
                shortcut("⌃ ⌘ F",tr("进入或退出全屏幕","Toggle full screen"))
                shortcut("⌘ ↩",tr("应用到当前显示器","Apply to the selected display"))
                shortcut("⌘ O",tr("导入作品，或在创作室打开文件","Import artwork or open a file in Studio"))
                shortcut("⌘ Z  /  ⇧ ⌘ Z",tr("撤销  /  重做文字或蒙版","Undo  /  Redo text or mask edits"))
                shortcut("⌘ ,",tr("设置","Settings"))
                shortcut("⌘ /",tr("使用指南","User guide"))
                shortcut("⌘ W  /  ⌘ Q",tr("关窗保留壁纸  /  退出软件","Close window, keep wallpaper  /  Quit"))
            }
        }
    }
    var body:some View {
        VStack(alignment:.leading,spacing:0) {
            HStack(spacing:12) {
                Image(nsImage:NSApp.applicationIconImage).resizable().frame(width:36,height:36).accessibilityHidden(true)
                Text(tr("Rotating Black 使用指南","Rotating Black User Guide")).font(.system(size:19,weight:.semibold))
                Spacer()
                Button(tr("完成","Done")) {model.guideOpen=false}
                    .buttonStyle(.borderedProminent).keyboardShortcut(.defaultAction)
            }.padding(.bottom,17)
            Picker(tr("主题","Topic"),selection:$model.guidePage) {
                ForEach(GuidePage.allCases) { page in Text(page.title).tag(page) }
            }.labelsHidden().pickerStyle(.segmented).padding(.bottom,9)
            ScrollView {
                VStack(alignment:.leading,spacing:18) {details}
                    .accessibilityElement(children:.contain)
                    .frame(maxWidth:.infinity,alignment:.leading)
                    .padding(.horizontal,5).padding(.vertical,10)
            }.id(model.guidePage).scrollBounceBehavior(.basedOnSize)
        }.padding(.horizontal,26).padding(.top,21).padding(.bottom,12)
        .frame(width:610,height:425)
        .onExitCommand {model.guideOpen=false}
    }
}
