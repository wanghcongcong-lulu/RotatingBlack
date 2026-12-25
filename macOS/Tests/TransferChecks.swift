import Foundation
import CryptoKit

// The real Catalog.swift is compiled with this executable, without AppKit or a live store.
func tr(_ zh:String, _ en:String) -> String { en }
struct Artwork {
    var title = ""
    var sourceID = ""
    var sourceVersion = 0
    var sha256 = ""
}
enum MediaLibrary {
    static let movies = Set(["mp4"])
    static let images = Set(["jpg"])
    static func importOne(_ url:URL, to:URL) async throws -> Artwork {
        let actual = try Data(contentsOf:url)
        guard actual == Fixture.body else { throw CatalogIssue.integrity }
        return Artwork()
    }
}
enum WebArchive {
    static func expand(_ file:URL, inside:URL) throws -> URL { throw CatalogIssue.archive }
}

final class Fixture: URLProtocol {
    static let body = Data("0123456789".utf8)
    static let sha = SHA256.hash(data:body).map {String(format:"%02x",$0)}.joined()
    static var mode = ""
    static var requests = [String]()
    static var hosts = [String]()
    static let lock = NSLock()
    static func setup(_ value:String) {
        lock.lock(); defer {lock.unlock()}
        mode=value; requests=[]; hosts=[]
    }
    static func seen() -> [String] {
        lock.lock(); defer {lock.unlock()}
        return requests
    }
    static func routes() -> [String] {
        lock.lock(); defer {lock.unlock()}
        return hosts
    }
    override class func canInit(with request:URLRequest) -> Bool { true }
    override class func canonicalRequest(for request:URLRequest) -> URLRequest { request }
    override func stopLoading() {}
    override func startLoading() {
        let url = request.url!
        let range=request.value(forHTTPHeaderField:"Range") ?? "full"
        Self.lock.lock()
        Self.requests.append(range)
        Self.hosts.append(url.host ?? "")
        let mode=Self.mode, n=Self.requests.count
        Self.lock.unlock()
        func respond(_ status:Int,_ headers:[String:String],_ data:Data,_ lost:Bool=false) {
            let http=HTTPURLResponse(url:url,statusCode:status,httpVersion:"HTTP/1.1",headerFields:headers)!
            client?.urlProtocol(self,didReceive:http,cacheStoragePolicy:.notAllowed)
            if !data.isEmpty {client?.urlProtocol(self,didLoad:data)}
            if lost {client?.urlProtocol(self,didFailWithError:URLError(.networkConnectionLost))}
            else {client?.urlProtocolDidFinishLoading(self)}
        }
        if mode=="mixed" {
            if url.host==URL(string:CatalogClient.pages)?.host {
                client?.urlProtocol(self,didFailWithError:URLError(.cannotConnectToHost));return
            }
            let first=URLComponents(url:url,resolvingAgainstBaseURL:false)?.queryItems?.first(where:{$0.name=="page"})?.value=="1"
            let text=first
                ? #"{"page":1,"total":2,"hasMore":true,"items":[{"id":"other","title":"Other","fileName":"x.wmv","type":"video","downloadUrl":"/api/download/other"}]}"#
                : #"{"page":2,"total":2,"hasMore":false,"items":[{"id":"demo","title":"Test","fileName":"x.jpg","type":"image","downloadUrl":"/api/download/demo"}]}"#
            respond(200,[:],Data(text.utf8));return
        }
        if mode=="partial" {
            respond(200,[:],Data(#"{"items":[],"total":2,"hasMore":false}"#.utf8));return
        }
        if mode=="catalog" {
            let query=URLComponents(url:url,resolvingAgainstBaseURL:false)?.queryItems
            precondition(query?.first(where:{$0.name=="limit"})?.value=="200")
            respond(200,[:],Data(#"{"items":[],"hasMore":false}"#.utf8)); return
        }
        if mode=="rate" { respond(429,[:],Data());return }
        if mode=="cancel" {return}
        if mode=="lost" {client?.urlProtocol(self,didFailWithError:URLError(.timedOut));return}
        if mode=="full" {respond(200,["Content-Length":"10"],Self.body);return}
        if n==1 {
            respond(200,["Content-Length":"10","Accept-Ranges":"bytes"],Data(Self.body.prefix(4)),true)
        } else if mode=="ignore" {
            respond(200,["Content-Length":"10"],Self.body)
        } else if mode=="bad" {
            respond(206,["Content-Range":"bytes 3-9/10","Content-Length":"7"],Data(Self.body.suffix(7)))
        } else if mode=="twice" && n==2 {
            respond(206,["Content-Range":"bytes 4-9/10","Content-Length":"6"],Data("45".utf8),true)
        } else if mode=="twice" {
            respond(206,["Content-Range":"bytes 6-9/10","Content-Length":"4"],Data("6789".utf8))
        } else {
            let bytes=Data((mode=="corrupt" ? "xxxxxx" : "456789").utf8)
            respond(206,["Content-Range":"bytes 4-9/10","Content-Length":"6","X-Content-SHA256":Self.sha],bytes)
        }
    }
}

@main struct Check {
    static func main() async throws {
        precondition(TransferPolicy.refresh(elapsed:16,received:400_000,total:9_821_795))
        precondition(!TransferPolicy.refresh(elapsed:5,received:80_000,total:9_821_795))
        precondition(!TransferPolicy.refresh(elapsed:16,received:2_000_000,total:9_821_795))
        precondition(!TransferPolicy.refresh(elapsed:16,received:400_000,total:500_000))
        let root=FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at:root,withIntermediateDirectories:true)
        defer {try? FileManager.default.removeItem(at:root)}
        let item=CatalogItem(["id":"demo","title":"Test","fileSize":10,"fileName":"demo.jpg",
            "type":"image","downloadUrl":"/api/download/demo","sha256":Fixture.sha])!
        let client=CatalogClient(protocols:[Fixture.self])
        for mode in ["full","resume","ignore","twice","bad","corrupt","rate","lost"] {
            Fixture.setup(mode)
            var passed=false
            do {
                let saved=try await client.install(item,to:root.appendingPathComponent("Media")) {_,_ in}
                passed = saved.sha256 == Fixture.sha
            } catch {
                if ["full","resume","ignore","twice"].contains(mode) {throw error}
            }
            precondition(passed == ["full","resume","ignore","twice"].contains(mode),mode)
            let want: [String]
            switch mode {
            case "rate","full": want=["full"]
            case "twice": want=["full","bytes=4-","bytes=6-"]
            case "lost": want=["full","full","full"]
            default: want=["full","bytes=4-"]
            }
            precondition(Fixture.seen()==want,"Unexpected requests in "+mode+": "+Fixture.seen().description)
            if mode=="resume" {
                precondition(Fixture.routes()==[URL(string:CatalogClient.pages)!.host!,URL(string:CatalogClient.origin)!.host!])
            }
            let leftovers=try FileManager.default.contentsOfDirectory(atPath:root.appendingPathComponent("Transfers").path)
            precondition(leftovers.isEmpty)
            print("PASS",mode,Fixture.seen())
        }
        Fixture.setup("catalog")
        _ = try await client.catalog()
        precondition(Fixture.seen()==["full"])
        print("PASS catalog page size")
        let cache=root.appendingPathComponent("catalog.json")
        Fixture.setup("mixed")
        let mixed=try await client.catalog(cacheURL:cache)
        precondition(mixed.count==1 && mixed.first?.id=="demo")
        precondition(Fixture.routes()==[CatalogClient.pages,CatalogClient.origin,CatalogClient.origin].map {URL(string:$0)!.host!})
        let restarted=CatalogClient(protocols:[Fixture.self])
        precondition(restarted.cached(at:cache)==mixed)
        for mode in ["partial","lost"] {
            Fixture.setup(mode)
            do {
                _=try await restarted.catalog(cacheURL:cache)
                preconditionFailure("An incomplete or offline response must not be accepted")
            } catch {
                precondition(Fixture.routes().first==URL(string:CatalogClient.origin)?.host)
                precondition(restarted.cached(at:cache)==mixed)
            }
        }
        Fixture.setup("catalog")
        let empty=try await restarted.catalog(cacheURL:cache)
        precondition(empty.isEmpty && restarted.cached(at:cache)==nil)
        print("PASS fallback, mixed formats, cache restoration, truncation, offline and authoritative removal")
        Fixture.setup("cancel")
        let pending=Task {
            try await client.install(item,to:root.appendingPathComponent("Media")) {_,_ in}
        }
        for _ in 0..<100 {
            if !Fixture.seen().isEmpty {break}
            try await Task.sleep(nanoseconds:20_000_000)
        }
        pending.cancel()
        do {
            _ = try await pending.value
            preconditionFailure("A cancelled job must not install")
        } catch is CancellationError {
            precondition(Fixture.seen()==["full"])
            print("PASS cancellation does not reconnect")
        }
    }
}
