import Foundation
import CryptoKit

enum CatalogIssue:LocalizedError {
    case invalid, unavailable(Int), oversized, integrity, incomplete, archive, unverified, empty
    var errorDescription:String? {
        switch self {
        case .invalid: return tr("目录格式有误，请稍后刷新。","Invalid catalog. Refresh and try again.")
        case .unavailable(let n): return tr("服务暂时不可用（\(n)）。","Service unavailable (\(n)).")
        case .oversized: return tr("文件过大，无法加入资料库。","This file is too large for the library.")
        case .integrity: return tr("文件校验未通过，未加入资料库。","File verification failed. Nothing was added.")
        case .incomplete: return tr("传输不完整，请重试。","Incomplete transfer. Please retry.")
        case .archive: return tr("无法展开网页包，或缺少 index.html。","Invalid web package or missing index.html.")
        case .unverified: return tr("来源未提供网页包校验码，已取消安装。","The source did not provide a checksum for this web package.")
        case .empty: return tr("目录中暂时没有可用的作品。","No compatible artwork is in the catalog yet.")
        }
    }
}

enum CloudKind:String,CaseIterable {
    case web,image,video
}

struct CatalogItem:Identifiable,Equatable {
    let id,title,author,category,summary,resolution,ext:String
    let kind:CloudKind
    let tags:[String]
    let bytes:Int64
    let downloads:Int
    let sha256:String?
    let created,updated:String
    let version:Int
    let hasCover:Bool
    var animated:Bool {kind != .image || ext=="gif"}
    var fileLimit:Int64 {kind == .web ? 200_000_000 : 4_000_000_000}
    var typeName:String {
        switch kind {case .image: return ext=="gif" ? "GIF" : tr("图片","Image");case .web:return tr("网页","Web");case .video:return tr("视频","Video")}
    }

    var supported:Bool {
        switch kind {
        case .video:return MediaLibrary.movies.contains(ext)
        case .web:return ["zip","html","htm"].contains(ext)
        case .image:return MediaLibrary.images.contains(ext)
        }
    }
    init?(_ fields:[String:Any],includingUnsupported:Bool=false) {
        guard let raw=fields["id"] as? String,
              raw.range(of:"^[A-Za-z0-9][A-Za-z0-9_.-]{0,127}$",options:.regularExpression) != nil,
              let name=fields["title"] as? String,!name.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty,
              let type=CloudKind(rawValue:fields["type"] as? String ?? ""),
              let route=fields["downloadUrl"] as? String else {return nil}
        let expected="/api/download/"+raw
        guard route==expected || route==CatalogClient.origin+expected else {return nil}
        let supplied=(fields["sha256"] as? String ?? "").lowercased()
        guard supplied.isEmpty || CatalogClient.validDigest(supplied) else {return nil}
        let file=(fields["fileName"] as? String ?? "") as NSString
        let suffix=file.pathExtension.lowercased()
        guard !suffix.isEmpty else {return nil}
        id=raw;title=String(name.prefix(96));kind=type;ext=suffix
        sha256=supplied.isEmpty ? nil : supplied
        author=String((fields["author"] as? String ?? "").prefix(70))
        summary=String((fields["description"] as? String ?? "").prefix(600))
        category=String((fields["category"] as? String ?? "abstract").prefix(48))
        tags=Array((fields["tags"] as? [String] ?? []).prefix(14)).map {String($0.prefix(42))}
        resolution=String((fields["resolution"] as? String ?? "").prefix(40))
        bytes=max(0,(fields["fileSize"] as? NSNumber)?.int64Value ?? 0)
        downloads=max(0,(fields["downloads"] as? NSNumber)?.intValue ?? 0)
        created=String((fields["createdAt"] as? String ?? "").prefix(48))
        updated=String((fields["updatedAt"] as? String ?? created).prefix(48))
        version=max(1,fields["version"] as? Int ?? 1)
        let cover=fields["thumbnailUrl"] as? String ?? ""
        hasCover=cover=="/api/thumb/"+raw || cover==CatalogClient.origin+"/api/thumb/"+raw
        if !includingUnsupported && !supported {return nil}
    }
}

struct CatalogClient {
    static let origin="https://rotating-black-store.macdock-cc.workers.dev"
    static func validDigest(_ text:String)->Bool {
        text.utf8.count==64 && text.utf8.allSatisfy { (48...57).contains($0) || (97...102).contains($0) }
    }
    let protocols:[AnyClass]?
    init(protocols:[AnyClass]?=nil) { self.protocols=protocols }

    // Count every distinct, well-formed entry before filtering out formats this Mac cannot play.
    // A malformed or truncated response must never replace an existing offline catalog.
    private struct PageReader {
        var seen=Set<String>()
        var playable=[CatalogItem]()
        var total:Int?
        mutating func append(_ bytes:Data,page:Int) throws -> Bool {
            guard let object=try JSONSerialization.jsonObject(with:bytes) as? [String:Any],
                  let items=object["items"] as? [[String:Any]],items.count<=200 else {throw CatalogIssue.invalid}
            if let actual=object["page"] as? Int,actual != page {throw CatalogIssue.invalid}
            if let count=object["total"] as? Int {
                guard count>=0,count<=6000,total==nil || total==count else {throw CatalogIssue.invalid}
                total=count
            }
            for fields in items {
                guard let item=CatalogItem(fields,includingUnsupported:true),seen.insert(item.id).inserted else {throw CatalogIssue.invalid}
                if item.supported {playable.append(item)}
            }
            let more=object["hasMore"] as? Bool ?? (page < (object["totalPages"] as? Int ?? 1))
            if more && items.isEmpty {throw CatalogIssue.invalid}
            if let expected=total,more ? seen.count>=expected : seen.count != expected {throw CatalogIssue.invalid}
            return more
        }
    }
    static let pages="https://rotating-black.pages.dev"
    private final class Route: @unchecked Sendable {
        private let lock=NSLock()
        private var first=CatalogClient.pages
        func read()->String { lock.lock();defer {lock.unlock()};return first }
        func update(_ base:String) {
            guard base==CatalogClient.pages || base==CatalogClient.origin else {return}
            lock.lock();first=base;lock.unlock()
        }
    }
    private let route=Route()
    static func other(_ base:String)->String {base==pages ? origin : pages}
    static func transient(_ error:Error)->Bool {
        if let e=error as? URLError {
            return [.timedOut,.cannotFindHost,.dnsLookupFailed,.networkConnectionLost,.cannotConnectToHost,
                    .secureConnectionFailed,.notConnectedToInternet,.badServerResponse].contains(e.code)
        }
        if let issue=error as? CatalogIssue {
            switch issue {
            case .incomplete:return true
            case .unavailable(let n):return n==408 || (500...599).contains(n)
            default:return false
            }
        }
        return false
    }

    struct Snapshot:Codable,Sendable {
        let source:String
        let saved:Date
        let pages:[Data]
        func items() throws -> [CatalogItem] {
            guard (source==CatalogClient.pages || source==CatalogClient.origin),
                  (1...30).contains(pages.count) else {throw CatalogIssue.invalid}
            var reader=PageReader()
            for (n,bytes) in pages.enumerated() {
                let more=try reader.append(bytes,page:n+1)
                guard more == (n+1<pages.count) else {throw CatalogIssue.invalid}
            }
            return reader.playable
        }
    }
    func cached(at url:URL) -> [CatalogItem]? {
        guard let info=try? url.resourceValues(forKeys:[.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey]),
              info.isRegularFile==true,info.isSymbolicLink != true,(info.fileSize ?? 0)<=4_500_000,
              let bytes=try? Data(contentsOf:url),let cache=try? JSONDecoder().decode(Snapshot.self,from:bytes),
              (-300...604800).contains(Date().timeIntervalSince(cache.saved)),
              let items=try? cache.items(),!items.isEmpty else {return nil}
        route.update(cache.source)
        return items
    }
    private func load(_ base:String) async throws -> Snapshot {
        var reader=PageReader(), blocks=[Data]()
        for page in 1...30 {
            try Task.checkCancellation()
            let path="/api/wallpapers?limit=200&sort=popular&page=\(page)"
            let result=try await Transfer(protocols:protocols).fetch(path:path,base:base,maxBytes:3_000_000)
            let more=try reader.append(result.data,page:page)
            blocks.append(result.data)
            if !more {return Snapshot(source:base,saved:Date(),pages:blocks)}
        }
        throw CatalogIssue.invalid
    }
    func catalog(cacheURL:URL?=nil) async throws -> [CatalogItem] {
        let first=route.read()
        let snapshot=try await withThrowingTaskGroup(of:Snapshot.self) { group in
            group.addTask {try await self.load(first)}
            group.addTask {
                try await Task.sleep(nanoseconds:320_000_000)
                return try await self.load(Self.other(first))
            }
            defer {group.cancelAll()}
            var failure:Error=CatalogIssue.invalid
            while !group.isEmpty {
                try Task.checkCancellation()
                do {if let result=try await group.next() {return result}}
                catch {failure=error}
            }
            throw failure
        }
        try Task.checkCancellation()
        let items=try snapshot.items()
        route.update(snapshot.source)
        if let url=cacheURL {
            do {
                let raw=try JSONEncoder().encode(snapshot)
                if items.isEmpty || raw.count>4_500_000 {try? FileManager.default.removeItem(at:url)}
                else {
                    try FileManager.default.createDirectory(at:url.deletingLastPathComponent(),withIntermediateDirectories:true)
                    try raw.write(to:url,options:.atomic)
                }
            } catch {try? FileManager.default.removeItem(at:url)}
        }
        return items
    }
    func cover(_ item:CatalogItem) async throws -> Data {
        guard item.hasCover else {throw CatalogIssue.empty}
        let base=route.read(),path="/api/thumb/"+item.id
        do {return try await Transfer(protocols:protocols).fetch(path:path,base:base,maxBytes:3_000_000).data}
        catch {
            try Task.checkCancellation()
            guard Self.transient(error) else {throw error}
            return try await Transfer(protocols:protocols).fetch(path:path,base:Self.other(base),maxBytes:3_000_000).data
        }
    }

    func install(_ item:CatalogItem,to library:URL,progress:@escaping (Int64,Int64)->Void) async throws -> Artwork {
        guard item.supported else {throw CatalogIssue.invalid}
        guard item.bytes<=item.fileLimit else {throw CatalogIssue.oversized}
        let temp=library.deletingLastPathComponent().appendingPathComponent("Transfers",isDirectory:true).appendingPathComponent(UUID().uuidString,isDirectory:true)
        let fm=FileManager.default
        try fm.createDirectory(at:temp,withIntermediateDirectories:true)
        defer {try? fm.removeItem(at:temp)}
        let file=temp.appendingPathComponent("content."+item.ext)
        let result=try await Transfer.download(item,to:file,protocols:protocols,base:route.read(),progress:progress)
        try Task.checkCancellation()
        if item.bytes>0 && result.length != item.bytes {throw CatalogIssue.incomplete}
        if let expected=item.sha256,expected != result.digest {throw CatalogIssue.integrity}
        if item.kind == .web && item.sha256==nil && !result.headerChecked {throw CatalogIssue.unverified}
        let source=item.ext=="zip" ? try WebArchive.expand(file,inside:temp) : file
        try Task.checkCancellation()
        var installed=try await MediaLibrary.importOne(source,to:library)
        installed.title=item.title
        installed.sourceID=item.id
        installed.sourceVersion=item.version
        installed.sha256=result.digest
        return installed
    }
}

enum TransferPolicy {
    static func refresh(elapsed:TimeInterval,received:Int64,total:Int64) -> Bool {
        elapsed >= 15 && received > 0 && total-received >= 2*1024*1024 &&
            Double(received)/elapsed < 64*1024
    }
}

/// Each request has a serial delegate. Only the file and its incremental digest
/// survive a retry, and only inside this one installation's private staging area.
private final class Transfer:NSObject,URLSessionDataDelegate,@unchecked Sendable {
    struct Receipt {
        let data:Data
        let digest:String
        let length:Int64
        let headerChecked:Bool
    }
    private let protocols:[AnyClass]?
    private let lock=NSLock()
    private var current:URLSessionDataTask?
    private var cancelled=false
    private var session:URLSession?
    private var continuation:CheckedContinuation<Receipt,Error>?
    private var file:FileHandle?
    private var payload=Data()
    private var received:Int64=0
    private var expected:Int64 = -1
    private var maxBytes:Int64=0
    private var hasher=SHA256()
    private var advertised:String?
    private var problem:Error?
    private var lastUpdate:TimeInterval=0
    private var report:((Int64,Int64)->Void)?
    private var catalogBytes:Int64=0
    private var catalogHash:String?
    private var slowCheckStart:TimeInterval?
    private var allowSlowRetry=false
    private struct SlowConnection:Error {}
    init(protocols:[AnyClass]?) {self.protocols=protocols}

    static func download(_ item:CatalogItem,to destination:URL,protocols:[AnyClass]?,base:String,
                         progress:@escaping (Int64,Int64)->Void) async throws -> Receipt {
        try Task.checkCancellation()
        try Data().write(to:destination,options:.withoutOverwriting)
        let resumable = item.sha256 != nil && item.bytes > 0
        var offset:Int64=0
        var prefix=SHA256()
        var retries=0
        while true {
            try Task.checkCancellation()
            let request=Transfer(protocols:protocols)
            request.catalogBytes=item.bytes
            request.catalogHash=item.sha256
            request.received=offset
            request.hasher=prefix
            request.allowSlowRetry=resumable && retries==0
            do {
                return try await request.fetch(path:"/api/download/"+item.id,base:retries==1 ? CatalogClient.other(base) : base,
                    maxBytes:item.bytes>0 ? item.bytes : item.fileLimit,
                    destination:destination,progress:progress)
            } catch {
                try Task.checkCancellation()
                // No retries on cancellation, a bad range, permanent HTTP rejection, disk
                // failure or a hash mismatch. Never stitch an unversioned file.
                guard resumable, retries<2, request.received<item.bytes else {throw error}
                guard CatalogClient.transient(error) || error is SlowConnection else {throw error}
                offset=request.received
                prefix=request.hasher
                retries+=1
                if !(error is SlowConnection) {
                    try await Task.sleep(nanoseconds:UInt64(retries)*300_000_000)
                }
            }
        }
    }

    func fetch(path:String,base:String,maxBytes:Int64,destination:URL?=nil,progress:((Int64,Int64)->Void)?=nil) async throws -> Receipt {
        try Task.checkCancellation()
        guard (base==CatalogClient.pages || base==CatalogClient.origin),path.hasPrefix("/api/"),
              let url=URL(string:base+path),url.scheme=="https",url.host==URL(string:base)?.host else {throw CatalogIssue.invalid}
        self.maxBytes=maxBytes;report=progress
        if let destination {
            let handle=try FileHandle(forWritingTo:destination)
            guard try handle.seekToEnd()==UInt64(received) else {
                try handle.close()
                throw CatalogIssue.integrity
            }
            file=handle
        }
        let config=URLSessionConfiguration.ephemeral
        config.urlCache=nil
        config.urlCredentialStorage=nil
        config.httpShouldSetCookies=false
        config.httpCookieStorage=nil
        config.requestCachePolicy = .reloadIgnoringLocalCacheData
        config.timeoutIntervalForRequest=destination==nil ? 8 : 15
        config.timeoutIntervalForResource=destination==nil ? 15 : 1800
        if let protocols {config.protocolClasses=protocols}
        var request=URLRequest(url:url)
        request.setValue("identity",forHTTPHeaderField:"Accept-Encoding")
        if received>0 {request.setValue("bytes=\(received)-",forHTTPHeaderField:"Range")}
        return try await withTaskCancellationHandler(operation:{
            try await withCheckedThrowingContinuation { cc in
                self.continuation=cc
                let session=URLSession(configuration:config,delegate:self,delegateQueue:nil)
                self.session=session
                let task=session.dataTask(with:request)
                lock.lock();current=task;let stop=cancelled;lock.unlock()
                task.resume();if stop {task.cancel()}
            }
        },onCancel:{[weak self] in self?.cancel()})
    }

    private func cancel() {
        lock.lock();cancelled=true;let active=current;lock.unlock()
        active?.cancel()
    }

    func urlSession(_ session:URLSession,task:URLSessionTask,willPerformHTTPRedirection response:HTTPURLResponse,newRequest request:URLRequest,completionHandler:@escaping (URLRequest?)->Void) {
        completionHandler(nil)
    }
    func urlSession(_ session:URLSession,dataTask:URLSessionDataTask,didReceive response:URLResponse,completionHandler:@escaping (URLSession.ResponseDisposition)->Void) {
        guard let http=response as? HTTPURLResponse,http.statusCode==200 || (http.statusCode==206 && received>0) else {
            problem=CatalogIssue.unavailable((response as? HTTPURLResponse)?.statusCode ?? 0)
            completionHandler(.cancel);return
        }
        let wireLength=response.expectedContentLength
        if http.statusCode==206 {
            let range="bytes \(received)-\(catalogBytes-1)/\(catalogBytes)"
            guard http.value(forHTTPHeaderField:"Content-Range")==range,
                  wireLength<0 || wireLength==catalogBytes-received else {
                problem=CatalogIssue.integrity;completionHandler(.cancel);return
            }
        } else if received>0 {
            // A server can ignore Range and send the whole file. Replace the
            // prefix in that case, never append a second copy to it.
            do {
                guard let file else {throw CatalogIssue.integrity}
                try file.truncate(atOffset:0)
                try file.seek(toOffset:0)
                received=0;hasher=SHA256()
                report?(0,catalogBytes)
            } catch {problem=error;completionHandler(.cancel);return}
        }
        expected=catalogBytes>0 ? catalogBytes : wireLength
        guard wireLength<=maxBytes-received,expected<=maxBytes else {problem=CatalogIssue.oversized;completionHandler(.cancel);return}
        if let digest=http.value(forHTTPHeaderField:"X-Content-SHA256")?.lowercased(),!digest.isEmpty {
            guard CatalogClient.validDigest(digest),catalogHash==nil || digest==catalogHash else {problem=CatalogIssue.integrity;completionHandler(.cancel);return}
            advertised=digest
        }
        if allowSlowRetry && http.value(forHTTPHeaderField:"Accept-Ranges")?.lowercased()=="bytes" {
            slowCheckStart=ProcessInfo.processInfo.systemUptime
        }
        completionHandler(.allow)
    }
    func urlSession(_ session:URLSession,dataTask:URLSessionDataTask,didReceive data:Data) {
        guard problem==nil else {return}
        guard Int64(data.count)<=maxBytes-received else {problem=CatalogIssue.oversized;dataTask.cancel();return}
        do { if let file {try file.write(contentsOf:data)} else {payload.append(data)} }
        catch {problem=error;dataTask.cancel();return}
        received+=Int64(data.count)
        hasher.update(data:data)
        let now=ProcessInfo.processInfo.systemUptime
        if now-lastUpdate>=0.15 || received==expected {
            lastUpdate=now
            report?(received,expected)
        }
        // A single connection refresh is reserved for sustained slow transfers
        // with a substantial tail. No speculative duplicate media requests.
        if let start=slowCheckStart,
           TransferPolicy.refresh(elapsed:now-start,received:received,total:expected) {
            problem=SlowConnection()
            dataTask.cancel()
        }
    }
    func urlSession(_ session:URLSession,task:URLSessionTask,didCompleteWithError error:Error?) {
        defer {
            session.finishTasksAndInvalidate()
            self.session=nil;self.continuation=nil;self.report=nil
            lock.lock();current=nil;lock.unlock()
        }
        do {
            try file?.close()
            if let problem {throw problem}
            if let error {throw error}
            guard received>0,expected<0 || expected==received else {throw CatalogIssue.incomplete}
            let digest=hasher.finalize().map {String(format:"%02x",$0)}.joined()
            if let advertised,advertised != digest {throw CatalogIssue.integrity}
            continuation?.resume(returning:Receipt(data:payload,digest:digest,length:received,headerChecked:advertised != nil))
        } catch {continuation?.resume(throwing:error)}
    }
}
