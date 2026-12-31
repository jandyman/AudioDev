// Meter.swift — how a level meter moves between reports
//
// The board reports a peak about 15 times a second. The meter jumps up to a new peak at
// once and falls at a steady rate, so it can be drawn smoothly at any frame rate.
//
// Both times are short on purpose. A plucked string's transient also reaches its
// neighbours for a moment; held on screen, that looks like far more crosstalk than there
// is.

import Foundation

struct Meter {
  static let floor         = -60.0  // dB relative to full scale
  static let fallPerSecond = 40.0   // dB, for the bar and the peak marker
  static let holdSeconds   = 0.3    // how long the peak marker waits before falling

  private var level = Meter.floor
  private var levelTime = Date.distantPast
  private var peak = Meter.floor
  private var peakTime = Date.distantPast

  static func decibels(_ amplitude: Double) -> Double {
    amplitude > 0 ? max(floor, 20 * log10(amplitude)) : floor
  }

  // 0 at the bottom of the scale, 1 at full scale
  static func position(_ decibels: Double) -> Double {
    min(1, max(0, 1 - decibels / floor))
  }

  mutating func update(amplitude: Double, at now: Date) {
    let new = Meter.decibels(amplitude)
    if new >= level(at: now) {
      level     = new
      levelTime = now
    }
    if new >= peak(at: now) {
      peak     = new
      peakTime = now
    }
  }

  func level(at now: Date) -> Double {
    max(Meter.floor, level - Meter.fallPerSecond * max(0, now.timeIntervalSince(levelTime)))
  }

  // The highest recent level: stays put for a moment, then falls.
  func peak(at now: Date) -> Double {
    let falling = max(0, now.timeIntervalSince(peakTime) - Meter.holdSeconds)
    return max(Meter.floor, peak - Meter.fallPerSecond * falling)
  }
}
