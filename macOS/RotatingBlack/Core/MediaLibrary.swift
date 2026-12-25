import AppKit
import CoreGraphics
import AVFoundation
import ImageIO
import UniformTypeIdentifiers

enum ImportIssue: LocalizedError {
    case unsupported, tooBig, invalidMovie, noAccess, folder, locked, noVideo, offline, empty
    case htmlSize, siteSize, siteItems
    var errorDescription: String? {
        switch self {
        case .unsupported: return tr("这种格式无法用作壁纸。", "This file type is not supported.")
        case .tooBig: return tr("单个媒体文件不能超过 4 GB。", "Choose a media file no larger than 4 GB.")
        case .htmlSize: return tr("单页 HTML 不能超过 48 MB。", "Choose a standalone HTML file no larger than 48 MB.")
        case .siteSize: return tr("网页文件夹中的素材不能超过 200 MB。", "The web folder’s assets exceed 200 MB.")
        case .siteItems: return tr("网页项目不能超过 1200 个文件和子目录。", "The web project exceeds 1,200 files and subfolders.")
        case .invalidMovie: return tr("macOS 无法播放此视频，或文件没有有效时长。", "macOS cannot play this movie or its duration is invalid.")
        case .noAccess: return tr("文件不可读，请重新选取原文件。", "This file is unavailable. Choose the original again.")
        case .folder: return tr("请选择包含 index.html、没有符号链接的本地网页文件夹。", "Choose a local folder with index.html and no symbolic links.")
        case .locked: return tr("资料库目前只读，请先检查设置文件。", "The library is read-only. Check your settings file first.")
        case .noVideo: return tr("未找到视频轨道。", "No video track was found.")
        case .offline: return tr("只能导入本地文件。", "Choose a local file.")
        case .empty: return tr("这个文件没有内容。", "That file is empty.")
        }
    }
}

enum MediaLibrary {
    static let movies = Set(["mov","m4v","mp4"])
    static let images = Set(["gif","png","jpg","jpeg","jpe","tif","tiff","heic","heif","webp","bmp","avif"])
    static let studioTypes = Set(["rbscene","json"])
    static var sceneType:UTType { UTType("app.k12.rotatingblack.scene") ?? UTType(filenameExtension:"rbscene",conformingTo:.json) ?? .json }
    static let html = Set(["htm","html"])
    static let webAssets = Set(["html","htm","css","js","mjs","json","txt","woff","woff2","ttf","otf","svg","mp4","mov","m4v","wav","mp3","ogg","glsl","frag","vert","bin","webm"]).union(images)

    static func saveScene(_ doc: StudioDocument, to directory: URL) async throws -> Artwork {
        let id=UUID().uuidString
        let parent=directory.appendingPathComponent(id,isDirectory:true)
        let fm=FileManager.default
        try fm.createDirectory(at:directory,withIntermediateDirectories:true)
        try fm.createDirectory(at:parent,withIntermediateDirectories:false)
        var committed=false
        defer { if !committed { try? fm.removeItem(at:parent) } }
        let bytes=try doc.encodeProject()
        try bytes.write(to:parent.appendingPathComponent("content.rbscene"),options:.atomic)
        let edge=Double(max(doc.photo.width,doc.photo.height))
        let ratio=min(1,640/edge)
        let width=max(1,Int(Double(doc.photo.width)*ratio)),height=max(1,Int(Double(doc.photo.height)*ratio))
        guard let ctx=CGContext(data:nil,width:width,height:height,bitsPerComponent:8,bytesPerRow:0,space:CGColorSpace(name:CGColorSpace.sRGB)!,bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue) else {throw StudioProblem.memory}
        ctx.interpolationQuality = .high
        ctx.draw(doc.photo,in:CGRect(x:0,y:0,width:width,height:height))
        guard let cover=ctx.makeImage() else { throw StudioProblem.memory }
        try writeJPEG(cover,to:parent.appendingPathComponent("cover.jpg"))
        try Task.checkCancellation()
        committed=true
        return Artwork(id:id,title:doc.savedTitle,kind:.studio,asset:"content.rbscene",poster:"cover.jpg",
                       detail:"\(doc.photo.width) × \(doc.photo.height)",added:Date())
    }

    /// The Windows editor's suggested workflow is to put its standalone
    /// index.html in a folder. Read the embedded project, never execute that
    /// HTML to recover it. A normal web package remains a web package.
    private static func embeddedProject(_ source:URL, bytes:Int) throws -> StudioDocument? {
        guard bytes > 0,bytes<=48_000_000 else {return nil}
        let data=try Data(contentsOf:source,options:.mappedIfSafe)
        guard data.range(of:Data(StudioDocument.marker.utf8)) != nil else {return nil}
        return try StudioDocument.decode(data)
    }

    static func importOne(_ source: URL, to directory: URL) async throws -> Artwork {
        guard source.isFileURL else { throw ImportIssue.offline }
        let scoped = source.startAccessingSecurityScopedResource()
        defer { if scoped { source.stopAccessingSecurityScopedResource() } }
        try Task.checkCancellation()
        let props = try source.resourceValues(forKeys: [.isDirectoryKey,.fileSizeKey,.isRegularFileKey,.isSymbolicLinkKey])
        guard props.isSymbolicLink != true else { throw ImportIssue.noAccess }
        let isFolder = props.isDirectory == true
        guard isFolder || props.isRegularFile == true else { throw ImportIssue.noAccess }
        guard isFolder || (props.fileSize ?? 0) > 0 else { throw ImportIssue.empty }
        let ext = source.pathExtension.lowercased()
        if !isFolder && studioTypes.contains(ext) {
            let doc=try StudioDocument.load(url:source)
            return try await saveScene(doc,to:directory)
        }
        if !isFolder && html.contains(ext),(props.fileSize ?? 0)>48_000_000 {throw ImportIssue.htmlSize}
        guard (props.fileSize ?? 0)<=4_000_000_000 else {throw ImportIssue.tooBig}
        if !isFolder && html.contains(ext),let doc=try embeddedProject(source,bytes:props.fileSize ?? 0) {
            return try await saveScene(doc,to:directory)
        }
        guard isFolder || movies.contains(ext) || images.contains(ext) || html.contains(ext) else { throw ImportIssue.unsupported }
        let id = UUID().uuidString
        let parent = directory.appendingPathComponent(id, isDirectory: true)
        let fm = FileManager.default
        try fm.createDirectory(at: directory, withIntermediateDirectories: true)
        try fm.createDirectory(at: parent, withIntermediateDirectories: false)
        var committed = false
        defer {
            // The UUID directory is created exclusively for this import. The
            // original user file is never a deletion target.
            if !committed { try? fm.removeItem(at: parent) }
        }
        let title = String((isFolder ? source : source.deletingPathExtension()).lastPathComponent.prefix(96))
        var entry = "content." + ext
        let kind: MediaKind
        var image: CGImage?
        var detail: String?
        if isFolder {
            let web = parent.appendingPathComponent("site")
            try copySite(source, to: web)
            // Read only the validated private copy. Keep the temporary site
            // uncommitted so defer removes it if we produce a Studio document.
            let index=web.appendingPathComponent("index.html")
            let count=try index.resourceValues(forKeys:[.fileSizeKey]).fileSize ?? 0
            if let doc=try embeddedProject(index,bytes:count) {
                return try await saveScene(doc,to:directory)
            }
            entry = "site/index.html"
            kind = .web
        } else {
            let file = parent.appendingPathComponent(entry)
            try fm.copyItem(at: source, to: file)
            try Task.checkCancellation()
            if movies.contains(ext) {
                let asset = AVURLAsset(url: file)
                let playable = try await asset.load(.isPlayable)
                let length = try await asset.load(.duration).seconds
                guard playable, length.isFinite, length > 0 else { throw ImportIssue.invalidMovie }
                guard let track = try await asset.loadTracks(withMediaType: .video).first else { throw ImportIssue.noVideo }
                let size = try await track.load(.naturalSize)
                detail = "\(Int(size.width)) × \(Int(size.height))"
                let generator = AVAssetImageGenerator(asset: asset)
                generator.appliesPreferredTrackTransform = true
                generator.maximumSize = CGSize(width: 640,height: 640)
                image = try await generator.image(at: CMTime(seconds: min(1,length*0.15),preferredTimescale: 600)).image
                kind = .video
            } else if images.contains(ext) {
                let src = try ImageCodec.source(file)
                let metadata = try ImageCodec.metadata(src)
                image = try ImageCodec.thumbnail(src,maxEdge: 640)
                kind = metadata.count > 1 && ext == "gif" ? .animated : .image
                detail = "\(metadata.width) × \(metadata.height)"
            } else {
                guard let text = try? String(contentsOf: file, encoding: .utf8), !text.isEmpty else { throw ImportIssue.unsupported }
                kind = .web
            }
        }
        if let image { try writeJPEG(image, to: parent.appendingPathComponent("cover.jpg")) }
        try Task.checkCancellation()
        committed = true
        return Artwork(id: id, title: title.isEmpty ? tr("未命名", "Untitled") : title,
                       kind: kind, asset: entry, poster: image == nil ? nil : "cover.jpg",
                       detail: detail, added: Date())
    }

    static func writeJPEG(_ image: CGImage, to file: URL) throws {
        guard let dest = CGImageDestinationCreateWithURL(file as CFURL, UTType.jpeg.identifier as CFString, 1, nil) else { throw ImportIssue.noAccess }
        CGImageDestinationAddImage(dest, image, [kCGImageDestinationLossyCompressionQuality: 0.88] as CFDictionary)
        guard CGImageDestinationFinalize(dest) else { throw ImportIssue.noAccess }
    }

    private static func copySite(_ source: URL, to directory: URL) throws {
        let fm = FileManager.default
        let keys: Set<URLResourceKey> = [.isSymbolicLinkKey,.isRegularFileKey,.isDirectoryKey,.fileSizeKey]
        guard fm.fileExists(atPath: source.appendingPathComponent("index.html").path),
              let items = fm.enumerator(at: source, includingPropertiesForKeys: Array(keys), options: [.skipsHiddenFiles,.skipsPackageDescendants]) else { throw ImportIssue.folder }
        var count = 0, bytes = 0
        try fm.createDirectory(at: directory, withIntermediateDirectories: false)
        for case let url as URL in items {
            try Task.checkCancellation()
            let props = try url.resourceValues(forKeys: keys)
            guard props.isSymbolicLink != true else { throw ImportIssue.folder }
            let subpath = url.standardizedFileURL.pathComponents.dropFirst(source.standardizedFileURL.pathComponents.count)
            guard !subpath.isEmpty, subpath.count < 24, !subpath.contains("..") else { throw ImportIssue.folder }
            let dest = directory.appendingPathComponent(subpath.joined(separator: "/"))
            count += 1
            guard count <= 1200 else { throw ImportIssue.siteItems }
            if props.isDirectory == true {
                try fm.createDirectory(at: dest, withIntermediateDirectories: true)
            } else if props.isRegularFile == true, webAssets.contains(url.pathExtension.lowercased()) {
                bytes += props.fileSize ?? 0
                guard bytes <= 200_000_000 else { throw ImportIssue.siteSize }
                try fm.copyItem(at: url, to: dest)
            }
        }
        guard let data = try? directory.appendingPathComponent("index.html").resourceValues(forKeys: [.fileSizeKey,.isRegularFileKey]),
              data.isRegularFile == true, (data.fileSize ?? 0) > 0 else { throw ImportIssue.folder }
    }
}

extension Controller {
    func showImportPanel() {
        guard !importing,!ending else { return }
        let panel = NSOpenPanel()
        panel.title = tr("导入本地壁纸","Import local wallpaper")
        panel.message = tr("选择视频、图片、GIF、.rbscene 或本地网页。网页项目请选含 index.html 的文件夹。原件会保留。","Choose movies, images, GIFs, .rbscene or offline HTML. For websites, select a folder containing index.html. Originals stay in place.")
        panel.prompt = tr("导入","Import")
        panel.canChooseDirectories = true
        panel.canChooseFiles = true
        panel.allowsMultipleSelection = true
        panel.allowedContentTypes = [.movie, .image, .html, .folder, MediaLibrary.sceneType]
        panel.resolvesAliases = true
        let complete: (NSApplication.ModalResponse) -> Void = { [weak self] result in
            if result == .OK { self?.importFiles(panel.urls) }
        }
        if let window = NSApp.keyWindow { panel.beginSheetModal(for: window,completionHandler: complete) }
        else { panel.begin(completionHandler: complete) }
    }

    func importFiles(_ urls: [URL]) {
        guard !importing,!ending,!urls.isEmpty else { return }
        guard !store.locked else { alert = ImportIssue.locked.localizedDescription; return }
        // An import is a background operation, not permission to pull the
        // user out of a new selection, a different display or Studio.
        let origin=section, preview=draft, display=target, activity=studio.activity
        importing = true
        importJob = Task {
            defer { importing=false; importJob=nil }
            var success: [Artwork] = [], issues: [String] = []
            for url in urls {
                do {
                    let item = try await MediaLibrary.importOne(url, to: store.directory)
                    try adopt(item)
                    success.append(item)
                } catch {
                    issues.append("\(url.lastPathComponent): \(error.localizedDescription)")
                }
            }
            if let last = success.last {
                if section==origin && draft==preview && target==display && studio.activity==activity &&
                    section != .studio && !studio.busy {
                    navigate(.gallery);choose(last.id)
                }
                inform(tr("已导入 \(success.count) 项，原件未改动。","Imported \(success.count). Originals preserved."))
            }
            if !issues.isEmpty { alert = issues.prefix(4).joined(separator: "\n") }
            return issues.isEmpty
        }
    }

    func removeImported(_ item: Artwork) {
        guard !item.isBuiltIn, UUID(uuidString:item.id) != nil,
              profile.userMedia.contains(where:{$0.id == item.id}) else {return}
        do {
            try persist { $0.moveToRemoved(item.id) }
            forgetPreviews(for:item.id)
            studio.forgetLibraryEdition(item.id)
            if draft.id == item.id { choose(plan.choice.id) }
            inform(tr("已移至“最近移除”，可随时恢复。","Moved to Removed. You can restore it anytime."))
        } catch {alert=error.localizedDescription}
    }

    func restore(_ entry: RemovedArtwork) {
        guard let saved=profile.removed.first(where:{$0.id == entry.id}) else {return}
        let url=saved.item.assetURL(in:store.directory)
        guard FileManager.default.isReadableFile(atPath:url.path) else {
            alert=tr("找不到这份作品文件。记录会保留，找回文件后可再次尝试。","This file is missing. Its record will stay here so you can try again.")
            return
        }
        do {
            try persist { $0.restoreRemoved(saved.id) }
            navigate(.gallery);choose(saved.id)
            inform(tr("已恢复「\(saved.item.displayName)」，没有改动当前桌面。","Restored “\(saved.item.displayName)” without changing your desktop."))
        } catch {alert=error.localizedDescription}
    }

    /// Called only from the destructive confirmation in the Removed section.
    /// A damaged index may neither delete built-ins nor target an active folder.
    func deletePermanently(_ entry: RemovedArtwork) {
        guard let saved=profile.removed.first(where:{$0.id == entry.id}),
              let uuid=UUID(uuidString:saved.id),
              !profile.userMedia.contains(where:{UUID(uuidString:$0.id) == uuid}) else {return}
        let folder=store.directory.appendingPathComponent(saved.id,isDirectory:true)
        let fm=FileManager.default
        do {
            try persist { $0.removed.removeAll{$0.id == saved.id} }
            if fm.fileExists(atPath:folder.path) {
                do {try fm.removeItem(at:folder)}
                catch {
                    // Preserve access to a file we could not delete.
                    try persist { $0.removed.insert(saved,at:0) }
                    throw error
                }
            }
            inform(tr("已永久删除「\(saved.item.displayName)」。","Permanently deleted “\(saved.item.displayName)”."))
        } catch {alert=error.localizedDescription}
    }
}
