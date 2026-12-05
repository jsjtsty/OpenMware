import SwiftUI

#if os(iOS)
import UIKit

final class OrientationDelegate: NSObject, UIApplicationDelegate {
    static var mask: UIInterfaceOrientationMask =
        UIDevice.current.userInterfaceIdiom == .pad ? .all : .allButUpsideDown

    func application(_ application: UIApplication, supportedInterfaceOrientationsFor window: UIWindow?) -> UIInterfaceOrientationMask {
        Self.mask
    }

    @MainActor
    static func setOrientation(_ mask: UIInterfaceOrientationMask, in scene: UIWindowScene) {
        Self.mask = mask
        for window in scene.windows {
            window.rootViewController?.setNeedsUpdateOfSupportedInterfaceOrientations()
        }
        scene.requestGeometryUpdate(.iOS(interfaceOrientations: mask))
    }
}
#endif

@main
struct OpenMwareApp: App {
    #if os(iOS)
    @UIApplicationDelegateAdaptor(OrientationDelegate.self) private var appDelegate
    #endif
    @StateObject private var store = LibraryStore()

    var body: some Scene {
        WindowGroup {
            #if os(macOS)
            MacLibraryView()
                .environmentObject(store)
                .frame(minWidth: 760, minHeight: 520)
            #else
            LibraryView()
                .environmentObject(store)
            #endif
        }
        #if os(macOS)
        .windowToolbarStyle(.unified)
        .defaultSize(width: 980, height: 660)
        .commands {
            CommandGroup(replacing: .newItem) {}
        }
        #endif
    }
}
