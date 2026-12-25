import Foundation
import Combine

struct DownloadState:Identifiable {
    enum Phase:Equatable {case waiting,running,verifying,cancelled,failed(String)}
    var id:String {item.id}
    let item:CatalogItem
    var phase:Phase = .waiting
    var received:Int64=0
    var total:Int64=0
    var speed:Double=0
    var started:TimeInterval=0
    var running:Bool { phase == .running || phase == .waiting || phase == .verifying }
    var fraction:Double? { total>0 ? min(1,Double(received)/Double(total)) : nil }
}

@MainActor
final class Discovery:ObservableObject {
    @Published private(set) var catalog:[CatalogItem]=[]
    @Published private(set) var transfers:[DownloadState]=[]
    @Published private(set) var loading=false
    @Published private(set) var connected=false
    @Published private(set) var error:String?
    @Published private(set) var cacheBytes:Int64=0
    @Published var query=""
    @Published var category=""
    @Published var onlyMotion=false
    @Published var sort:Sort = .popular
    enum Sort:String,CaseIterable,Identifiable {
        case popular,latest,small,large
        var id:String {rawValue}
        var name:String {
            switch self {case .popular:return tr("最受欢迎","Popular");case .latest:return tr("最新发布","Newest");case .small:return tr("从小到大","Smallest");case .large:return tr("从大到小","Largest")}
        }
    }
    private let client:CatalogClient
    private let catalogCache:URL
    let shelf:PreviewShelf
    private var catalogWork:Task<Void,Never>?
    private var work=[String:Task<Void,Never>]()
    private var identities=[String:UUID]()
    private var fetchID=UUID()
    private weak var owner:Controller?
    private var noticeAt = -Double.infinity
    private var networkNotice: String {
        tr("壁纸正通过 Cloudflare 下载，部分网络可能较慢。可继续浏览，在「下载任务」查看进度。",
           "Cloudflare may be slow on some networks. Keep browsing and check Downloads for progress.")
    }
    private func clearNoticeIfIdle() {
        if active == 0, owner?.message == networkNotice { owner?.message = nil }
    }

    init(store:ProfileStore,client:CatalogClient=CatalogClient()) {
        self.client=client
        self.catalogCache=store.previewCache.appendingPathComponent("catalog-v2.json")
        self.shelf=PreviewShelf(root:store.previewCache,client:client)
    }
    var active:Int {transfers.filter(\.running).count}
    var categories:[String] {Array(Set(catalog.map(\.category))).filter{!$0.isEmpty}.sorted()}
    static func categoryName(_ s:String) -> String {
        switch s {
        case "abstract":return tr("流体抽象","Abstract")
        case "cyber":return tr("赛博朋克","Cyberpunk")
        case "space":return tr("星际宇宙","Space")
        case "nature":return tr("自然光影","Nature")
        case "minimal":return tr("极简美学","Minimal")
        case "anime":return tr("动漫","Anime")
        default:return s
        }
    }
    var filtered:[CatalogItem] {
        let text=query.trimmingCharacters(in:.whitespacesAndNewlines)
        let results=catalog.filter { item in
            if onlyMotion && !item.animated {return false}
            if !category.isEmpty && category != item.category {return false}
            if text.isEmpty {return true}
            let labels=[item.title,item.author,item.summary,Self.categoryName(item.category)]+item.tags
            return labels.joined(separator:" ").localizedCaseInsensitiveContains(text)
        }
        switch sort {
        case .popular:return results.sorted{$0.downloads>$1.downloads}
        case .latest:return results.sorted{$0.created>$1.created}
        case .small:return results.sorted{$0.bytes<$1.bytes}
        case .large:return results.sorted{$0.bytes>$1.bytes}
        }
    }
    func connect() {
        guard !loading else {return}
        connected=true;loading=true;error=nil
        let token=UUID();fetchID=token
        let service=client,cache=catalogCache
        if catalog.isEmpty,let saved=service.cached(at:cache) {catalog=saved}
        catalogWork=Task { [weak self] in
            do {
                let items=try await service.catalog(cacheURL:cache)
                guard let self, self.fetchID==token,!Task.isCancelled else {return}
                self.catalog=items
                if !self.categories.contains(self.category) {self.category=""}
                self.loading=false
                if items.isEmpty {self.error=CatalogIssue.empty.localizedDescription}
            } catch {
                guard let self,self.fetchID==token,!Task.isCancelled else {return}
                self.error=self.catalog.isEmpty ? error.localizedDescription :
                    tr("当前显示上次同步的离线目录，联网后可刷新。","Showing the last saved catalog. Refresh when back online.")
                self.loading=false
            }
        }
    }
    func disconnect() {
        fetchID=UUID()
        catalogWork?.cancel();catalogWork=nil
        connected=false;loading=false;error=nil;catalog=[]
        category="";query="";onlyMotion=false
        for id in transfers.filter(\.running).map(\.id) {cancel(id)}
    }
    var needsDrain:Bool {active>0 || !work.isEmpty}
    func cancelAndDrain() async {
        let pending=Array(work.values)
        disconnect()
        for task in pending {await task.value}
    }
    func updateStorage() async {cacheBytes=await shelf.size()}
    func clearCache() async throws {try await shelf.clear();await updateStorage()}
    func enqueue(_ item:CatalogItem,model:Controller) {
        guard connected,!model.store.locked,!model.ending else {return}
        if let prior=transfers.first(where:{$0.id==item.id}),prior.running {return}
        owner=model
        transfers.removeAll{$0.id==item.id}
        transfers.append(DownloadState(item:item,total:item.bytes))
        let now = ProcessInfo.processInfo.systemUptime
        if now - noticeAt >= 15 {
            noticeAt = now
            model.inform(networkNotice, duration: 5)
        }
        pump()
    }
    func cancel(_ id:String) {
        guard let index=transfers.firstIndex(where:{$0.id==id}),transfers[index].running else {return}
        transfers[index].phase = .cancelled
        work[id]?.cancel()
        clearNoticeIfIdle()
    }
    func dismiss(_ id:String) {transfers.removeAll{$0.id==id && !$0.running}}
    private func pump() {
        guard connected,let model=owner else {return}
        while work.count<2,let index=transfers.firstIndex(where:{$0.phase == .waiting && work[$0.id]==nil}) {
            let item=transfers[index].item,id=item.id,token=UUID()
            transfers[index].phase = .running
            transfers[index].started=ProcessInfo.processInfo.systemUptime
            identities[id]=token
            let service=client,folder=model.store.directory
            work[id]=Task { [weak self,weak model] in
                defer {
                    if let self,self.identities[id]==token {
                        self.work[id]=nil;self.identities[id]=nil
                        self.pump()
                    }
                }
                do {
                    let saved=try await service.install(item,to:folder) { [weak self] n,total in
                        Task { @MainActor in self?.progress(id,token,n,total) }
                    }
                    guard let self,let model,!Task.isCancelled,self.identities[id]==token else {
                        // Only the UUID just returned by our importer may be removed here.
                        if UUID(uuidString:saved.id) != nil {try? FileManager.default.removeItem(at:folder.appendingPathComponent(saved.id))}
                        return
                    }
                    try model.adopt(saved)
                    self.transfers.removeAll{$0.id==id}
                    model.inform(tr("「\(item.title)」已加入壁纸库","“\(item.title)” added to your library"))
                } catch {
                    guard let self,self.identities[id]==token,let i=self.transfers.firstIndex(where:{$0.id==id}),!Task.isCancelled else {return}
                    self.transfers[i].phase = .failed(error.localizedDescription)
                    self.clearNoticeIfIdle()
                }
            }
        }
    }
    private func progress(_ id:String,_ token:UUID,_ n:Int64,_ total:Int64) {
        guard identities[id]==token,let index=transfers.firstIndex(where:{$0.id==id}),transfers[index].phase == .running else {return}
        var state=transfers[index]
        state.received=n
        if total>0 {state.total=total}
        state.speed=Double(n)/max(0.1,ProcessInfo.processInfo.systemUptime-state.started)
        if state.total>0 && n>=state.total {state.phase = .verifying}
        transfers[index]=state
    }
}
