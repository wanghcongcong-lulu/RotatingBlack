import AppKit
import Foundation
import SwiftUI
import CryptoKit

private struct MacFeed: Decodable { let available: Bool }
private struct MacRelease: Decodable, Sendable {
    let version: String
    let platform: String
    let build: Int
    let size: Int64
    let sha256: String
    let signature: String
    var identity: String { "\(version)+\(build)" }

    private static func bytes(_ hex: String) throws -> Data {
        guard hex.count == 128, hex.utf8.count == 128 else { throw URLError(.badServerResponse) }
        var result = Data()
        var i = hex.startIndex
        while i < hex.endIndex {
            let j = hex.index(i, offsetBy: 2)
            guard let byte = UInt8(hex[i..<j], radix: 16) else { throw URLError(.badServerResponse) }
            result.append(byte)
            i = j
        }
        return result
    }
    func verify() throws {
        guard platform == "macos", build > 0, size > 0, size <= 128 * 1024 * 1024,
              version.range(of: #"^[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}$"#, options: .regularExpression) != nil,
              sha256.count == 64, sha256.range(of: #"^[a-f0-9]{64}$"#, options: .regularExpression) != nil
        else { throw URLError(.badServerResponse) }
        let xy = try Self.bytes("8640e8a1c696d0c0bd8de768f4446a9a7021c49b5c7529d8a8adfa783d185d7b2a7dca06d23a630208140e9698319b087d595974687d61c229a1d136b235a15b")
        let key = try P256.Signing.PublicKey(x963Representation: Data([0x04]) + xy)
        let sig = try P256.Signing.ECDSASignature(rawRepresentation: Self.bytes(signature))
        let text = "RotatingBlack-Update-v1\nmacos\n\(identity)\n\(size)\n\(sha256)\n"
        guard key.isValidSignature(sig, for: Data(text.utf8)) else { throw URLError(.cannotDecodeContentData) }
    }
}

private final class UpdateTransfer: NSObject, URLSessionDownloadDelegate, @unchecked Sendable {
    let limit: Int64
    let report: @Sendable (Double) -> Void
    init(limit: Int64, report: @escaping @Sendable (Double) -> Void) {
        self.limit = limit
        self.report = report
    }
    func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(nil)
    }
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {}
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64,
                    totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        if totalBytesWritten > limit || (totalBytesExpectedToWrite >= 0 && totalBytesExpectedToWrite != limit) {
            downloadTask.cancel()
            return
        }
        report(Double(totalBytesWritten) / Double(limit))
    }
}

@MainActor
final class AppUpdates: ObservableObject {
    @Published var presented = false
    @Published private(set) var checking = false
    @Published private(set) var progress: Double?
    @Published private(set) var failure: String?
    @Published private(set) var verifying = false
    private var release: MacRelease?
    private var transfer: Task<Void, Never>?
    private var ticket = UUID()
    private let skipKey = "rotatingblack.updates.skipped"
    private let snoozeKey = "rotatingblack.updates.reminder"
    private static let site = "https://rotating-black.pages.dev"
    var title: String { release.map { "\($0.version) (\($0.build))" } ?? "" }

    func check(_ model: Controller, manual: Bool) async {
        guard !checking, !presented, !model.ending else { return }
        checking = true
        defer { checking = false }
        do {
            let url = URL(string: Self.site + "/macos-release.json")!
            let request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 12)
            let session = URLSession(configuration: .ephemeral)
            defer { session.invalidateAndCancel() }
            let (data, response) = try await session.data(for: request, delegate: UpdateTransfer(limit: 65536) { _ in })
            guard response.url == url, (response as? HTTPURLResponse)?.statusCode == 200, data.count < 65536 else {
                throw URLError(.badServerResponse)
            }
            let decoder = JSONDecoder()
            if try decoder.decode(MacFeed.self, from: data).available {
                let next = try decoder.decode(MacRelease.self, from: data)
                try next.verify()
                let current = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""
                guard let build = Int(Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? ""),
                      !current.isEmpty else { throw URLError(.cannotParseResponse) }
                let order = next.version.compare(current, options: .numeric)
                if order == .orderedDescending || (order == .orderedSame && next.build > build) {
                    let prefs = UserDefaults.standard
                    if !manual && (prefs.string(forKey: skipKey) == next.identity ||
                        prefs.double(forKey: snoozeKey + next.identity) > Date().timeIntervalSince1970) { return }
                    guard !Task.isCancelled, !model.ending, !model.guideOpen else { return }
                    release = next
                    failure = nil
                    presented = true
                    return
                }
            }
            if manual { model.inform(tr("已是最新版本","You're up to date.")) }
        } catch {
            if manual { model.inform(tr("未能检查更新，请稍后重试。","Could not check for updates. Try again later.")) }
        }
    }
    func dismiss(skip: Bool) {
        guard let next = release, transfer == nil else { return }
        let prefs = UserDefaults.standard
        if skip { prefs.set(next.identity, forKey: skipKey) }
        else { prefs.set(Date().timeIntervalSince1970 + 86400, forKey: snoozeKey + next.identity) }
        presented = false
    }
    func cancel() {
        ticket = UUID()
        transfer?.cancel()
        transfer = nil
        progress = nil
        verifying = false
    }
    func download() {
        guard let next = release, transfer == nil else { return }
        failure = nil
        progress = 0
        let id = UUID()
        ticket = id
        transfer = Task { [weak self] in
            guard let self else { return }
            defer {
                if self.ticket == id { self.transfer = nil; self.progress = nil; self.verifying = false }
            }
            do {
                let url = URL(string: Self.site + "/updates/macos/" + next.identity + ".bin")!
                var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 30)
                request.setValue("1", forHTTPHeaderField: "X-RotatingBlack-Update")
                let observer = UpdateTransfer(limit: next.size) { [weak self] value in
                    Task { @MainActor in
                        guard let self, self.ticket == id, self.transfer != nil else { return }
                        self.progress = max(self.progress ?? 0, value)
                    }
                }
                let session = URLSession(configuration: .ephemeral)
                defer { session.invalidateAndCancel() }
                let (temp, response) = try await session.download(for: request, delegate: observer)
                defer { try? FileManager.default.removeItem(at: temp) }
                try Task.checkCancellation()
                guard response.url == url, (response as? HTTPURLResponse)?.statusCode == 200 else {
                    throw URLError(.badServerResponse)
                }
                self.verifying = true
                let verified = try await Task.detached(priority: .utility) {
                    let attrs = try FileManager.default.attributesOfItem(atPath: temp.path)
                    guard (attrs[.size] as? NSNumber)?.int64Value == next.size else { return false }
                    let data = try Data(contentsOf: temp, options: .mappedIfSafe)
                    let digest = SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
                    return digest == next.sha256
                }.value
                try Task.checkCancellation()
                guard verified, self.ticket == id else { throw URLError(.cannotDecodeContentData) }
                let dmg = FileManager.default.temporaryDirectory.appendingPathComponent("RotatingBlack-\(next.identity)-\(id.uuidString).dmg")
                try FileManager.default.moveItem(at: temp, to: dmg)
                guard NSWorkspace.shared.open(dmg) else {
                    try? FileManager.default.removeItem(at: dmg)
                    throw URLError(.cannotOpenFile)
                }
                self.presented = false
            } catch {
                if self.ticket == id && !Task.isCancelled {
                    self.failure = tr("无法下载、校验或打开更新。当前应用未更改，请重试。","Couldn’t verify or open the update. Your app is unchanged. Try again.")
                }
            }
        }
    }
}

struct UpdatePresenter: View {
    @ObservedObject var model: Controller
    @ObservedObject var updates: AppUpdates
    var body: some View {
        Color.clear.allowsHitTesting(false)
            .task {
                guard !ProcessInfo.processInfo.arguments.contains("--k12-transient") else { return }
                try? await Task.sleep(nanoseconds: 4_000_000_000)
                while !Task.isCancelled {
                    if model.windowVisible && !model.guideOpen && !model.importing && model.alert == nil {
                        await updates.check(model, manual: false)
                    }
                    try? await Task.sleep(nanoseconds: 1_800_000_000_000)
                }
            }
            .sheet(isPresented: $updates.presented) {
                VStack(alignment: .leading, spacing: 18) {
                    Label(tr("发现新版本 ","Update available ") + updates.title, systemImage: "arrow.down.circle")
                        .font(.title2.bold())
                    Text(tr("应用内下载并校验后会打开安装镜像。请退出旧版，将新应用拖入「应用程序」完成更新。","After verification the installer opens. Quit this version and drag the new app into Applications."))
                        .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    if let value = updates.progress {
                        ProgressView(value: value)
                        HStack {
                            Text(updates.verifying ? tr("正在校验…","Verifying…") : value.formatted(.percent))
                            Spacer()
                            Button(tr("取消下载","Cancel Download")) { updates.cancel() }
                        }
                    } else {
                        if let message = updates.failure { Text(message).foregroundStyle(.red) }
                        HStack {
                            Button(tr("跳过此版本","Skip This Version")) { updates.dismiss(skip: true) }
                            Spacer()
                            Button(tr("明天提醒我","Tomorrow")) { updates.dismiss(skip: false) }
                            Button(tr("下载更新","Download Update")) { updates.download() }.buttonStyle(.borderedProminent)
                        }
                    }
                }.padding(26).frame(width: 478).interactiveDismissDisabled()
            }
    }
}

