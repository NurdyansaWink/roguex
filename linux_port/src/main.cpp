#include "AsusWMI.h"
#include "MainWindow.h"
#include "SystemCmd.h"
#include <cstring>
#include <gtkmm/application.h>
#include <iostream>

int main(int argc, char *argv[]) {
  // CLI Mode
  if (argc > 1) {
    std::string arg = argv[1];

    if (arg == "--battery") {
      std::cout << AsusWMI::getBatteryInfo() << std::endl;
      return 0;
    }

    if (arg == "--toggle-fan") {
      // 0=Balanced, 1=Turbo, 2=Silent
      int current = AsusWMI::getFanMode();
      int next = 0;
      std::string modeName = "Balanced";

      if (current == 0) {
        next = 1;
        modeName = "Turbo";
      } else if (current == 1) {
        next = 2;
        modeName = "Silent";
      } else {
        next = 0;
        modeName = "Balanced";
      }

      AsusWMI::setFanMode(next);
      SystemCmd::notify("Fan Mode", modeName);
      std::cout << "Fan Mode set to " << modeName << std::endl;
      return 0;
    }

    if (arg == "--toggle-gpu") {
      // Need to parse supergfxctl -g or just blindly cycle?
      // Let's blindly cycle: Hybrid -> Vfio -> Integrated -> Hybrid
      // This is complex without reading state. For now just Hybrid <->
      // Integrated Actually, SystemCmd doesn't expose get command. Let's just
      // print not implemented for now or keep it simple.
      std::cout << "GPU switching via CLI coming soon." << std::endl;
      return 0;
    }

    if (arg == "--help") {
      std::cout
          << "Usage: roguex [OPTION]\n"
          << "  --toggle-fan   Cycle fan modes (Silent -> Balanced -> Turbo)\n"
          << "  --battery      Show battery stats\n"
          << "  --gui          Launch GUI (default)\n";
      return 0;
    }
  }

  // GUI Mode
  auto app = Gtk::Application::create(argc, argv, "com.wink.ghelper_linux");
  MainWindow window;
  return app->run(window);
}
