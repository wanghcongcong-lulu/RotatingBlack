import Foundation
import CoreGraphics
import ImageIO
import CryptoKit

/// Only store thumbnails are disposable. Imported and downloaded media, personal
/// presets, drafts and the original bundled artwork live outside this cache.
actor PreviewShelf {
    private let root:URL
    private let client:CatalogClient
    private var generation=0
    private var writes=0
    private var activeRequests=0
    private let memory=NSCache<NSString,CGImage>()
    init(root:URL,client:CatalogClient) {
        self.root=root;self.client=client
        memory.totalCostLimit=16*1024*1024
        memory.countLimit=72
    }
    private func bitmap(_ src:CGImageSource) -> CGImage? {
        guard (try? ImageCodec.metadata(src)) != nil else {return nil}
        return try? ImageCodec.thumbnail(src,maxEdge:500)
    }
    private func decode(_ path:URL) -> CGImage? {
        guard let src=try? ImageCodec.source(path) else {return nil}
        return bitmap(src)
    }
    func preview(_ item:CatalogItem) async -> CGImage? {
        guard item.hasCover,!Task.isCancelled else {return nil}
        let key="\(item.id):\(item.sha256 ?? ""):\(item.version):\(item.updated)"
        if let cached=memory.object(forKey:key as NSString) { return cached }
        let stamp=generation
        let name=SHA256.hash(data:Data(key.utf8)).map{String(format:"%02x",$0)}.joined()+".image"
        let url=root.appendingPathComponent(name)
        var image=decode(url)
        if image==nil {
            while activeRequests>=4 {
                if Task.isCancelled || stamp != generation {return nil}
                try? await Task.sleep(nanoseconds:120_000_000)
            }
            activeRequests+=1
            defer {activeRequests-=1}
            guard !Task.isCancelled,stamp==generation,
                  let data=try? await client.cover(item),stamp==generation,!Task.isCancelled,
                  let src=CGImageSourceCreateWithData(data as CFData,nil),let decoded=bitmap(src) else {return nil}
            image=decoded
            do {
                try FileManager.default.createDirectory(at:root,withIntermediateDirectories:true)
                try data.write(to:url,options:.atomic)
                writes+=1
                if writes % 12 == 1 { prune() }
            } catch { /* Cache writes are optional; the downloaded preview can still be shown. */ }
        }
        if let image {memory.setObject(image,forKey:key as NSString,cost:image.bytesPerRow*image.height)}
        return image
    }
    private func entries()->[(URL,Int)] {
        let keys:Set<URLResourceKey>=[.fileSizeKey,.isRegularFileKey,.isSymbolicLinkKey]
        let urls=(try? FileManager.default.contentsOfDirectory(at:root,includingPropertiesForKeys:Array(keys))) ?? []
        return urls.compactMap { url in
            guard url.pathExtension=="image",CatalogClient.validDigest(url.deletingPathExtension().lastPathComponent),
                  let metadata=try? url.resourceValues(forKeys:keys),metadata.isRegularFile==true,metadata.isSymbolicLink != true else {return nil}
            return (url,metadata.fileSize ?? 0)
        }
    }
    func size() -> Int64 { Int64(entries().reduce(0){ $0+$1.1 }) }
    private func prune() {
        var total=0
        for (file,bytes) in entries().sorted(by:{$0.1<$1.1}) {
            total+=bytes
            if total>72_000_000 {try? FileManager.default.removeItem(at:file)}
        }
    }
    /// Closing the gallery is not a request to erase the on-disk cache.
    func discardMemory() {
        generation &+= 1
        memory.removeAllObjects()
    }
    func clear() throws {
        generation &+= 1
        memory.removeAllObjects()
        for (file,_) in entries() {try FileManager.default.removeItem(at:file)}
        try? FileManager.default.removeItem(at:root.appendingPathComponent("catalog-v2.json"))
    }
}
