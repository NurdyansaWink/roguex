#include "AsusWMI.h"
#include "MainWindow.h"
#include "SystemCmd.h"
#include <gtkmm/application.h>
#include <iostream>
#include <memory>
#include <string>

int main(int argc, char *argv[]) {
  std::string themeOverride;
  std::string initialPage = "overview";
  bool startMinimized = false;

  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];

    if (arg == "--standalone") {
      SystemCmd::setForceStandalone(true);
      continue;
    }

    if (arg == "--minimized" || arg == "--tray") {
      startMinimized = true;
      continue;
    }

    if (arg == "--battery") {
      std::cout << AsusWMI::getBatteryInfo() << std::endl;
      return 0;
    }

    if (arg == "--status") {
      DaemonStatus ds = SystemCmd::getDaemonStatus();
      std::cout << "Backend:        " << SystemCmd::getBackendSummary() << "\n"
                << "Hardware:       " << AsusWMI::getHardwareModel() << "\n"
                << "asusd active:   " << (ds.asusd ? "yes" : "no") << "\n"
                << "hwmon fan:      " << (ds.nativeHwmonFan ? "yes" : "no") << "\n"
                << "Aura HID 0x5D:  " << (ds.nativeAuraHid ? "yes" : "no") << "\n"
                << "AniMe USB 193B: " << (ds.nativeAnimeUsb ? "yes" : "no") << "\n"
                << "GPU switcher:   "
                << (ds.gpuBackend.empty() ? "none" : ds.gpuBackend) << "\n";
      return 0;
    }

    if (arg == "--toggle-fan") {
      // Kernel asus-nb-wmi mapping: 2 = Silent, 0 = Balanced, 1 = Turbo
      int current = AsusWMI::getFanMode();
      int next = 0;
      std::string modeName = "Balanced";
      if (current == 2) {
        next = 0;
        modeName = "Balanced";
      } else if (current == 0) {
        next = 1;
        modeName = "Turbo";
      } else {
        next = 2;
        modeName = "Silent";
      }
      if (SystemCmd::setPlatformProfile(next)) {
        SystemCmd::notify("RogueX", "Fan Mode: " + modeName);
        std::cout << "Fan Mode set to " << modeName << std::endl;
        return 0;
      }
      std::cerr << "Failed to set Fan Mode to " << modeName << std::endl;
      return 1;
    }

    if (arg == "--anime-text" && i + 1 < argc) {
      std::string text = argv[++i];
      bool staticMode =
          (i + 1 < argc && std::string(argv[i + 1]) == "--static");
      CmdResult r = SystemCmd::playAnimeText(text, 1, staticMode, true);
      std::cout << r.output << std::endl;
      return r.ok ? 0 : 1;
    }

    if (arg == "--theme" && i + 1 < argc) {
      themeOverride = argv[++i];
      continue;
    }

    if (arg == "--page" && i + 1 < argc) {
      initialPage = argv[++i];
      continue;
    }

    if (arg == "--help" || arg == "-h") {
      std::cout
          << "Usage: roguex [OPTION]\n"
          << "  --gui                        Launch GUI (default)\n"
          << "  --minimized                  Start minimized in tray & restore saved state\n"
          << "  --standalone                 Force Native Standalone backend (skip asusd)\n"
          << "  --status                     Print hardware & backend capability diagnostics\n"
          << "  --toggle-fan                 Cycle fan modes (Silent -> Balanced -> Turbo)\n"
          << "  --battery                    Show battery telemetry\n"
          << "  --anime-text TEXT [--static] Display text on AniMe Matrix\n"
          << "  --theme auto|light|dark      Override UI theme on launch\n"
          << "  --page overview|thermal|display|lighting|system\n";
      return 0;
    }
  }

  // Pass only program name to Gtk::Application so custom CLI flags are accepted cleanly
  int gtkArgc = 1;
  auto app = Gtk::Application::create(gtkArgc, argv, "com.wink.roguex");
  std::unique_ptr<MainWindow> window;
  bool held = false;

  app->signal_activate().connect([&]() {
    if (!window) {
      // Hold the application unconditionally so hiding the window to the system
      // tray (clicking Close/X or --minimized) never terminates Gtk::Application.
      if (!held) {
        app->hold();
        held = true;
      }
      window = std::make_unique<MainWindow>(themeOverride, initialPage,
                                            startMinimized);
      app->add_window(*window);
      if (startMinimized) {
        window->hide();
      } else {
        window->present();
      }
    } else {
      window->deiconify();
      window->present();
    }
  });

  return app->run();
}
