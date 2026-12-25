import Foundation

enum ProfileFailure: LocalizedError {
    case unreadable, newVersion, noStorage, incomplete, changed
    var errorDescription: String? {
        switch self {
        case .incomplete: return tr("资料库索引不完整。已保留原文件，请从只读横幅检查恢复方案。","The library index is incomplete. Originals are preserved. Review recovery from the read-only banner.")
        case .changed: return tr("资料库已发生变化，未覆盖任何内容。请重新打开应用。","The library changed. Nothing was overwritten. Reopen the app.")
        case .unreadable: return tr("设置文件无法读取，已保留原件，本次更改暂不写入。", "Settings could not be read. Your original is preserved; changes won't be saved.")
        case .newVersion: return tr("此资料来自更新版本。请使用新版打开。", "These settings were created by a newer version.")
        case .noStorage: return tr("无法打开本地资料库。", "The local library is unavailable.")
        }
    }
}

final class ProfileStore {
    struct Repair {
        fileprivate let original:Data?
        fileprivate var proposed:Profile
        fileprivate let indexed:Set<String>
        fileprivate let candidates:[Artwork]
        var found:Int {candidates.count}
        var backedUp:Bool {original != nil}
    }
    private struct Version:Decodable {let schema:Int}
    private struct RecoveredTitle:Decodable {let version:Int;let title:String}
    private(set) var repair:Repair?
    var libraryFolder:URL {config.deletingLastPathComponent()}
    let directory: URL
    let previewCache: URL
    private let config: URL
    private(set) var locked = false
    private let transient: Bool
    init(url: URL? = nil, transient: Bool = false) {
        let location = url ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first?.appendingPathComponent("K12 Rotating Black") ?? FileManager.default.temporaryDirectory.appendingPathComponent("K12-Ephemeral")
        let base = transient ? FileManager.default.temporaryDirectory.appendingPathComponent("K12Transient-"+UUID().uuidString) : location
        self.directory = base.appendingPathComponent("Media")
        let cache=transient || url != nil ? base : FileManager.default.urls(for:.cachesDirectory,in:.userDomainMask).first ?? base
        self.previewCache=cache.appendingPathComponent("K12-Previews",isDirectory:true)
        self.config = base.appendingPathComponent("Profile.json")
        self.transient = transient
    }

    func cleanTransientMedia() {
        let base=directory.deletingLastPathComponent()
        guard transient,base.lastPathComponent.hasPrefix("K12Transient-"),
              base.deletingLastPathComponent().standardizedFileURL.path==FileManager.default.temporaryDirectory.standardizedFileURL.path else {return}
        try? FileManager.default.removeItem(at:base)
    }

    /// A missing Profile.json is a first run only if there is no surviving
    /// managed artwork. Never start playback from a damaged or guessed index.
    func read() throws -> Profile {
        guard !transient else {return Profile()}
        repair=nil
        do {
            guard let data=try sourceData() else {
                let recovery=try prepareRepair(original:nil,raw:nil)
                if recovery.found>0 {repair=recovery;throw ProfileFailure.incomplete}
                return Profile()
            }
            let decoder=JSONDecoder()
            if let version=try? decoder.decode(Version.self,from:data),version.schema != 1 {
                throw ProfileFailure.newVersion
            }
            guard let initial=try? decoder.decode(Profile.self,from:data) else {
                repair=try? prepareRepair(original:data,raw:nil)
                throw ProfileFailure.unreadable
            }
            guard initial.schema==1 else {throw ProfileFailure.newVersion}
            var p=initial
            p.normalize()
            if p.userMedia.count != initial.userMedia.count || p.removed.count != initial.removed.count {
                repair=try prepareRepair(original:data,raw:initial)
                throw ProfileFailure.incomplete
            }
            // A crash between media staging and index commit can leave an
            // additional complete UUID directory even beside a valid index.
            let extra=try recoveredFiles(known:Set((p.userMedia.map(\.id)+p.removed.map(\.id)).map{$0.uppercased()}))
            if !extra.isEmpty {
                repair=try prepareRepair(original:data,raw:initial,found:extra)
                throw ProfileFailure.incomplete
            }
            return p
        } catch {
            locked=true
            throw (error as? ProfileFailure) ?? .unreadable
        }
    }

    private func sourceData() throws -> Data? {
        guard FileManager.default.fileExists(atPath:config.path) else {return nil}
        // A URL can retain stale metadata across an atomic replacement or
        // a failed save followed by a retry in the same run-loop turn.
        var current=URL(fileURLWithPath:config.path,isDirectory:false)
        current.removeAllCachedResourceValues()
        let props=try current.resourceValues(forKeys:[.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey])
        guard props.isRegularFile==true,props.isSymbolicLink != true,(props.fileSize ?? Int.max)<=32_000_000 else {
            throw ProfileFailure.unreadable
        }
        return try Data(contentsOf:current)
    }

    /// Inspect only the known layout of our own UUID media folder. Do not
    /// execute pages, load movie players, follow links or parse user files
    /// outside the library. Unknown files are deliberately left alone.
    private func recoveredFiles(known:Set<String>) throws -> [Artwork] {
        let fm=FileManager.default
        let keys:Set<URLResourceKey>=[.isDirectoryKey,.isSymbolicLinkKey,.isRegularFileKey,.fileSizeKey]
        func plain(_ url:URL,folder:Bool=false) -> Bool {
            var inspected=url
            inspected.removeAllCachedResourceValues()
            guard let v=try? inspected.resourceValues(forKeys:keys),v.isSymbolicLink != true else {return false}
            return folder ? v.isDirectory==true : v.isRegularFile==true && (v.fileSize ?? 0)>0
        }
        guard fm.fileExists(atPath:directory.path) else {return []}
        guard plain(directory,folder:true) else {throw ProfileFailure.noStorage}
        let roots=try fm.contentsOfDirectory(at:directory,includingPropertiesForKeys:[.isDirectoryKey,.isSymbolicLinkKey],options:.skipsHiddenFiles)
        var found=[Artwork]()
        var seen=known
        for folder in roots.sorted(by:{$0.lastPathComponent<$1.lastPathComponent}) {
            let id=folder.lastPathComponent
            guard let uuid=UUID(uuidString:id),!seen.contains(uuid.uuidString),plain(folder,folder:true) else {continue}
            let children=try fm.contentsOfDirectory(at:folder,includingPropertiesForKeys:Array(keys),options:.skipsHiddenFiles)
            var chosen:(MediaKind,String)?
            for file in children.sorted(by:{$0.lastPathComponent<$1.lastPathComponent}) {
                let name=file.lastPathComponent
                let ext=file.pathExtension.lowercased()
                if name=="site",plain(file,folder:true),plain(file.appendingPathComponent("index.html")) {
                    chosen=(.web,"site/index.html");break
                }
                guard file.deletingPathExtension().lastPathComponent=="content",plain(file) else {continue}
                if ext=="rbscene" {chosen=(.studio,name)}
                else if MediaLibrary.movies.contains(ext) {chosen=(.video,name)}
                else if MediaLibrary.images.contains(ext) {chosen=(ext=="gif" ? .animated:.image,name)}
                else if MediaLibrary.html.contains(ext) {chosen=(.web,name)}
                if chosen != nil {break}
            }
            guard let (kind,asset)=chosen else {continue}
            let label=tr("找回的\(kind.name)","Recovered \(kind.name)")+" · "+String(uuid.uuidString.prefix(6))
            let cover=plain(folder.appendingPathComponent("cover.jpg")) ? "cover.jpg":nil
            found.append(Artwork(id:id,title:label,kind:kind,asset:asset,poster:cover))
            seen.insert(uuid.uuidString)
        }
        return found
    }

    private func prepareRepair(original:Data?,raw:Profile?,found:[Artwork]?=nil) throws -> Repair {
        var p=raw ?? Profile()
        p.normalize()
        let known=Set((p.userMedia.map(\.id)+p.removed.map(\.id)).map{$0.uppercased()})
        let extras=try found ?? recoveredFiles(known:known)
        for var item in extras {
            let saved=raw?.removed.first{$0.id==item.id}
            let previous=saved?.item ?? raw?.userMedia.first{$0.id==item.id}
            if let title=previous?.title,!title.isEmpty {
                item.title=String(title.prefix(96))
            } else if item.kind == .studio {
                // Decode only a small header representation, never the image
                // or the player. A larger or broken file keeps a neutral name.
                let file=item.assetURL(in:directory)
                if let bytes=try? file.resourceValues(forKeys:[.fileSizeKey]).fileSize,bytes<=4_000_000,
                   let data=try? Data(contentsOf:file,options:.mappedIfSafe),
                   let header=try? JSONDecoder().decode(RecoveredTitle.self,from:data),
                   header.version==1,!header.title.isEmpty {item.title=String(header.title.prefix(60))}
            }
            // Preserve recoverable metadata but never re-activate ambiguous
            // artwork or a wallpaper previously removed by its owner.
            let favorites=saved?.favorite ?? raw?.favorites.contains(item.id) ?? false
            let presets=saved?.presets ?? raw?.presets.filter{$0.choice.id==item.id} ?? []
            let entry=RemovedArtwork(item:item,date:saved?.date ?? Date(),favorite:favorites,presets:presets,
                previousLook:saved?.previousLook ?? raw?.lastLooks[item.id],
                byDisplay:saved?.byDisplay ?? raw?.displayLooks(for:item.id) ?? [:])
            p.removed.append(entry)
        }
        p.stopEverything()
        p.firstRun=false
        p.normalize()
        return Repair(original:original,proposed:p,indexed:known,candidates:extras)
    }

    /// Called only after an explicit recovery confirmation. A future schema is
    /// never downgraded. Check for changes before writing and keep a byte-for-
    /// byte copy of any existing source even if a later step fails.
    func rebuildIndex() throws -> Profile {
        guard !transient,locked,let repair else {throw ProfileFailure.unreadable}
        // Another importer or backup restore can add, remove or rename a
        // recoverable item while the confirmation is visible, even if the
        // index itself is unchanged. Never commit a stale recovery list.
        guard try sourceData()==repair.original,
              try recoveredFiles(known:repair.indexed)==repair.candidates else {throw ProfileFailure.changed}
        if let original=repair.original {
            let backup=libraryFolder.appendingPathComponent("Profile.before-recovery-\(UUID().uuidString).json")
            try original.write(to:backup,options:.withoutOverwriting)
            guard try Data(contentsOf:backup)==original else {throw ProfileFailure.noStorage}
        }
        try commit(repair.proposed)
        self.repair=nil
        locked=false
        return repair.proposed
    }

    private func commit(_ state:Profile) throws {
        try FileManager.default.createDirectory(at:directory,withIntermediateDirectories:true)
        let encoder=JSONEncoder()
        encoder.outputFormatting=[.prettyPrinted,.sortedKeys]
        let data=try encoder.encode(state)
        guard data.count<=32_000_000 else {throw ProfileFailure.noStorage}
        try data.write(to:config,options:.atomic)
    }

    func write(_ state: Profile) throws {
        guard !transient else { return }
        guard !locked else { throw ProfileFailure.unreadable }
        try commit(state)
    }
}
