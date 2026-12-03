import CoreMIDI
import DroneDSP
import Foundation

/// The FM-1 over USB MIDI, running the Ison firmware: the app's turns go to it, the FM-1's KEY, SCALE
/// and OCT turns come back, and a sound can be kept in one of its user slots.
///
/// SysEx frames F0 7D 44 53 cmd .. F7 (fm1/app.c "link"); numbers of two bytes are 14 bits, high 7 first:
///   HELLO 01 · INFO 02 ver count(2) nuser used(2) preset(2) names(nuser x 16) · SET 03 id(2) value(2)
///   MOD 04 lfo id(2) amount(2) · PATCH 05 flags slot count(2) name(16) values(count x 2) nroutes routes(x 5)
///   STORED 06 slot ok
final class FM1Link: ObservableObject {
    enum State { case none, found, linked }

    @Published private(set) var state: State = .none
    /// The FM-1's user slots: their names, nil where a slot is empty.
    @Published private(set) var slots: [String?] = []
    @Published private(set) var message = ""
    /// The link on (the default): with it off the FM-1 is left alone.
    @Published var enabled: Bool {
        didSet {
            store.set(enabled, forKey: "fm1Link")
            if enabled { if client == 0 { start() } else { scan() } } else { drop() }
        }
    }

    /// A parameter turned on the FM-1 (KEY, SCALE, OCT): the model takes it without sending it back.
    var onSet: ((Int, Float) -> Void)?
    /// Linked just now: the model sends its whole sound.
    var onLinked: (() -> Void)?

    private var client = MIDIClientRef()
    private var inPort = MIDIPortRef()
    private var outPort = MIDIPortRef()
    private var source = MIDIEndpointRef()
    private var dest = MIDIEndpointRef()
    private var rx: [UInt8] = []
    private var inFrame = false
    private var pendingSet: [Int: Float] = [:]
    private var pendingMod: [Int: Float] = [:] // lfo * 10000 + id
    private var timer: Timer?
    private var helloAt = Date.distantPast
    private var hellos = 0

    private static let head: [UInt8] = [0xF0, 0x7D, 0x44, 0x53]
    private enum Cmd: UInt8 { case hello = 1, info, set, mod, patch, stored }

    private let store: UserDefaults

    init(store: UserDefaults = .standard, defaultOn: Bool = true) {
        self.store = store
        enabled = store.object(forKey: "fm1Link") as? Bool ?? defaultOn
    }

    /// No more MIDI (a plugin that goes).
    func stop() {
        timer?.invalidate()
        timer = nil
        if source != 0 { MIDIPortDisconnectSource(inPort, source) }
        if client != 0 { MIDIClientDispose(client) }
        client = 0
        source = 0
        dest = 0
    }

    func start() {
        guard client == 0 else { return }
        let notify: MIDINotifyBlock = { [weak self] _ in DispatchQueue.main.async { self?.scan() } }
        guard MIDIClientCreateWithBlock("Ison" as CFString, &client, notify) == noErr else { return }
        MIDIInputPortCreateWithBlock(client, "from FM-1" as CFString, &inPort) { [weak self] list, _ in
            var bytes: [UInt8] = []
            for p in list.unsafeSequence() {
                let n = Int(p.pointee.length)
                let data = UnsafeRawPointer(p) + MemoryLayout<MIDIPacket>.offset(of: \MIDIPacket.data)!
                bytes.append(contentsOf: UnsafeRawBufferPointer(start: data, count: n))
            }
            DispatchQueue.main.async { self?.receive(bytes) }
        }
        MIDIOutputPortCreate(client, "to FM-1" as CFString, &outPort)
        let t = Timer(timeInterval: 1.0 / 40.0, repeats: true) { [weak self] _ in self?.tick() }
        RunLoop.main.add(t, forMode: .common)
        timer = t
        scan()
    }

    // MARK: finding it

    private static func name(_ e: MIDIEndpointRef) -> String {
        var s: Unmanaged<CFString>?
        MIDIObjectGetStringProperty(e, kMIDIPropertyDisplayName, &s)
        return (s?.takeRetainedValue() as String?) ?? ""
    }

    private static func isFM1(_ e: MIDIEndpointRef) -> Bool {
        let n = name(e).uppercased()
        return n.contains("ISON FM-1") || n.contains("DRONE SYNTH") || n.contains("FM-1") || n.contains("FM1")
    }

    /// Kept off the port for a moment (a firmware being installed): the link drops and comes back after.
    var suspended = false {
        didSet {
            guard suspended != oldValue else { return }
            if suspended { drop() } else { scan() }
        }
    }

    func scan() {
        guard enabled, !suspended, client != 0 else { return }
        let src = (0..<MIDIGetNumberOfSources()).map { MIDIGetSource($0) }.first(where: Self.isFM1) ?? 0
        let dst = (0..<MIDIGetNumberOfDestinations()).map { MIDIGetDestination($0) }.first(where: Self.isFM1) ?? 0
        if src == 0 || dst == 0 {
            if state != .none { drop() }
            return
        }
        if src != source || dst != dest {
            if source != 0 { MIDIPortDisconnectSource(inPort, source) }
            source = src
            dest = dst
            MIDIPortConnectSource(inPort, source, nil)
            state = .found
            message = "FM-1 found"
            hellos = 0
            hello()
        }
    }

    private func drop() {
        if source != 0 { MIDIPortDisconnectSource(inPort, source) }
        source = 0
        dest = 0
        state = .none
        slots = []
        message = ""
        pendingSet.removeAll()
        pendingMod.removeAll()
    }

    private func hello() {
        helloAt = Date()
        hellos += 1
        if state == .found && hellos > 3 { message = "FM-1 found, no answer: it needs the Ison firmware (Settings: Install on the FM-1)" }
        send([Cmd.hello.rawValue])
    }

    private func tick() {
        // a FM-1 that did not answer (another firmware, or still starting): ask again now and then
        if state == .found && Date().timeIntervalSince(helloAt) > (hellos > 3 ? 10 : 2) { hello() }
        guard state == .linked else { return }
        for (id, v) in pendingSet { send([Cmd.set.rawValue] + Self.b14(id) + Self.b14(Self.q(id, v))) }
        for (k, a) in pendingMod {
            send([Cmd.mod.rawValue, UInt8(k / 10000)] + Self.b14(k % 10000) + Self.b14(Self.qa(a)))
        }
        pendingSet.removeAll()
        pendingMod.removeAll()
    }

    // MARK: to the FM-1

    /// A turned parameter (sent with the next tick, the latest value only).
    func set(_ id: Int, _ v: Float) {
        if state == .linked && id != PID.power { pendingSet[id] = v }
    }

    func mod(_ lfo: Int, _ id: Int, _ a: Float) {
        if state == .linked { pendingMod[lfo * 10000 + id] = a }
    }

    /// A whole sound: play: over the glide time; slot: kept in that user slot (0..), with its name.
    func patch(values: [Float], mods: [Float], name: String, play: Bool, slot: Int? = nil) {
        guard state == .linked else { return }
        var b: [UInt8] = [Cmd.patch.rawValue, (play ? 1 : 0) | (slot != nil ? 2 : 0), UInt8(slot ?? 0)]
        b += Self.b14(PID.count)
        let ascii = Array(Self.fm1Name(name).utf8.prefix(15))
        b += ascii + [UInt8](repeating: 0, count: 16 - ascii.count)
        for i in 0..<PID.count { b += Self.b14(Self.q(i, values[i])) }
        var routes: [UInt8] = [], n = 0
        for l in 0..<PID.lfos {
            for i in 0..<PID.count where mods[l * PID.count + i] != 0 && n < 24 {
                routes += [UInt8(l)] + Self.b14(i) + Self.b14(Self.qa(mods[l * PID.count + i]))
                n += 1
            }
        }
        b += [UInt8(n)] + routes
        // the turns waiting are older than this sound
        pendingSet.removeAll()
        pendingMod.removeAll()
        send(b)
        if let slot { message = "Saving in FM-1 slot \(slot + 1)…" }
    }

    /// A name as the FM-1 keeps it: plain ASCII, 15 characters.
    static func fm1Name(_ s: String) -> String {
        let plain = s.folding(options: .diacriticInsensitive, locale: nil)
        return String(plain.unicodeScalars.filter { $0.value >= 32 && $0.value < 127 }.map(Character.init).prefix(15))
    }

    private func send(_ body: [UInt8]) {
        guard dest != 0 else { return }
        let bytes = Self.head + body.map { $0 & 0x7F } + [0xF7]
        let size = 256 + bytes.count
        let raw = UnsafeMutableRawPointer.allocate(byteCount: size, alignment: 8)
        defer { raw.deallocate() }
        let list = raw.bindMemory(to: MIDIPacketList.self, capacity: 1)
        var pkt = MIDIPacketListInit(list)
        bytes.withUnsafeBufferPointer { pkt = MIDIPacketListAdd(list, size, pkt, 0, bytes.count, $0.baseAddress!) }
        MIDISend(outPort, dest, list)
    }

    // MARK: from the FM-1

    private func receive(_ bytes: [UInt8]) {
        for b in bytes {
            if b == 0xF0 {
                rx = []
                inFrame = true
            } else if b == 0xF7 {
                if inFrame { frame(rx) }
                inFrame = false
            } else if b >= 0xF8 {
                continue // (real-time bytes may come inside a frame)
            } else if b & 0x80 != 0 {
                inFrame = false // another message: no SysEx of ours
            } else if inFrame && rx.count < 4096 {
                rx.append(b)
            }
        }
    }

    private func frame(_ f: [UInt8]) {
        guard f.count >= 4, f[0] == 0x7D, f[1] == 0x44, f[2] == 0x53, let cmd = Cmd(rawValue: f[3]) else { return }
        let p = Array(f[3...])
        switch cmd {
        case .info:
            guard p.count >= 9 else { return }
            let count = Self.i14(p, 2), nuser = Int(p[4]), used = Self.i14(p, 5)
            guard count == PID.count else {
                message = "FM-1 runs another version (\(count) settings): install the new firmware"
                return
            }
            slots = (0..<nuser).map { i in
                guard used >> i & 1 == 1, p.count >= 9 + (i + 1) * 16 else { return nil }
                let raw = p[(9 + i * 16)..<(9 + (i + 1) * 16)].prefix { $0 != 0 }
                return String(decoding: raw, as: UTF8.self)
            }
            if state != .linked {
                state = .linked
                message = "FM-1 connected"
                onLinked?()
            }
        case .set:
            guard p.count >= 5 else { return }
            let id = Self.i14(p, 1)
            guard id < PID.count else { return }
            onSet?(id, Self.v(id, Self.i14(p, 3)))
        case .stored:
            guard p.count >= 3 else { return }
            message = p[2] != 0 ? "Saved in FM-1 slot \(Int(p[1]) + 1)" : "The FM-1 could not save it"
        default:
            break
        }
    }

    // MARK: numbers

    private static func b14(_ x: Int) -> [UInt8] { [UInt8(x >> 7 & 0x7F), UInt8(x & 0x7F)] }
    private static func i14(_ p: [UInt8], _ at: Int) -> Int { Int(p[at] & 0x7F) << 7 | Int(p[at + 1] & 0x7F) }

    private static func range(_ id: Int) -> (Float, Float) {
        var lo: Float = 0, hi: Float = 1
        drone_param_range(Int32(id), &lo, &hi)
        return (lo, hi)
    }

    /// A value as 14 bits over its range.
    private static func q(_ id: Int, _ v: Float) -> Int {
        let (lo, hi) = range(id)
        let u = hi > lo ? (v - lo) / (hi - lo) : 0
        return Int((min(max(u, 0), 1) * 16383).rounded())
    }

    private static func v(_ id: Int, _ q: Int) -> Float {
        let (lo, hi) = range(id)
        let x = lo + Float(q) / 16383 * (hi - lo)
        return drone_param_stepped(Int32(id)) != 0 ? x.rounded() : x
    }

    private static func qa(_ a: Float) -> Int { Int(((min(max(a, -1), 1) + 1) / 2 * 16383).rounded()) }
}
