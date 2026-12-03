import Combine
import CoreMIDI
import CryptoKit
import Foundation
import JavaScriptCore

/// Installs a firmware package (.fwsc) on a connected FM-1, from the app.
///
/// It runs fm1-base's own installer, the one its web installer page runs (web/fm1ports.js, fm1pkg.js and fm1ota.js,
/// MPL-2.0; build_app.sh copies them into the app's Resources/fm1), in JavaScriptCore. The app gives it what a
/// browser would: a Web MIDI access object over CoreMIDI, timers, TextEncoder and SHA-256.
final class FM1Flasher: ObservableObject {
    enum Phase: Equatable { case idle, running, done(String), failed(String) }

    @Published private(set) var phase: Phase = .idle
    @Published private(set) var progress: Double = 0
    @Published private(set) var status = ""

    /// Told when an install starts (true) and ends (false): the FM-1 link keeps off the port meanwhile.
    var onBusy: ((Bool) -> Void)?

    /// The firmware that came with the app (Resources/fm1/ison-X.Y.fwsc) and its version.
    static var bundled: (url: URL, version: String)? {
        guard let dir = Bundle.main.resourceURL?.appendingPathComponent("fm1"),
              let files = try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil),
              let pkg = files.filter({ $0.pathExtension == "fwsc" }).sorted(by: { $0.lastPathComponent < $1.lastPathComponent }).last
        else { return nil }
        let stem = pkg.deletingPathExtension().lastPathComponent // ison-1.0
        let version = stem.split(separator: "-").dropFirst().joined(separator: "-")
        return (pkg, version.isEmpty ? "?" : version)
    }

    static var available: Bool { script() != nil }

    private var ctx: JSContext?
    private var client = MIDIClientRef()
    private var inPort = MIDIPortRef()
    private var outPort = MIDIPortRef()
    private var connected = Set<MIDIEndpointRef>()
    private var inputs: [String: JSValue] = [:]
    private var outputs: [String: JSValue] = [:]
    private var sysex: [MIDIEndpointRef: [UInt8]] = [:]
    private var timers: [Int: Timer] = [:]
    private var nextTimer = 1

    // MARK: running

    func install(_ url: URL) {
        guard phase != .running else { return }
        guard let pkg = try? Data(contentsOf: url) else {
            phase = .failed("The package could not be read")
            return
        }
        run("__ison_install", [[UInt8](pkg)])
    }

    /// Only asks the connected FM-1 who it is (nothing written): phase becomes .done(its identity) or .failed.
    func probe() { run("__ison_probe", []) }

    private func run(_ entry: String, _ args: [Any]) {
        guard let js = Self.script() else {
            phase = .failed("The installer is not in this build of the app")
            return
        }
        phase = .running
        progress = 0
        status = "Looking for the FM-1…"
        onBusy?(true)
        startMIDI()
        let c = JSContext()!
        ctx = c
        c.exceptionHandler = { [weak self] _, e in self?.log("JS: \(e?.toString() ?? "?")") }
        bridge(c)
        c.evaluateScript(js)
        c.evaluateScript(Self.driver)
        c.objectForKeyedSubscript(entry).call(withArguments: args)
    }

    private func finish(_ ok: Bool, _ text: String) {
        for t in timers.values { t.invalidate() }
        timers.removeAll()
        for (_, i) in inputs { i.setValue(JSValue(nullIn: ctx), forProperty: "onmidimessage") }
        inputs.removeAll()
        outputs.removeAll()
        ctx = nil
        stopMIDI()
        phase = ok ? .done(text) : .failed(text)
        if ok { progress = 1 }
        onBusy?(false)
    }

    var verbose = false
    private func log(_ s: String) {
        if verbose { print("[fm1 install] \(s)") }
    }

    // MARK: the browser's parts, for the installer

    private func bridge(_ c: JSContext) {
        let host = JSValue(newObjectIn: c)!
        let ports: @convention(block) (Bool) -> JSValue = { [weak self] isInput in
            self?.portMap(isInput) ?? JSValue(undefinedIn: c)
        }
        let send: @convention(block) (String, [NSNumber]) -> Bool = { [weak self] name, bytes in
            self?.send(name, bytes.map { $0.uint8Value }) ?? false
        }
        let setTimer: @convention(block) (JSValue, Double) -> Int = { [weak self] fn, ms in
            guard let self else { return 0 }
            let id = self.nextTimer
            self.nextTimer += 1
            let t = Timer(timeInterval: max(0, ms) / 1000, repeats: false) { [weak self] _ in
                self?.timers[id] = nil
                fn.call(withArguments: [])
            }
            RunLoop.main.add(t, forMode: .common)
            self.timers[id] = t
            return id
        }
        let clearTimer: @convention(block) (Int) -> Void = { [weak self] id in
            self?.timers[id]?.invalidate()
            self?.timers[id] = nil
        }
        let sha: @convention(block) ([NSNumber]) -> [UInt8] = { bytes in
            Array(SHA256.hash(data: Data(bytes.map { $0.uint8Value })))
        }
        let step: @convention(block) (String, Double) -> Void = { [weak self] text, frac in
            guard let self else { return }
            if frac >= 0 { self.progress = min(1, max(self.progress, frac)) }
            if !text.isEmpty { self.status = text }
        }
        let done: @convention(block) (Bool, String) -> Void = { [weak self] ok, text in
            DispatchQueue.main.async { self?.finish(ok, text) }
        }
        let log: @convention(block) (String) -> Void = { [weak self] s in self?.log(s) }
        host.setObject(ports, forKeyedSubscript: "ports" as NSString)
        host.setObject(send, forKeyedSubscript: "send" as NSString)
        host.setObject(sha, forKeyedSubscript: "sha256" as NSString)
        host.setObject(step, forKeyedSubscript: "step" as NSString)
        host.setObject(done, forKeyedSubscript: "done" as NSString)
        host.setObject(log, forKeyedSubscript: "log" as NSString)
        c.setObject(host, forKeyedSubscript: "__host" as NSString)
        c.setObject(setTimer, forKeyedSubscript: "setTimeout" as NSString)
        c.setObject(clearTimer, forKeyedSubscript: "clearTimeout" as NSString)
        c.evaluateScript(Self.shims)
    }

    /// The live ports as a Web MIDI map (name -> port); a port that went away stays "disconnected".
    private func portMap(_ isInput: Bool) -> JSValue? {
        guard let c = ctx else { return nil }
        let n = isInput ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations()
        var live: [String: MIDIEndpointRef] = [:]
        for i in 0..<n {
            let e = isInput ? MIDIGetSource(i) : MIDIGetDestination(i)
            let name = Self.name(e)
            if !name.isEmpty && live[name] == nil { live[name] = e }
            if isInput && !connected.contains(e) {
                MIDIPortConnectSource(inPort, e, UnsafeMutableRawPointer(bitPattern: Int(e)))
                connected.insert(e)
            }
        }
        log("ports \(isInput ? "in" : "out"): \(live.keys.sorted())")
        let map = c.evaluateScript("new Map()")!
        for (name, _) in live {
            var p = isInput ? inputs[name] : outputs[name]
            if p == nil {
                p = c.objectForKeyedSubscript(isInput ? "__ison_input" : "__ison_output").call(withArguments: [name])
                if isInput { inputs[name] = p } else { outputs[name] = p }
            }
            p!.setValue("connected", forProperty: "state")
            map.invokeMethod("set", withArguments: [name, p!])
        }
        for (name, p) in (isInput ? inputs : outputs) where live[name] == nil {
            p.setValue("disconnected", forProperty: "state")
        }
        return map
    }

    private func send(_ name: String, _ bytes: [UInt8]) -> Bool {
        var dest: MIDIEndpointRef = 0
        for i in 0..<MIDIGetNumberOfDestinations() where Self.name(MIDIGetDestination(i)) == name {
            dest = MIDIGetDestination(i)
            break
        }
        log("send \(bytes.count) B to \(name)\(dest == 0 ? " (no such port)" : "")")
        guard dest != 0, !bytes.isEmpty else { return false }
        let size = 256 + bytes.count
        let raw = UnsafeMutableRawPointer.allocate(byteCount: size, alignment: 8)
        defer { raw.deallocate() }
        let list = raw.bindMemory(to: MIDIPacketList.self, capacity: 1)
        var pkt = MIDIPacketListInit(list)
        bytes.withUnsafeBufferPointer { pkt = MIDIPacketListAdd(list, size, pkt, 0, bytes.count, $0.baseAddress!) }
        return MIDISend(outPort, dest, list) == noErr
    }

    private func received(_ src: MIDIEndpointRef, _ bytes: [UInt8]) {
        var buf = sysex[src] ?? []
        for b in bytes {
            if b == 0xF0 {
                buf = [0xF0]
            } else if b >= 0xF8 {
                continue
            } else if !buf.isEmpty {
                buf.append(b)
                if b == 0xF7 {
                    deliver(src, buf)
                    buf = []
                }
            }
        }
        sysex[src] = buf
    }

    private func deliver(_ src: MIDIEndpointRef, _ msg: [UInt8]) {
        log("got \(msg.count) B from \(Self.name(src))")
        guard let c = ctx, let p = inputs[Self.name(src)] else { return }
        let handler = p.objectForKeyedSubscript("onmidimessage")
        guard let handler, !handler.isNull, !handler.isUndefined else { return }
        let data = c.objectForKeyedSubscript("Uint8Array").construct(withArguments: [msg])!
        let ev = JSValue(newObjectIn: c)!
        ev.setValue(data, forProperty: "data")
        handler.call(withArguments: [ev])
    }

    private func startMIDI() {
        guard client == 0 else { return }
        MIDIClientCreateWithBlock("Ison installer" as CFString, &client) { _ in }
        MIDIInputPortCreateWithBlock(client, "from FM-1" as CFString, &inPort) { [weak self] list, refCon in
            let src = MIDIEndpointRef(UInt(bitPattern: refCon))
            var bytes: [UInt8] = []
            for p in list.unsafeSequence() {
                let n = Int(p.pointee.length)
                let data = UnsafeRawPointer(p) + MemoryLayout<MIDIPacket>.offset(of: \MIDIPacket.data)!
                bytes.append(contentsOf: UnsafeRawBufferPointer(start: data, count: n))
            }
            DispatchQueue.main.async { self?.received(src, bytes) }
        }
        MIDIOutputPortCreate(client, "to FM-1" as CFString, &outPort)
    }

    private func stopMIDI() {
        if client != 0 { MIDIClientDispose(client) }
        client = 0
        inPort = 0
        outPort = 0
        connected.removeAll()
        sysex.removeAll()
    }

    private static func name(_ e: MIDIEndpointRef) -> String {
        var s: Unmanaged<CFString>?
        MIDIObjectGetStringProperty(e, kMIDIPropertyDisplayName, &s)
        return (s?.takeRetainedValue() as String?) ?? ""
    }

    // MARK: the scripts

    /// fm1-base's installer as plain script (no import / export), as its tools/make_site.py inlines it.
    private static func script() -> String? {
        guard let dir = Bundle.main.resourceURL?.appendingPathComponent("fm1") else { return nil }
        var all = ""
        for f in ["fm1ports.js", "fm1pkg.js", "fm1ota.js"] {
            guard let s = try? String(contentsOf: dir.appendingPathComponent(f), encoding: .utf8) else { return nil }
            let plain = s.replacingOccurrences(of: #"(?m)^export\s+"#, with: "", options: .regularExpression)
                .replacingOccurrences(of: #"(?m)^import .*?;\n"#, with: "", options: .regularExpression)
            all += plain + "\n"
        }
        return all
    }

    private static let shims = #"""
    var console = { log: (...a) => __host.log(a.join(" ")), warn: (...a) => __host.log(a.join(" ")),
                    error: (...a) => __host.log(a.join(" ")) };
    var TextEncoder = class { encode(s) { const o = []; for (const ch of String(s)) {
        const c = ch.codePointAt(0);
        if (c < 0x80) o.push(c);
        else if (c < 0x800) o.push(0xC0 | c >> 6, 0x80 | c & 63);
        else if (c < 0x10000) o.push(0xE0 | c >> 12, 0x80 | c >> 6 & 63, 0x80 | c & 63);
        else o.push(0xF0 | c >> 18, 0x80 | c >> 12 & 63, 0x80 | c >> 6 & 63, 0x80 | c & 63);
      } return new Uint8Array(o); } };
    var crypto = { subtle: { digest: (alg, d) => Promise.resolve(new Uint8Array(__host.sha256(Array.from(
      d instanceof ArrayBuffer ? new Uint8Array(d) : new Uint8Array(d.buffer, d.byteOffset, d.byteLength)))).buffer) } };
    var __ison_input = (name) => ({ name, state: "connected", type: "input", connection: "open", onmidimessage: null,
      open() { return Promise.resolve(this); }, close() { return Promise.resolve(this); } });
    var __ison_output = (name) => ({ name, state: "connected", type: "output", connection: "open",
      open() { return Promise.resolve(this); }, close() { return Promise.resolve(this); },
      send(bytes) { if (this.state === "disconnected" || !__host.send(this.name, Array.from(bytes)))
        throw new Error("the port is gone"); } });
    var __ison_access = { get inputs() { return __host.ports(true); }, get outputs() { return __host.ports(false); },
                          onstatechange: null };
    """#

    /// What the web installer's page does around the Updater (web/installer.html run), without its page.
    private static let driver = #"""
    var __ison_probe = async () => {
      try {
        const up = new Updater(__ison_access, (m) => __host.log(String(m)));
        const dev = await up.findAny(() => true);
        if (dev) dev.link.close();
        __host.done(!!dev, dev ? dev.id.text + (dev.id.flash ? " flash " + dev.id.flash.toString(16) : "") : "no FM-1 found");
      } catch (e) { __host.done(false, String(e && e.message || e)); }
    };
    var __ison_install = async (arr) => {
      try {
        const pkg = new Uint8Array(arr);
        const product = productOf(pkg), image = logicalImage(pkg), sha = await sha256hex(pkg);
        const up = new Updater(__ison_access, (m) => __host.log(String(m)));
        const ent = ufwEntries(image), fl = ent[0], ldr = ent[100];
        const CHECK = 0x400 + 0x400 + (ldr ? ldr.len - 0x20 : 0);
        const WRITE = fl && fl.len > 0x4000 && fl.len <= 0x100000 ? 0x400 + 0x20 + fl.len + (fl.len - 0x4000) : image.length;
        const total = CHECK + WRITE;
        const step = (k, a, b, pct) => {
          if (k === "start") __host.step("Getting the FM-1 ready…", 0);
          if (k === "verify") __host.step("Checking the package…", Math.min(b, CHECK) / total);
          if (k === "loader") __host.step("The FM-1 restarts into its update mode…", -1);
          if (k === "write") __host.step("Writing…", Math.min(0.99, (CHECK + (pct == null ? b : (pct / 100) * WRITE)) / total));
          if (k === "reboot") __host.step("The FM-1 restarts…", -1);
          if (k === "done") __host.step("Installed", 1);
        };
        const ota = await up.find((id) => /^ota-/i.test(id.model));
        let got;
        if (ota) {
          ota.link.close();
          got = await up.resume(image, step, product);
          if (!got) throw new Error("the update stopped: replug the FM-1 and try again");
        } else {
          got = await up.install(image, product, step, sha);
        }
        __host.done(true, String(got || product));
      } catch (e) {
        const why = { notfound: "No FM-1 found: connect it with a USB cable (and close other apps that use it)",
                      model: "This package is not for this device", lost: "The FM-1 was disconnected: replug it and install again",
                      noloader: "The update mode did not appear: replug the FM-1 and install again",
                      noreturn: "The FM-1 did not come back: switch it off and on",
                      mismatch: "Installed, but the FM-1 reports another firmware" }[e && e.code];
        __host.done(false, why || String(e && e.message || e));
      }
    };
    """#
}

/// `Ison --probe-fm1`: asks the connected FM-1 who it is through the installer (nothing is written), prints it, quits.
/// `Ison --install-fm1 [PACKAGE.fwsc]`: installs the package (default: the one in the app), as Settings does.
public func isonProbeFM1(install: String? = nil) {
    let f = FM1Flasher()
    f.verbose = install == nil
    var last = ""
    var steps: AnyObject?
    steps = f.$status.sink { s in if s != last { last = s; print("  \(s)  \(Int(f.progress * 100))%") } } as AnyObject
    _ = steps
    var watch: AnyObject?
    watch = f.$phase.sink { p in
        switch p {
        case .done(let id): print("FM-1: \(id)"); exit(0)
        case .failed(let why): print("failed: \(why)"); exit(1)
        default: break
        }
    } as AnyObject
    _ = watch
    if let install {
        guard let url = install.isEmpty ? FM1Flasher.bundled?.url : URL(fileURLWithPath: install) else {
            print("no package"); exit(1)
        }
        print("installing \(url.lastPathComponent)")
        f.install(url)
    } else {
        f.probe()
    }
    RunLoop.main.run()
}
