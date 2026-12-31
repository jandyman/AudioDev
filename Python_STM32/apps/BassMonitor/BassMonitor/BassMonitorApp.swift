// BassMonitorApp.swift — shows what the bass's DSP board reports over Bluetooth

import SwiftUI

@main
struct BassMonitorApp: App {
  @State private var link = BoardLink()

  var body: some Scene {
    WindowGroup {
      ContentView(link: link)
        .preferredColorScheme(.dark)
    }
  }
}
