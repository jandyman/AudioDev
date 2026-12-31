// BoardLink.swift — finds the board, checks its interface, and keeps reports coming
//
// All callbacks arrive on the main queue, so nothing here needs locking.

import CoreBluetooth
import Foundation
import Observation

@Observable
final class BoardLink: NSObject {
  enum State: Equatable {
    case bluetoothUnavailable(String)
    case searching
    case connecting
    case identifying
    case noAnswer                  // connected, but the firmware does not reply
    case wrongInterface(UUID)
    case live
  }

  private(set) var state = State.searching
  private(set) var report: Report?
  private(set) var neck   = [Meter](repeating: Meter(), count: 4)
  private(set) var bridge = [Meter](repeating: Meter(), count: 4)
  private(set) var output = Meter()
  private(set) var clippedAt = Date.distantPast
  private(set) var lostReports = 0
  private(set) var stalled = false  // live, but nothing has arrived for a while

  // The module's factory settings. FFF3 is its configuration channel: never touched.
  @ObservationIgnored private let serviceID   = CBUUID(string: "FFF0")
  @ObservationIgnored private let fromBoardID = CBUUID(string: "FFF1")
  @ObservationIgnored private let toBoardID   = CBUUID(string: "FFF2")

  // Reports are asked for a few seconds at a time and renewed well before they run out,
  // so they stop by themselves if this app goes away.
  @ObservationIgnored private let reportSeconds: UInt16 = 5
  @ObservationIgnored private let renewEvery = 2  // ticks of one second
  @ObservationIgnored private let identifyTries = 4

  @ObservationIgnored private var central: CBCentralManager?
  @ObservationIgnored private var board: CBPeripheral?
  @ObservationIgnored private var toBoard: CBCharacteristic?
  @ObservationIgnored private var decoder = MessageDecoder()
  @ObservationIgnored private var timer: Timer?
  @ObservationIgnored private var ticks = 0
  @ObservationIgnored private var lastReport = Date.distantPast
  @ObservationIgnored private var active = false

  // Call when the app comes to the front.
  func start() {
    active = true
    if central == nil {
      central = CBCentralManager(delegate: self, queue: nil)  // nil: the main queue
    } else if board == nil {
      search()
    }
  }

  // Call when the app goes to the background: frees the board for another device.
  func stop() {
    active = false
    central?.stopScan()
    if let board {
      send(Interface.sendReports(seconds: 0))
      central?.cancelPeripheralConnection(board)
    }
    forgetBoard()
  }

  func retry() {
    if let board {
      central?.cancelPeripheralConnection(board)
    }
    forgetBoard()
    search()
  }

  private func search() {
    guard active, let central, central.state == .poweredOn else {
      return
    }
    state = .searching
    // No service filter: the module's manual is unclear about how it advertises the
    // service, so isBoard() checks the name as well. Duplicates are allowed because the
    // name can arrive later than the first packet.
    central.scanForPeripherals(withServices: nil,
                               options: [CBCentralManagerScanOptionAllowDuplicatesKey: true])
  }

  private func isBoard(_ peripheral: CBPeripheral, _ advertisement: [String: Any]) -> Bool {
    let services = advertisement[CBAdvertisementDataServiceUUIDsKey] as? [CBUUID] ?? []
    let name = advertisement[CBAdvertisementDataLocalNameKey] as? String ?? peripheral.name
    return services.contains(serviceID) || (name ?? "").hasPrefix("E104")
  }

  private func forgetBoard() {
    timer?.invalidate()
    timer       = nil
    board       = nil
    toBoard     = nil
    decoder     = MessageDecoder()
    report      = nil
    stalled     = false
    lostReports = 0
  }

  private func send(_ message: Message) {
    guard let board, let toBoard else {
      return
    }
    let type: CBCharacteristicWriteType =
      toBoard.properties.contains(.write) ? .withResponse : .withoutResponse
    board.writeValue(Framing.encode(message), for: toBoard, type: type)
  }

  // ---- Conversation -------------------------------------------------------------

  private func beginConversation() {
    state = .identifying
    ticks = 0
    send(Interface.identify)
    timer?.invalidate()
    timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
      self?.tick(at: Date())
    }
  }

  func tick(at now: Date) {
    ticks += 1
    switch state {
    case .identifying, .noAnswer:
      if ticks >= identifyTries {
        state = .noAnswer
      }
      send(Interface.identify)
    case .live:
      if ticks % renewEvery == 0 {
        send(Interface.sendReports(seconds: reportSeconds))
      }
      stalled = now.timeIntervalSince(lastReport) > 2
    default:
      break
    }
  }

  func receive(_ data: Data, at now: Date) {
    for byte in data {
      if let message = decoder.feed(byte) {
        handle(message, at: now)
      }
    }
  }

  private func handle(_ message: Message, at now: Date) {
    switch message.id {
    case Interface.identityID:
      guard state == .identifying || state == .noAnswer,
            let found = Interface.identity(message.payload) else {
        return
      }
      guard found == Interface.uuid else {
        state = .wrongInterface(found)
        return
      }
      state      = .live
      ticks      = 0
      lastReport = now
      send(Interface.sendReports(seconds: reportSeconds))
    case Interface.reportID:
      guard state == .live, let new = Report(payload: message.payload) else {
        return
      }
      if let last = report {
        lostReports += Int(new.sequence &- last.sequence &- 1)
      }
      report     = new
      lastReport = now
      stalled    = false
      for i in 0..<4 {
        neck[i].update(amplitude: new.neck[i], at: now)
        bridge[i].update(amplitude: new.bridge[i], at: now)
      }
      output.update(amplitude: new.output, at: now)
      if new.clippedSamples > 0 {
        clippedAt = now
      }
    default:
      break
    }
  }
}

// ---- Bluetooth ------------------------------------------------------------------

extension BoardLink: CBCentralManagerDelegate {
  func centralManagerDidUpdateState(_ central: CBCentralManager) {
    switch central.state {
    case .poweredOn:
      search()
    case .poweredOff:
      forgetBoard()
      state = .bluetoothUnavailable("Bluetooth is turned off.")
    case .unauthorized:
      state = .bluetoothUnavailable("Bass Monitor isn't allowed to use Bluetooth. Allow it in Settings.")
    case .unsupported:
      state = .bluetoothUnavailable("This device doesn't support Bluetooth LE.")
    default:
      break  // starting up: another update follows
    }
  }

  func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                      advertisementData: [String: Any], rssi: NSNumber) {
    guard board == nil, isBoard(peripheral, advertisementData) else {
      return
    }
    central.stopScan()
    board = peripheral
    peripheral.delegate = self
    state = .connecting
    central.connect(peripheral, options: nil)
  }

  func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
    peripheral.discoverServices([serviceID])
  }

  func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral,
                      error: Error?) {
    connectionEnded(peripheral)
  }

  func centralManager(_ central: CBCentralManager,
                      didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
    connectionEnded(peripheral)
  }

  // Ignores the late news of a connection already given up by stop() or retry().
  private func connectionEnded(_ peripheral: CBPeripheral) {
    guard peripheral === board else {
      return
    }
    forgetBoard()
    search()
  }
}

extension BoardLink: CBPeripheralDelegate {
  func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
    guard let service = peripheral.services?.first(where: { $0.uuid == serviceID }) else {
      state = .noAnswer
      return
    }
    peripheral.discoverCharacteristics([fromBoardID, toBoardID], for: service)
  }

  func peripheral(_ peripheral: CBPeripheral,
                  didDiscoverCharacteristicsFor service: CBService, error: Error?) {
    let found = service.characteristics ?? []
    toBoard = found.first { $0.uuid == toBoardID }
    guard toBoard != nil, let fromBoard = found.first(where: { $0.uuid == fromBoardID }) else {
      state = .noAnswer
      return
    }
    peripheral.setNotifyValue(true, for: fromBoard)
  }

  func peripheral(_ peripheral: CBPeripheral,
                  didUpdateNotificationStateFor characteristic: CBCharacteristic,
                  error: Error?) {
    if characteristic.uuid == fromBoardID && characteristic.isNotifying {
      beginConversation()
    }
  }

  func peripheral(_ peripheral: CBPeripheral,
                  didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
    if characteristic.uuid == fromBoardID, let data = characteristic.value {
      receive(data, at: Date())
    }
  }
}
