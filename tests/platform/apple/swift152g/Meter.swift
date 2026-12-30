import Darwin

// All calls are confined to the main thread. No async tasks or escaping borrows.
#if MG_TEST
private var made: Int32 = 0, gone: Int32 = 0, retained: Int32 = 0, released: Int32 = 0
@c(mg_count) public func mg_count(_ key: Int32) -> Int32 {
    guard pthread_main_np() != 0 else { return -1 }
    switch key {
    case 0: return made
    case 1: return gone
    case 2: return retained
    case 3: return released
    default: return -1
    }
}
#endif

private enum Failure: Error { case cancelled }
private final class Link {
    weak var source: Meter?
}
private final class Meter {
    let link = Link()
    let text: String
    init(empty: Bool) {
        text = empty ? "" : "A\0é😀"
        link.source = self
        #if MG_TEST
        made += 1
        #endif
    }
    deinit {
        #if MG_TEST
        gone += 1
        #endif
    }
    func snapshot(_ fail: Bool) throws -> [UInt8] {
        var staged: [UInt8] = []
        for byte in text.utf8 {
            staged.append(byte)
            if fail { throw Failure.cancelled }
        }
        return staged
    }
}

@c(mg_open) public func mg_open(_ mode: Int32) -> UnsafeMutableRawPointer? {
    guard pthread_main_np() != 0, mode == 0 || mode == 2 || mode == 3 else { return nil }
    let value = Meter(empty: mode == 3)
    guard mode != 2, value.link.source === value else { return nil }
    #if MG_TEST
    retained += 1
    #endif
    return Unmanaged.passRetained(value).toOpaque()
}

@c(mg_close) public func mg_close(_ token: UnsafeMutableRawPointer?) {
    guard let token = token else { return }
    precondition(pthread_main_np() != 0)
    #if MG_TEST
    released += 1
    #endif
    Unmanaged<Meter>.fromOpaque(token).release()
}

@c(mg_write) public func mg_write(_ token: UnsafeMutableRawPointer?, _ output: UnsafeMutableRawPointer?,
                                  _ capacity: Int64, _ fault: Int32) -> Int32 {
    guard pthread_main_np() != 0, let token = token, capacity >= 0 else { return -1 }
    let value = Unmanaged<Meter>.fromOpaque(token).takeUnretainedValue()
    guard let count = Int32(exactly: value.text.utf8.count), capacity >= Int64(count) else { return -2 }
    if count == 0 { return 0 }
    guard let output = output else { return -1 }
    do {
        let bytes = try value.snapshot(fault != 0)
        bytes.withUnsafeBytes { src in output.copyMemory(from: src.baseAddress!, byteCount: src.count) }
        return count
    } catch {
        return -3
    }
}

@c(mg_take) public func mg_take(_ token: UnsafeMutableRawPointer?, _ reject: Int32) -> Int32 {
    guard pthread_main_np() != 0, token != nil, reject == 0 else { return -4 }
    mg_close(token)
    return 0
}
