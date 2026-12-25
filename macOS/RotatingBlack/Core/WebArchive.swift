import Foundation
import Compression
import zlib

/// Reader for the original web-scene transport. Only ordinary, bounded site
/// assets are materialized into a freshly allocated directory. There is no
/// shell helper, script execution, or support for links, devices or ZIP64.
enum WebArchive {
    static let maxBytes=200_000_000
    static let memberLimit=64_000_000

    private static func extractMember(_ bytes:Data,method:Int,length:Int) throws -> Data {
        if method==0 {
            guard bytes.count==length else { throw CatalogIssue.archive }
            return bytes
        }
        guard method==8,!bytes.isEmpty else { throw CatalogIssue.archive }
        // One extra byte lets us detect truncation instead of silently accepting
        // a stream larger than the central directory's declared length.
        var out=Data(count:length+1)
        let size=out.withUnsafeMutableBytes { target in
            bytes.withUnsafeBytes { source in
                compression_decode_buffer(target.bindMemory(to:UInt8.self).baseAddress!,length+1,source.bindMemory(to:UInt8.self).baseAddress!,bytes.count,nil,COMPRESSION_ZLIB)
            }
        }
        guard size==length else { throw CatalogIssue.archive }
        out.removeLast()
        return out
    }

    static func expand(_ archive:URL,inside parent:URL) throws -> URL {
        let d=try Data(contentsOf:archive,options:.mappedIfSafe)
        guard d.count>=22,d.count<=maxBytes else {throw CatalogIssue.archive}
        func u16(_ i:Int)->Int {Int(d[i]) | (Int(d[i+1])<<8)}
        func u32(_ i:Int)->Int {u16(i) | (u16(i+2)<<16)}
        let from=d.count-22
        guard let end=stride(from:from,through:max(from-65535,0),by:-1).first(where:{u32($0)==0x06054b50 && $0+22+u16($0+20)==d.count}),
              u16(end+4)==0,u16(end+6)==0,u16(end+8)==u16(end+10) else {throw CatalogIssue.archive}
        let count=u16(end+10),size=u32(end+12),offset=u32(end+16)
        guard (1...1200).contains(count),size>0,offset+size==end else {throw CatalogIssue.archive}
        let fm=FileManager.default
        let folder=parent.appendingPathComponent("web-"+UUID().uuidString,isDirectory:true)
        try fm.createDirectory(at:folder,withIntermediateDirectories:false)
        var committed=false
        defer { if !committed {try? fm.removeItem(at:folder)} }
        var total=0,cursor=offset
        var seen=Set<String>()
        var landings:[URL]=[]
        for _ in 0..<count {
            try Task.checkCancellation()
            guard cursor+46<=end,u32(cursor)==0x02014b50 else {throw CatalogIssue.archive}
            let flags=u16(cursor+8),method=u16(cursor+10),crc=u32(cursor+16)
            let packed=u32(cursor+20),plain=u32(cursor+24)
            let nameSize=u16(cursor+28),extra=u16(cursor+30),comment=u16(cursor+32)
            let attr=u32(cursor+38),head=u32(cursor+42)
            let next=cursor+46+nameSize+extra+comment
            let fileType=(attr >> 16) & 0xf000
            guard flags & 1 == 0,[0,8].contains(method),[0,0x4000,0x8000].contains(fileType),
                  head+30<=offset, next<=end, (1...1024).contains(nameSize),
                  u32(head)==0x04034b50, u16(head+8)==method, u16(head+6)==flags,
                  u16(head+26)==nameSize else {throw CatalogIssue.archive}
            let start=head+30+nameSize+u16(head+28)
            guard start+packed<=offset,plain<=memberLimit,total+plain<=maxBytes,
                  let name=String(data:d.subdata(in:cursor+46..<cursor+46+nameSize),encoding:.utf8),
                  d[(head+30)..<(head+30+nameSize)]==d[(cursor+46)..<(cursor+46+nameSize)],
                  !name.hasPrefix("/"),!name.contains("\\"),!name.contains(":"),
                  !name.unicodeScalars.contains(where:{CharacterSet.controlCharacters.contains($0)}) else {throw CatalogIssue.archive}
            cursor=next;total+=plain
            let isFolder=name.hasSuffix("/")
            let stem=isFolder ? String(name.dropLast()) : name
            let parts=stem.split(separator:"/",omittingEmptySubsequences:false)
            guard (1...22).contains(parts.count),parts.allSatisfy({ !$0.isEmpty && $0 != "." && $0 != ".." && $0.utf8.count<=245 }),
                  seen.insert(stem.precomposedStringWithCanonicalMapping.lowercased()).inserted else { throw CatalogIssue.archive }
            if isFolder || parts.contains(where:{ $0.hasPrefix(".") || $0=="__MACOSX" }) {continue}
            let target=folder.appendingPathComponent(stem)
            guard MediaLibrary.webAssets.contains(target.pathExtension.lowercased()) else {continue}
            let payload=try extractMember(d.subdata(in:start..<start+packed),method:method,length:plain)
            let checksum=payload.withUnsafeBytes { bytes in
                crc32(0,bytes.bindMemory(to:UInt8.self).baseAddress,uInt(plain))
            }
            guard Int(checksum)==crc else { throw CatalogIssue.integrity }
            try fm.createDirectory(at:target.deletingLastPathComponent(),withIntermediateDirectories:true)
            try payload.write(to:target,options:.withoutOverwriting)
            if target.lastPathComponent=="index.html" && !payload.isEmpty {landings.append(target)}
        }
        guard cursor==end,let entry=landings.min(by:{$0.pathComponents.count<$1.pathComponents.count}) else {throw CatalogIssue.archive}
        committed=true
        return entry.deletingLastPathComponent()
    }
}
