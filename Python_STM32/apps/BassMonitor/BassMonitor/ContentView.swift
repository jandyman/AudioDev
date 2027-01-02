// ContentView.swift — the one screen: string meters, output, and the two controls

import SwiftUI
import UIKit

struct ContentView: View {
  var link: BoardLink

  @Environment(\.scenePhase) private var scenePhase
  @Environment(\.horizontalSizeClass) private var widthClass
  @Environment(\.verticalSizeClass) private var heightClass

  // iPad, or an iPhone on its side
  private var isWide: Bool {
    widthClass == .regular || heightClass == .compact
  }

  var body: some View {
    VStack(spacing: 16) {
      StatusBar(link: link)
      if link.state == .live {
        meters
      } else {
        Spacer()
        WaitingView(link: link)
        Spacer()
      }
    }
    .padding()
    .onAppear {
      link.start()
    }
    .onChange(of: scenePhase) { _, phase in
      if phase == .active {
        link.start()
      } else if phase == .background {
        link.stop()
      }
    }
    .onChange(of: link.state) { _, state in
      UIApplication.shared.isIdleTimerDisabled = (state == .live)  // stay awake on stage
    }
  }

  // Redrawn every frame, so the meters fall smoothly between reports.
  private var meters: some View {
    TimelineView(.animation) { timeline in
      if isWide {
        HStack(spacing: 16) {
          StringPanel(title: "Neck", meters: link.neck, now: timeline.date)
          StringPanel(title: "Bridge", meters: link.bridge, now: timeline.date)
          VStack(spacing: 16) {
            OutputPanel(link: link, now: timeline.date)
            ControlsPanel(report: link.report)
            Spacer(minLength: 0)
          }
        }
      } else {
        VStack(spacing: 16) {
          HStack(spacing: 16) {
            StringPanel(title: "Neck", meters: link.neck, now: timeline.date)
            StringPanel(title: "Bridge", meters: link.bridge, now: timeline.date)
          }
          OutputPanel(link: link, now: timeline.date)
          ControlsPanel(report: link.report)
        }
      }
    }
  }
}

// ---- Status ---------------------------------------------------------------------

struct StatusBar: View {
  var link: BoardLink

  private var color: Color {
    switch link.state {
    case .live:
      return link.stalled ? .orange : .green
    case .bluetoothUnavailable, .noAnswer, .wrongInterface:
      return .red
    default:
      return .orange
    }
  }

  private var text: String {
    switch link.state {
    case .live:                 return link.stalled ? "No data" : "Connected"
    case .bluetoothUnavailable: return "No Bluetooth"
    case .searching:            return "Searching"
    case .connecting:           return "Connecting"
    case .identifying:          return "Checking"
    case .noAnswer:             return "No answer"
    case .wrongInterface:       return "Wrong version"
    }
  }

  var body: some View {
    HStack(spacing: 8) {
      Circle()
        .fill(color)
        .frame(width: 10, height: 10)
      Text(text)
      Spacer()
      if link.lostReports > 0 {
        Text("\(link.lostReports) lost")
          .foregroundStyle(.secondary)
      }
      if let report = link.report {
        Text(String(format: "Battery %.2f V", report.batteryVolts))
          .foregroundStyle(report.batteryVolts < 3.5 ? Color.red : Color.secondary)
      }
    }
    .font(.subheadline)
    .monospacedDigit()
  }
}

struct WaitingView: View {
  var link: BoardLink

  private var message: String {
    switch link.state {
    case .bluetoothUnavailable(let reason):
      return reason
    case .searching:
      return "Looking for the bass. Check that it's switched on and that no other device is connected to it."
    case .connecting, .identifying:
      return "Found the bass. Connecting…"
    case .noAnswer:
      return "Connected to the Bluetooth module, but the firmware isn't answering. Check that the bass firmware is running."
    case .wrongInterface(let found):
      return "This app and the firmware are different versions.\n\nApp: \(Interface.uuid.uuidString)\nFirmware: \(found.uuidString)"
    case .live:
      return ""
    }
  }

  private var canRetry: Bool {
    switch link.state {
    case .noAnswer, .wrongInterface: return true
    default:                         return false
    }
  }

  var body: some View {
    VStack(spacing: 20) {
      Text(message)
        .multilineTextAlignment(.center)
        .foregroundStyle(.secondary)
      if canRetry {
        Button("Try again") {
          link.retry()
        }
        .buttonStyle(.borderedProminent)
      }
    }
    .frame(maxWidth: 420)
  }
}

// ---- Panels ---------------------------------------------------------------------

struct Panel<Content: View>: View {
  var title: String
  @ViewBuilder var content: Content

  var body: some View {
    VStack(alignment: .leading, spacing: 12) {
      Text(title)
        .font(.headline)
      content
    }
    .padding(12)
    .frame(maxWidth: .infinity)
    .background(Color.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 12))
  }
}

struct StringPanel: View {
  var title: String
  var meters: [Meter]
  var now: Date

  private let strings = ["E", "A", "D", "G"]  // TDM slot order

  var body: some View {
    Panel(title: title) {
      HStack(spacing: 10) {
        ForEach(0..<4, id: \.self) { i in
          VStack(spacing: 6) {
            MeterBar(meter: meters[i], now: now, isVertical: true)
            Text(peakText(meters[i]))
              .font(.caption2)
              .foregroundStyle(.secondary)
              .monospacedDigit()
              .lineLimit(1)
              .minimumScaleFactor(0.6)
            Text(strings[i])
              .font(.headline)
          }
          .accessibilityElement(children: .ignore)
          .accessibilityLabel("\(title) \(strings[i]) string")
          .accessibilityValue(peakText(meters[i]) + " decibels")
        }
      }
    }
  }

  private func peakText(_ meter: Meter) -> String {
    let peak = meter.peak(at: now)
    return peak <= Meter.floor ? "–" : String(format: "%.0f", peak)
  }
}

struct OutputPanel: View {
  var link: BoardLink
  var now: Date

  private var isClipping: Bool {
    now.timeIntervalSince(link.clippedAt) < 1.5
  }

  var body: some View {
    Panel(title: "Output") {
      HStack(spacing: 12) {
        MeterBar(meter: link.output, now: now, isVertical: false)
          .frame(height: 18)
        Text("CLIP")
          .font(.caption.bold())
          .padding(.horizontal, 8)
          .padding(.vertical, 3)
          .foregroundStyle(isClipping ? Color.white : Color.gray)
          .background(isClipping ? Color.red : Color.white.opacity(0.08), in: Capsule())
      }
    }
  }
}

struct ControlsPanel: View {
  var report: Report?

  var body: some View {
    Panel(title: "Controls") {
      VStack(spacing: 14) {
        PotRow(name: "Blend", position: report?.blend ?? 0, low: "Bridge", high: "Neck",
               value: blendText)
        PotRow(name: "Tone", position: report?.tone ?? 0, low: "1.5 kHz", high: "6 kHz",
               value: "\(report?.cutoffHz ?? 0) Hz")
      }
    }
  }

  private var blendText: String {
    let neck = Int(((report?.blend ?? 0) * 100).rounded())
    return "\(neck) % neck"
  }
}

// ---- Pieces ---------------------------------------------------------------------

struct MeterBar: View {
  var meter: Meter
  var now: Date
  var isVertical: Bool

  private static let colors = Gradient(stops: [
    .init(color: .green, location: 0),
    .init(color: .green, location: Meter.position(-18)),
    .init(color: .yellow, location: Meter.position(-9)),
    .init(color: .red, location: 1),
  ])

  var body: some View {
    GeometryReader { area in
      let length = isVertical ? area.size.height : area.size.width
      let level  = length * Meter.position(meter.level(at: now))
      let peak   = length * Meter.position(meter.peak(at: now))
      let start: Alignment = isVertical ? .bottom : .leading

      ZStack(alignment: start) {
        Color.white.opacity(0.08)
        LinearGradient(gradient: Self.colors, startPoint: isVertical ? .bottom : .leading,
                       endPoint: isVertical ? .top : .trailing)
          .mask(alignment: start) {
            Rectangle()
              .frame(width: isVertical ? nil : level, height: isVertical ? level : nil)
          }
        Rectangle()
          .fill(Color.white)
          .frame(width: isVertical ? nil : 2, height: isVertical ? 2 : nil)
          .offset(x: isVertical ? 0 : max(0, peak - 2), y: isVertical ? -max(0, peak - 2) : 0)
          .opacity(peak > 0 ? 0.8 : 0)
      }
      .clipShape(RoundedRectangle(cornerRadius: 4))
    }
  }
}

// Shows where a pot is. Display only: the knob is on the bass.
struct PotRow: View {
  var name: String
  var position: Double
  var low: String
  var high: String
  var value: String

  var body: some View {
    VStack(spacing: 6) {
      HStack {
        Text(name)
        Spacer()
        Text(value)
          .monospacedDigit()
      }
      GeometryReader { area in
        ZStack(alignment: .leading) {
          Capsule()
            .fill(Color.white.opacity(0.12))
            .frame(height: 4)
          Circle()
            .fill(Color.accentColor)
            .frame(width: 16, height: 16)
            .offset(x: (area.size.width - 16) * min(1, max(0, position)))
        }
        .frame(maxHeight: .infinity)
      }
      .frame(height: 16)
      HStack {
        Text(low)
        Spacer()
        Text(high)
      }
      .font(.caption)
      .foregroundStyle(.secondary)
    }
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(name)
    .accessibilityValue(value)
  }
}
