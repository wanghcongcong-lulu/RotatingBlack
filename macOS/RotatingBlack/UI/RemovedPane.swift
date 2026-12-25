import SwiftUI

/// A recovery shelf, not a second library: no playback, no automatic deletion,
/// and no accidental changes to the current display when restoring a project.
struct RemovedPane: View {
    @ObservedObject var model: Controller
    @State private var deleting: RemovedArtwork?

    var body: some View {
        Group {
            if model.profile.removed.isEmpty {
                ContentUnavailableView {
                    Label(tr("没有已移除的作品","No removed wallpapers"),systemImage:"trash")
                } description: {
                    Text(tr("从壁纸库移除的作品会保留在这里，不会自动删除。","Wallpapers removed from your library stay here until you delete them."))
                } actions: {
                    Button(tr("浏览壁纸库","Browse Library")) {model.navigate(.gallery)}
                }
            } else {
                ScrollView {
                    LazyVStack(alignment:.leading,spacing:0) {
                        Text(tr("恢复会找回收藏和预设，不会重新开启播放。只有永久删除后才会释放空间。","Restoring also brings back favorites and presets without starting playback. Permanent deletion frees the storage."))
                            .foregroundStyle(.secondary).font(.callout)
                            .fixedSize(horizontal:false,vertical:true).padding(.bottom,12)
                        ForEach(model.profile.removed) { entry in
                            row(entry)
                            Divider()
                        }
                    }.frame(maxWidth:760).padding(.horizontal,30).padding(.vertical,26)
                        .frame(maxWidth:.infinity)
                }
            }
        }.frame(maxWidth:.infinity,maxHeight:.infinity)
        .confirmationDialog(tr("永久删除这份作品？","Permanently delete this wallpaper?"),
                            isPresented:Binding(get:{deleting != nil},set:{if !$0 {deleting=nil}}),
                            titleVisibility:.visible,presenting:deleting) {entry in
            Button(tr("永久删除","Delete Permanently"),role:.destructive) {model.deletePermanently(entry)}
            Button(tr("取消","Cancel"),role:.cancel) {}
        } message: {entry in
            if entry.item.kind == .studio {
                Text(tr("将删除「\(entry.item.displayName)」的完整可编辑工程和预设。如果没有另行导出，这可能是唯一的工程文件。此操作无法撤销。","The editable project and presets for “\(entry.item.displayName)” will be deleted. If you never exported a copy, this may be your only project file. This cannot be undone."))
            } else {
                Text(tr("将删除「\(entry.item.displayName)」在资料库中的文件和预设。外部原件不受影响。此操作无法撤销。","The library files and presets for “\(entry.item.displayName)” will be deleted. External originals are not affected. This cannot be undone."))
            }
        }
    }

    private func row(_ entry: RemovedArtwork) -> some View {
        HStack(spacing:16) {
            Poster(item:entry.item,directory:model.store.directory).frame(width:114)
            VStack(alignment:.leading,spacing:5) {
                HStack(spacing:7) {
                    Text(entry.item.displayName).font(.headline).lineLimit(1)
                    if entry.favorite {
                        Image(systemName:"heart.fill").font(.caption2).foregroundStyle(.secondary)
                            .accessibilityLabel(tr("已收藏","Favorite"))
                    }
                }
                HStack(spacing:6) {
                    Text(entry.item.kind == .studio ? tr("可编辑工程","Editable project"):entry.item.kind.name)
                    Text("·")
                    Text(entry.date,format:.dateTime.year().month().day().hour().minute())
                }.font(.callout).foregroundStyle(.secondary)
            }
            Spacer(minLength:6)
            Button(tr("恢复","Restore")) {model.restore(entry)}
                .accessibilityLabel(tr("恢复「\(entry.item.displayName)」","Restore “\(entry.item.displayName)”"))
            Menu {
                Button(tr("永久删除…","Delete Permanently…"),role:.destructive) {deleting=entry}
            } label: { Image(systemName:"ellipsis.circle").font(.title3) }
            .fixedSize().menuStyle(.borderlessButton).menuIndicator(.hidden)
            .accessibilityLabel(tr("更多选项","More options"))
        }.padding(.vertical,16)
    }
}
