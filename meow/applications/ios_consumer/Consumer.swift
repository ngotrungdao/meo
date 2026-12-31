import UIKit

enum CheckError: Error { case runtime, invalid }

func report(_ name: String) throws -> String {
    var context: OpaquePointer?
    guard meo_p6_shared_context_create(&context) == MEO_OK else { throw CheckError.runtime }
    defer {
        let destroyed = meo_p6_shared_context_destroy(context)
        precondition(destroyed == MEO_OK)
    }
    var output = meo_buffer()
    defer {
        if output.data != nil {
            let released = meo_p6_shared_buffer_release(&output)
            precondition(released == MEO_OK)
        }
    }
    let status = Array(name.utf8).withUnsafeBufferPointer {
        meo_p6_shared_report(context, $0.baseAddress, $0.count, &output)
    }
    if status == MEO_EXCEPTION {
        var detail = meo_error()
        guard output.data == nil, output.length == 0,
              meo_p6_shared_last_error(context, &detail) == MEO_OK,
              let kind = detail.name, String(cString: kind).contains("InvalidRecord"),
              let path = detail.path, String(cString: path).hasSuffix("api.meo"),
              detail.line > 0 else { throw CheckError.runtime }
        throw CheckError.invalid
    }
    guard status == MEO_OK, let data = output.data, output.length <= 512,
          let text = String(bytes: UnsafeBufferPointer(start: data, count: output.length),
                            encoding: .utf8) else { throw CheckError.runtime }
    return text
}

@main
final class Consumer: UIResponder, UIApplicationDelegate {
    var window: UIWindow?
    func application(_ application: UIApplication,
                     didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        let ui = UIWindow(frame: UIScreen.main.bounds)
        ui.rootViewController = UIViewController()
        ui.makeKeyAndVisible()
        window = ui
        return true
    }

    private var resumed = false

    func applicationDidEnterBackground(_ application: UIApplication) {
        resumed = true
        let dir = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        do { try Data().write(to: dir.appendingPathComponent("paused"), options: .atomic) }
        catch { print("background marker failed", error) }
    }

    func applicationDidBecomeActive(_ application: UIApplication) {
        do {
            guard checkObjC() == 1 else { throw CheckError.runtime }
            do { _ = try report("!"); throw CheckError.runtime } catch CheckError.invalid {}
            let text = try report("Méo")
            guard try report("a\0b") == #"["a\u0000b",42]"# else { throw CheckError.runtime }
            guard text == #"["M\u00e9o",42]"# else { throw CheckError.runtime }
            let file = FileManager.default.temporaryDirectory.appendingPathComponent("résumé.json")
            try Data(text.utf8).write(to: file, options: .atomic)
            try FileManager.default.setAttributes([.posixPermissions: 0o400], ofItemAtPath: file.path)
            let fd = open(file.path, O_WRONLY)
            if fd >= 0 {
                close(fd)
                throw CheckError.runtime
            }
            guard errno == EACCES else { throw CheckError.runtime }
            print("Read-only report preserved")
            let read = try Data(contentsOf: file)
            try FileManager.default.removeItem(at: file)
            guard read == Data(text.utf8) else { throw CheckError.runtime }
            let dir = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            if resumed {
                guard try Data(contentsOf: dir.appendingPathComponent("passed")) == read
                    else { throw CheckError.runtime }
            }
            try Data(text.utf8).write(to: dir.appendingPathComponent(resumed ? "resumed" : "passed"), options: .atomic)
        } catch { print("shared failure", error) }
    }
}
