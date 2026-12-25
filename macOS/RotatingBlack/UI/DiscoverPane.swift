import SwiftUI

private func fileSizeText(_ bytes:Int64) -> String {
    ByteCountFormatter.string(fromByteCount:bytes,countStyle:.file)
}

struct DiscoverPane:View {
    @ObservedObject var model:Controller
    @ObservedObject var source:Discovery
    @State private var confirmDisconnect=false
    @State private var showDownloads=false
    var body:some View {
        VStack(spacing:0) {
            if !source.connected { entry }
            else {
                controls
                Divider()
                if !source.transfers.isEmpty { downloads }
                if let issue=source.error {
                    HStack(spacing:10) {
                        Image(systemName:"exclamationmark.triangle")
                        Text(issue).font(.callout).lineLimit(2)
                        Spacer()
                        Button(tr("重试","Retry")) {source.connect()}
                    }.padding(.horizontal,24).padding(.vertical,15)
                }
                if source.catalog.isEmpty {
                    Spacer()
                    if source.loading {
                        ProgressView(tr("正在读取原版目录…","Loading the original catalog…"))
                        Button(tr("取消","Cancel")) {source.disconnect()}.buttonStyle(.link).padding(.top,12)
                    } else {
                        ContentUnavailableView(tr("暂时无法浏览在线壁纸","Can’t show online wallpapers"),systemImage:"icloud.slash",
                            description:Text(tr("已保存的作品仍能离线使用。","Everything in your library still works offline.")))
                        Button(tr("返回壁纸库","Back to Library")) {model.navigate(.gallery)}
                    }
                    Spacer()
                } else { collection }
            }
        }
        .confirmationDialog(tr("要断开连接并取消未完成的下载吗？","Disconnect and cancel pending downloads?"),isPresented:$confirmDisconnect,titleVisibility:.visible) {
            Button(tr("断开连接","Disconnect"),role:.destructive){source.disconnect()}
            Button(tr("取消","Cancel"),role:.cancel){}
        }
    }

    private var entry:some View {
        VStack(spacing:0) {
            Spacer(minLength:12)
            Image(systemName:"globe.asia.australia").font(.system(size:56,weight:.ultraLight))
                .symbolRenderingMode(.hierarchical).foregroundStyle(.secondary)
                .padding(.bottom,21)
            Text(tr("探索更多壁纸","Discover more wallpapers")).font(.system(size:23,weight:.semibold))
            Text(tr("按需连接 Rotating Black 原版目录。\n封面会缓存在这台 Mac，下载的作品可离线播放。","Connect to the original Rotating Black catalog on demand.\nCovers are cached on this Mac. Saved artwork works offline."))
                .multilineTextAlignment(.center).foregroundStyle(.secondary).lineSpacing(4)
                .padding(.top,12)
            Button(tr("连接原版目录","Connect to Catalog")) {source.connect()}
                .buttonStyle(.borderedProminent).controlSize(.large).padding(.top,24)
            Button(tr("浏览本地壁纸库","Browse your library")) {model.navigate(.gallery)}
                .buttonStyle(.link).padding(.top,14)
            Spacer()
            VStack(spacing:5) {
                Label(tr("不会上传照片、作品或资料库，不在启动时自动连接。","No personal photos, work or library uploads. No connection at launch."),systemImage:"lock")
                Text(tr("官网与云端双线路 · 自动选择可用连接","Website and cloud routes · Automatic selection"))
            }.font(.caption).foregroundStyle(.secondary).padding(.bottom,25)
        }.frame(maxWidth:.infinity)
    }

    private var controls:some View {
        HStack(spacing:13) {
            TextField(tr("搜索作品、标签或作者","Search titles, tags or artists"),text:$source.query).textFieldStyle(.roundedBorder).frame(maxWidth:240)
            Picker(tr("类型","Category"),selection:$source.category) {
                Text(tr("全部类别","All categories")).tag("")
                ForEach(source.categories,id:\.self) {category in Text(Discovery.categoryName(category)).tag(category)}
            }.labelsHidden().fixedSize()
            Toggle(tr("仅动态","Motion only"),isOn:$source.onlyMotion)
            Spacer(minLength:5)
            Picker(tr("排序","Sort"),selection:$source.sort) {
                ForEach(Discovery.Sort.allCases) { s in Text(s.name).tag(s)}
            }.labelsHidden().fixedSize()
            if source.loading {ProgressView().controlSize(.small)}
            else {
                Button {source.connect()} label:{Image(systemName:"arrow.clockwise")}
                    .help(tr("刷新","Refresh")).accessibilityLabel(tr("刷新","Refresh"))
            }
            Button { if source.active>0 {confirmDisconnect=true} else {source.disconnect()} } label:{Image(systemName:"icloud.slash")}
                .help(tr("断开本次连接","Disconnect")).accessibilityLabel(tr("断开本次连接","Disconnect"))
        }.padding(.horizontal,22).frame(height:56)
    }
    private var collection:some View {
        let filtered=source.filtered
        return ScrollView {
            if filtered.isEmpty {
                ContentUnavailableView.search(text:source.query)
                Button(tr("清除筛选","Clear filters")) { source.query="";source.category="";source.onlyMotion=false }
            } else {
                LazyVGrid(columns:[GridItem(.adaptive(minimum:199,maximum:297),spacing:18)],alignment:.leading,spacing:23) {
                    ForEach(filtered) {item in
                        let local=model.profile.userMedia.first {
                            $0.sourceID==item.id && ($0.sourceVersion ?? 1)==item.version && (item.sha256==nil || item.sha256==$0.sha256)
                        }
                        let job=source.transfers.first{$0.id==item.id}
                        CatalogTile(item:item,local:local,job:job,shelf:source.shelf,locked:model.store.locked) {
                            if let local {model.navigate(.gallery);model.choose(local.id)}
                            else if let job,job.running {source.cancel(item.id)}
                            else {source.enqueue(item,model:model);showDownloads=true}
                        }
                    }
                }.padding(23)
            }
        }
    }

    @ViewBuilder private var downloads:some View {
        VStack(spacing:10) {
            HStack {
                DisclosureGroup(isExpanded:$showDownloads) {
                    EmptyView()
                } label:{
                    Text(tr("下载任务 · \(source.transfers.count)","Downloads · \(source.transfers.count)")).font(.headline)
                }
                Spacer()
                if source.active==0 {
                    Button(tr("清除记录","Clear list")) {for i in source.transfers.map(\.id) {source.dismiss(i)}}.buttonStyle(.link)
                }
            }
            if showDownloads {
                ScrollView {
                    VStack(spacing:8) {
                        ForEach(source.transfers) { task in
                            HStack(spacing:10) {
                                Text(task.item.title).lineLimit(1).frame(width:145,alignment:.leading)
                                transferStatus(task)
                                Spacer(minLength:0)
                                if task.running {
                                    Button(tr("取消","Cancel")){source.cancel(task.id)}
                                } else {
                                    Button(tr("重试","Retry")){source.enqueue(task.item,model:model)}
                                    Button {source.dismiss(task.id)} label:{Image(systemName:"xmark")}
                                        .accessibilityLabel(tr("移除下载记录","Dismiss download"))
                                }
                            }.font(.callout).controlSize(.small)
                        }
                    }
                }.frame(height:min(150,CGFloat(source.transfers.count)*32))
            }
        }.padding(.horizontal,23).padding(.vertical,12)
        Divider()
    }
    @ViewBuilder private func transferStatus(_ state:DownloadState) -> some View {
        switch state.phase {
        case .waiting:Text(tr("等待中","Queued")).foregroundStyle(.secondary)
        case .cancelled:Text(tr("已取消","Cancelled")).foregroundStyle(.secondary)
        case .verifying:ProgressView().controlSize(.small); Text(tr("校验并保存…","Verifying…"))
        case .failed(let issue):Text(issue).foregroundStyle(.secondary).lineLimit(1).help(issue)
        case .running:
            if let fraction=state.fraction {ProgressView(value:fraction).frame(maxWidth:150)}
            else {ProgressView().controlSize(.small)}
            Text(fileSizeText(state.received)).monospacedDigit()
            if state.speed>0 { Text(fileSizeText(Int64(state.speed))+"/s").foregroundStyle(.secondary).monospacedDigit() }
        }
    }
}

private struct CatalogTile:View {
    let item:CatalogItem
    let local:Artwork?
    let job:DownloadState?
    let shelf:PreviewShelf
    let locked:Bool
    let action:()->Void
    @State private var cover:CGImage?
    @State private var loading=false
    private var command:String {
        if local != nil {return tr("查看","View")}
        if let job { return job.running ? tr("取消","Cancel") : tr("重试","Retry") }
        return tr("下载","Get")
    }
    var body:some View {
        VStack(alignment:.leading,spacing:9) {
            Rectangle().fill(Color(nsColor:.underPageBackgroundColor)).aspectRatio(16/9,contentMode:.fit)
                .overlay {
                    if let cover {Image(decorative:cover,scale:1).resizable().scaledToFill()}
                    else if loading {ProgressView().controlSize(.small)}
                    else {Image(systemName:item.animated ? "play.rectangle":"photo").foregroundStyle(.secondary).font(.title)}
                }
                .overlay(alignment:.bottomLeading) {
                    Text(item.typeName).font(.caption.weight(.medium)).foregroundStyle(.white)
                        .padding(.horizontal,7).padding(.vertical,3).background(.black.opacity(0.56),in:Capsule()).padding(8)
                }.clipShape(RoundedRectangle(cornerRadius:11))
            HStack(spacing:8) {
                VStack(alignment:.leading,spacing:4) {
                    Text(item.title).font(.callout.weight(.medium)).lineLimit(1)
                    Text([item.author,item.bytes>0 ? fileSizeText(item.bytes) : item.resolution].filter{!$0.isEmpty}.joined(separator:" · "))
                        .font(.caption).lineLimit(1).foregroundStyle(.secondary)
                }
                Spacer(minLength:0)
                Button(command,action:action).disabled(locked && local==nil)
                    .accessibilityLabel("\(command) \(item.title)")
            }
        }
        .help(item.summary.isEmpty ? item.title : item.summary)
        .task(id:item.id+item.updated) {
            loading=true;cover=nil
            let result=await shelf.preview(item)
            if !Task.isCancelled {cover=result;loading=false}
        }
    }
}

struct StorageRow:View {
    @ObservedObject var model:Controller
    @ObservedObject var source:Discovery
    var body:some View {
        HStack {
            Text(tr("在线封面缓存","Online cover cache"))
            Spacer()
            Text(fileSizeText(source.cacheBytes)).foregroundStyle(.secondary)
            Button(tr("清空缓存","Clear cache")) {
                Task {do {try await source.clearCache()} catch {model.alert=error.localizedDescription}}
            }
            .disabled(source.cacheBytes==0)
            .help(tr("只清理在线封面，不删除壁纸或创作。","Only downloaded thumbnails are removed, never artwork or projects."))
        }.task {await source.updateStorage()}
    }
}
