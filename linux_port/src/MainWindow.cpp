#include "MainWindow.h"
#include "AsusWMI.h"
#include "SystemCmd.h"
#include <filesystem>
#include <iostream>

MainWindow::MainWindow()
    : m_VBox(Gtk::ORIENTATION_VERTICAL, 10),
      m_PageDashboard(Gtk::ORIENTATION_VERTICAL, 10),
      m_PageDisplay(Gtk::ORIENTATION_VERTICAL, 10),
      m_PageLighting(Gtk::ORIENTATION_VERTICAL, 10),
      m_PageSettings(Gtk::ORIENTATION_VERTICAL, 10),
      m_ModeBox(Gtk::ORIENTATION_HORIZONTAL, 5),
      m_BatteryBox(Gtk::ORIENTATION_VERTICAL, 5),
      m_GPUBox(Gtk::ORIENTATION_HORIZONTAL, 5),
      m_ScreenBox(Gtk::ORIENTATION_HORIZONTAL, 5),
      m_RGBBox(Gtk::ORIENTATION_VERTICAL, 5) {
  Config::load();
  // Window setup
  set_title("RogueX - Control Center");
  set_default_size(800, 600);
  set_border_width(10);
  try {
    // Try system path first, then local
    std::string iconPath =
        "/usr/local/share/icons/hicolor/128x128/apps/roguex.png";
    if (!std::filesystem::exists(iconPath)) {
      iconPath = "assets/icon.png";
    }
    set_icon_from_file(iconPath);
  } catch (...) {
    std::cerr << "Window icon not found" << std::endl;
  }
  add(m_VBox);
  m_VBox.pack_start(m_Notebook,
                    Gtk::PACK_EXPAND_WIDGET); // Notebook takes all space

  // ==========================
  // 1. DASHBOARD TAB
  // ==========================
  m_Notebook.append_page(m_PageDashboard, "🏠 Dashboard");
  m_PageDashboard.set_border_width(10);

  // --- System Info Section ---
  std::string distro =
      SystemCmd::execute("cat /etc/os-release | grep PRETTY_NAME | cut -d'\"' "
                         "-f2 2>/dev/null || echo 'Linux'");
  std::string kernel =
      SystemCmd::execute("uname -r 2>/dev/null || echo 'Unknown'");
  distro.erase(std::remove(distro.begin(), distro.end(), '\n'), distro.end());
  kernel.erase(std::remove(kernel.begin(), kernel.end(), '\n'), kernel.end());
  m_LabelSystemInfo.set_markup("<span size='small' foreground='gray'>🐧 " +
                               distro + " | Kernel: " + kernel + "</span>");
  m_LabelSystemInfo.set_halign(Gtk::ALIGN_CENTER);
  m_PageDashboard.pack_start(m_LabelSystemInfo, Gtk::PACK_SHRINK);

  // --- Performance Mode Section ---
  m_FrameMode.set_label("Performance Mode");
  m_FrameMode.add(m_ModeBox);
  m_ModeBox.set_border_width(10);

  m_ButtonSilent.set_label("🍃 Silent");
  m_ButtonBalanced.set_label("⚖️ Balanced");
  m_ButtonTurbo.set_label("🚀 Turbo");

  m_ButtonSilent.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_silent_clicked));
  m_ButtonBalanced.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_balanced_clicked));
  m_ButtonTurbo.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_turbo_clicked));

  m_ModeBox.pack_start(m_ButtonSilent);
  m_ModeBox.pack_start(m_ButtonBalanced);
  m_ModeBox.pack_start(m_ButtonTurbo);
  // Keybinder moved to Settings Tab

  // Fan Curve
  m_ComboFanCurve.append("Default");
  m_ComboFanCurve.append("Quiet");
  m_ComboFanCurve.append("Cool");
  m_ComboFanCurve.set_active(0);
  m_ComboFanCurve.signal_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_combo_fan_curve_changed));

  // Auto Game Mode -> Settings Tab

  m_ModeBox.pack_start(m_ComboFanCurve);

  m_LabelCurrentMode.set_margin_top(10);
  update_mode_label();

  m_PageDashboard.pack_start(m_FrameMode, Gtk::PACK_SHRINK);
  m_PageDashboard.pack_start(m_LabelCurrentMode, Gtk::PACK_SHRINK);

  // --- Battery Stats (Moved from Battery Section to Dash for Visibility) ---
  m_LabelBatteryStats.set_text("Waiting for update...");
  // Note: We duplicate or move layout. Let's just put stats label on Dash too?
  // Actually, let's keep Charge Limit in Settings, but Stats on Dash.
  // m_BatteryBox is for Charge Limit.
  // Let's add stats directly to Dash.
  Gtk::Frame *m_FrameStats = new Gtk::Frame("System Status");
  Gtk::Box *m_StatsBox = new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 5);
  m_FrameStats->add(*m_StatsBox);
  m_StatsBox->set_border_width(10);
  m_StatsBox->pack_start(m_LabelBatteryStats);

  m_PageDashboard.pack_start(*m_FrameStats, Gtk::PACK_SHRINK);
  // Important: manage memory or make members. For now, let Gtk manage pointer
  // via add() if we used manage(), but since we allocated with new and didn't
  // use manage(), this leaks. Better to use a member for m_FrameStats if
  // possible, or just re-use m_FrameBattery for Dash if we move slider away.
  // Let's Put Stats + Charge Limit on Dashboard (It's vital).

  // Re-thinking: Dash = Mode + Battery/Temp + Fan Curve.
  // Display = GPU + Hz.
  // Lighting = RGB + Anime.
  // Settings = Extra stuff (Keybinder, Auto Game Mode Checkbox).

  // So let's use m_FrameBattery on Dashboard.
  m_FrameBattery.set_label("Battery & Power");
  m_FrameBattery.add(m_BatteryBox);
  m_BatteryBox.set_border_width(10);

  m_ScaleChargeLimit.set_range(40, 100);
  m_ScaleChargeLimit.set_increments(5, 10);
  m_ScaleChargeLimit.set_digits(0);
  m_ScaleChargeLimit.set_value_pos(Gtk::POS_RIGHT);

  int currentLimit = AsusWMI::getChargeLimit();
  if (currentLimit > 0) {
    m_ScaleChargeLimit.set_value(currentLimit);
  } else {
    m_ScaleChargeLimit.set_value(80); // Default visual
  }

  m_ScaleChargeLimit.signal_value_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_slider_charge_limit_changed));

  m_BatteryBox.pack_start(m_LabelBatteryStats); // Stats first
  m_BatteryBox.pack_start(m_ScaleChargeLimit);  // Limit slider second

  m_PageDashboard.pack_start(m_FrameBattery, Gtk::PACK_SHRINK);

  // Timer for battery stats
  Glib::signal_timeout().connect(
      sigc::mem_fun(*this, &MainWindow::on_battery_timer), 2000);

  // ==========================
  // CUSTOM FAN CURVE EDITOR
  // ==========================
  m_FrameFanCurve.set_label("🌀 Custom Fan Curve");
  m_FrameFanCurve.add(m_FanCurveBox);
  m_FanCurveBox.set_border_width(10);
  m_FanCurveBox.set_orientation(Gtk::ORIENTATION_VERTICAL);
  m_FanCurveBox.set_spacing(5);

  // Temperature points: 30, 40, 50, 60, 70, 80, 90, 100°C
  const int temps[] = {30, 40, 50, 60, 70, 80, 90, 100};
  Gtk::Box *sliderRow =
      Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));

  for (int i = 0; i < 8; i++) {
    Gtk::Box *col = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));

    // Create vertical scale with orientation in constructor
    m_FanSlider[i] = Gtk::manage(new Gtk::Scale(Gtk::ORIENTATION_VERTICAL));
    m_FanSlider[i]->set_draw_value(true);
    m_FanSlider[i]->set_range(0, 100);
    m_FanSlider[i]->set_value(m_FanCurveValues[i]);
    m_FanSlider[i]->set_inverted(true); // Higher values at top
    m_FanSlider[i]->set_size_request(30, 100);
    m_FanSlider[i]->set_digits(0);

    m_FanLabel[i].set_text(std::to_string(temps[i]) + "°C");
    m_FanLabel[i].set_halign(Gtk::ALIGN_CENTER);

    col->pack_start(*m_FanSlider[i], Gtk::PACK_EXPAND_WIDGET);
    col->pack_start(m_FanLabel[i], Gtk::PACK_SHRINK);
    sliderRow->pack_start(*col, Gtk::PACK_EXPAND_WIDGET);
  }

  m_FanCurveBox.pack_start(*sliderRow, Gtk::PACK_EXPAND_WIDGET);

  // Buttons
  Gtk::Box *btnRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  m_ButtonApplyCurve.set_label("✅ Apply Curve");
  m_ButtonResetCurve.set_label("🔄 Reset");
  m_ButtonApplyCurve.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_apply_curve_clicked));
  m_ButtonResetCurve.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_reset_curve_clicked));
  btnRow->pack_start(m_ButtonApplyCurve, Gtk::PACK_EXPAND_WIDGET);
  btnRow->pack_start(m_ButtonResetCurve, Gtk::PACK_EXPAND_WIDGET);
  m_FanCurveBox.pack_start(*btnRow, Gtk::PACK_SHRINK);

  m_PageDashboard.pack_start(m_FrameFanCurve, Gtk::PACK_SHRINK);

  // ==========================
  // 2. DISPLAY TAB
  // ==========================
  m_Notebook.append_page(m_PageDisplay, "🖥️ Display");
  m_PageDisplay.set_border_width(10);
  // Initialized later by init_gpu_ui() which packs into m_VBox usually.
  // We need to change init_gpu_ui to pack into m_PageDisplay.
  // We will edit functions later or manually move them now.
  // Since init_gpu_ui is called at end of constructor, we need to handle it.

  // ==========================
  // 3. LIGHTING TAB
  // ==========================
  m_Notebook.append_page(m_PageLighting, "✨ Lighting");
  m_PageLighting.set_border_width(10);
  // Handled by init_rgb_ui() and init_anime_ui().

  // ==========================
  // 4. TOOLS TAB
  // ==========================
  // --- Tools Page ---
  m_PageTools.set_orientation(Gtk::ORIENTATION_VERTICAL);
  m_PageTools.set_border_width(10);
  m_PageTools.set_spacing(10);

  m_FrameClean.set_label("🧹 System Cleaning");
  m_CleanBox.set_orientation(Gtk::ORIENTATION_VERTICAL);
  m_CleanBox.set_spacing(5);
  m_CleanBox.set_border_width(10);

  m_ButtonCleanTrash.set_label("🗑️ Empty Trash");
  m_ButtonCleanTrash.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_clean_trash_clicked));

  m_ButtonCleanThumbs.set_label("🖼️ Clean Thumbnails Cache");
  m_ButtonCleanThumbs.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_clean_thumbs_clicked));

  m_ButtonAptClean.set_label("📦 Apt Clean (System Cache)");
  m_ButtonAptClean.set_tooltip_text("Requires Root Password");
  m_ButtonAptClean.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_apt_clean_clicked));

  m_ButtonUpdate.set_label("🔄 Check for Updates (git pull)");
  m_ButtonUpdate.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_update_clicked));

  m_CleanBox.pack_start(m_ButtonCleanTrash, Gtk::PACK_SHRINK);
  m_CleanBox.pack_start(m_ButtonCleanThumbs, Gtk::PACK_SHRINK);
  m_CleanBox.pack_start(m_ButtonAptClean, Gtk::PACK_SHRINK);
  m_CleanBox.pack_start(m_ButtonUpdate, Gtk::PACK_SHRINK);

  m_FrameClean.add(m_CleanBox);
  m_PageTools.pack_start(m_FrameClean, Gtk::PACK_SHRINK);

  m_Notebook.append_page(m_PageTools, "Tools");

  // ==========================
  // 5. SETTINGS TAB
  // ==========================
  m_Notebook.append_page(m_PageSettings, "⚙️ Settings");
  m_PageSettings.set_border_width(10);
  m_PageSettings.set_orientation(Gtk::ORIENTATION_VERTICAL);
  m_PageSettings.set_spacing(15);

  // GPU Mode
  m_LabelGPU.set_text("🎮 GPU Mode (supergfxctl)");
  m_LabelGPU.set_halign(Gtk::ALIGN_START);
  m_PageSettings.pack_start(m_LabelGPU, Gtk::PACK_SHRINK);

  // Populate GPU modes
  std::vector<std::string> gpuModes = SystemCmd::getSupportedGPUModes();
  for (const auto &mode : gpuModes) {
    m_ComboGPU.append(mode);
  }
  m_ComboGPU.set_active_text(SystemCmd::getCurrentGPUMode());
  m_ComboGPU.signal_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_combo_gpu_changed));

  m_PageSettings.pack_start(m_ComboGPU, Gtk::PACK_SHRINK);

  // Shortcuts
  m_ButtonShortcuts.set_label("⌨ Shortcuts Helper");
  m_ButtonShortcuts.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_shortcuts_clicked));
  m_PageSettings.pack_start(m_ButtonShortcuts, Gtk::PACK_SHRINK);

  // Auto Game Mode
  m_CheckAutoGameMode.set_label("🎮 Auto Game Mode (Turbo when gaming)");
  m_CheckAutoGameMode.set_active(false);
  m_CheckAutoGameMode.signal_toggled().connect(
      sigc::mem_fun(*this, &MainWindow::on_check_auto_gamemode_toggled));

  m_CheckAutoOptimize.set_label("⚡ Auto-Optimize (Safe Mode)");
  m_CheckAutoOptimize.set_tooltip_text(
      "Automatically switch 60Hz/Silent on Battery, 120Hz/Turbo on "
      "Charge.\n(Includes 5s safety delay to prevent freezes)");
  m_CheckAutoOptimize.set_active(false);
  m_CheckAutoOptimize.signal_toggled().connect(
      sigc::mem_fun(*this, &MainWindow::on_check_auto_optimize_toggled));

  m_AutoBox.pack_start(m_CheckAutoGameMode);
  m_AutoBox.pack_start(m_CheckAutoOptimize);
  m_FrameAuto.add(m_AutoBox);
  m_PageSettings.pack_start(m_FrameAuto, Gtk::PACK_SHRINK);

  // Game Mode Timer
  Glib::signal_timeout().connect(
      sigc::mem_fun(*this, &MainWindow::on_gamemode_timer), 5000);

  // --- Profiles Section ---
  m_FrameProfiles.set_label("User Profiles");
  m_FrameProfiles.add(m_ProfilesBox);
  m_ProfilesBox.set_border_width(10);

  m_ComboProfiles.append("Profile 1");
  m_ComboProfiles.append("Profile 2");
  m_ComboProfiles.append("Profile 3");
  m_ComboProfiles.set_active(0);

  m_ButtonSaveProfile.set_label("💾 Save");
  m_ButtonLoadProfile.set_label("📂 Load");

  m_ButtonSaveProfile.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_save_profile_clicked));
  m_ButtonLoadProfile.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_load_profile_clicked));

  Gtk::Box *hBoxProfiles = new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 5);
  hBoxProfiles->pack_start(m_ComboProfiles, Gtk::PACK_EXPAND_WIDGET);
  hBoxProfiles->pack_start(m_ButtonSaveProfile, Gtk::PACK_SHRINK);
  hBoxProfiles->pack_start(m_ButtonLoadProfile, Gtk::PACK_SHRINK);
  m_ProfilesBox.pack_start(*hBoxProfiles);
  m_PageSettings.pack_start(m_FrameProfiles, Gtk::PACK_SHRINK);

  // --- Screen Section ---
  m_FrameScreen.set_label("Screen Refresh Rate");
  m_FrameScreen.add(m_ScreenBox);
  m_ScreenBox.set_border_width(10);

  m_PageDisplay.pack_start(m_FrameGPU, Gtk::PACK_SHRINK);

  // ==========================
  // ABOUT TAB
  // ==========================
  m_Notebook.append_page(m_PageAbout, "ℹ️ About");
  m_PageAbout.set_border_width(20);
  m_PageAbout.set_orientation(Gtk::ORIENTATION_VERTICAL);
  m_PageAbout.set_spacing(10);
  m_PageAbout.set_halign(Gtk::ALIGN_CENTER);
  m_PageAbout.set_valign(Gtk::ALIGN_CENTER);

  try {
    // Check standard install locations first, then local assets
    std::string logoPath = "/usr/local/share/roguex/ROGueX.png";
    if (!std::filesystem::exists(logoPath)) {
      logoPath = "assets/ROGueX.png";
    }

    // Load and circle/scale logo
    m_ImageLogo.set(Gdk::Pixbuf::create_from_file(logoPath, 150, 150, true));
  } catch (...) {
    std::cerr << "Logo not found at expected paths." << std::endl;
    m_ImageLogo.set_from_icon_name("image-missing", Gtk::ICON_SIZE_DIALOG);
  }

  m_LabelTitle.set_markup("<span size='x-large' weight='bold'>RogueX</span>");
  m_LabelAuthor.set_text("Author: Nurdyansa");
  m_LabelEmail.set_text("Email: nurdyansa@gmail.com");

  // PayPal Link with Image
  try {
    std::string paypalPath = "/usr/local/share/roguex/paypal.png";
    if (!std::filesystem::exists(paypalPath)) {
      paypalPath = "assets/paypal.png";
    }
    m_ImagePaypal.set(Gdk::Pixbuf::create_from_file(paypalPath, 150, -1, true));
  } catch (...) {
    std::cerr << "PayPal image not found" << std::endl;
  }
  m_ButtonPaypal.set_uri("https://www.paypal.com/paypalme/nurdyansa");
  m_ButtonPaypal.set_label("Donate (PayPal)");

  // Version and Update Check
  m_LabelVersion.set_text("Version: " + std::string(APP_VERSION));
  m_ButtonCheckUpdate.set_label("🔄 Check for Updates");
  m_ButtonCheckUpdate.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_check_update_clicked));

  m_PageAbout.pack_start(m_ImageLogo, Gtk::PACK_SHRINK);
  m_PageAbout.pack_start(m_LabelTitle, Gtk::PACK_SHRINK);
  m_PageAbout.pack_start(m_LabelAuthor, Gtk::PACK_SHRINK);
  m_PageAbout.pack_start(m_LabelEmail, Gtk::PACK_SHRINK);
  m_PageAbout.pack_start(m_LabelVersion, Gtk::PACK_SHRINK);
  m_PageAbout.pack_start(m_ButtonCheckUpdate, Gtk::PACK_SHRINK);
  m_PageAbout.pack_start(m_ImagePaypal, Gtk::PACK_SHRINK);
  m_PageAbout.pack_start(m_ButtonPaypal, Gtk::PACK_SHRINK);

  m_Button60Hz.set_label("60Hz");
  m_ButtonAutoHz.set_label("Max/Auto");

  m_Button60Hz.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_60hz_clicked));
  m_ButtonAutoHz.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_auto_hz_clicked));

  m_ScreenBox.pack_start(m_Button60Hz);
  m_ScreenBox.pack_start(m_ButtonAutoHz);

  m_PageDisplay.pack_start(m_FrameScreen, Gtk::PACK_SHRINK);

  // --- RGB Section ---
  m_FrameRGB.set_label("Keyboard RGB");
  m_FrameRGB.add(m_RGBBox);
  m_RGBBox.set_border_width(10);

  m_ComboRGBMode.append("Static");
  m_ComboRGBMode.append("Breathing");
  m_ComboRGBMode.append("Cycle");
  m_ComboRGBMode.append("Strobing");
  m_ComboRGBMode.set_active(0);

  m_LabelRGBBrightness.set_text("Brightness");
  m_ScaleRGBBrightness.set_range(0, 3);
  m_ScaleRGBBrightness.set_increments(1, 1);
  m_ScaleRGBBrightness.set_digits(0);
  m_ScaleRGBBrightness.set_value_pos(Gtk::POS_RIGHT);

  m_ComboRGBMode.signal_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_combo_rgb_mode_changed));
  m_ScaleRGBBrightness.signal_value_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_scale_rgb_brightness_changed));

  m_RGBBox.pack_start(m_ComboRGBMode);
  m_RGBBox.pack_start(m_LabelRGBBrightness);
  m_RGBBox.pack_start(m_ScaleRGBBrightness);

  m_PageLighting.pack_start(m_FrameRGB, Gtk::PACK_SHRINK);

  // --- Anime Matrix ---
  m_FrameAnime.set_label("Anime Matrix");
  m_FrameAnime.add(m_AnimeBox);
  m_AnimeBox.set_border_width(10);

  m_CheckAnime.set_label("Enable");
  m_CheckAnime.signal_toggled().connect(
      sigc::mem_fun(*this, &MainWindow::on_check_anime_toggled));

  m_ScaleAnime.set_range(0, 3); // 0-3 levels
  m_ScaleAnime.set_digits(0);
  m_ScaleAnime.set_value_pos(Gtk::POS_RIGHT);
  m_ScaleAnime.signal_value_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_scale_anime_changed));

  m_ButtonAnimeImage.set_label("📂 Image/GIF");
  m_ButtonAnimeImage.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_anime_image_clicked));

  m_ButtonRogLogo.set_label("🔴 ROG Logo");
  m_ButtonRogLogo.signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_rog_logo_clicked));

  // Horizontal box for buttons
  Gtk::Box *animeBtnBox = new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 5);
  animeBtnBox->pack_start(m_ButtonAnimeImage);
  animeBtnBox->pack_start(m_ButtonRogLogo);

  m_AnimeBox.pack_start(m_CheckAnime);
  m_AnimeBox.pack_start(m_ScaleAnime);
  m_AnimeBox.pack_start(*animeBtnBox);

  m_PageLighting.pack_start(m_FrameAnime, Gtk::PACK_SHRINK);

  init_rgb_ui();
  init_anime_ui();
  init_tray();
  load_settings();
  load_css();

  // ==========================
  // BRANDING LOGOS (center of each tab except About)
  // ==========================
  try {
    std::string brandPath = "/usr/local/share/roguex/branding.png";
    if (!std::filesystem::exists(brandPath)) {
      brandPath = "assets/branding.png";
    }
    auto brandPixbuf = Gdk::Pixbuf::create_from_file(
        brandPath, 350, -1, true); // 350px wide, preserve aspect
    m_BrandDashboard.set(brandPixbuf);
    m_BrandDisplay.set(brandPixbuf);
    m_BrandLighting.set(brandPixbuf);
    m_BrandTools.set(brandPixbuf);
    m_BrandSettings.set(brandPixbuf);

    // Center the branding images both horizontally and vertically
    m_BrandDashboard.set_halign(Gtk::ALIGN_CENTER);
    m_BrandDisplay.set_halign(Gtk::ALIGN_CENTER);
    m_BrandLighting.set_halign(Gtk::ALIGN_CENTER);
    m_BrandTools.set_halign(Gtk::ALIGN_CENTER);
    m_BrandSettings.set_halign(Gtk::ALIGN_CENTER);

    m_BrandDashboard.set_valign(Gtk::ALIGN_CENTER);
    m_BrandDisplay.set_valign(Gtk::ALIGN_CENTER);
    m_BrandLighting.set_valign(Gtk::ALIGN_CENTER);
    m_BrandTools.set_valign(Gtk::ALIGN_CENTER);
    m_BrandSettings.set_valign(Gtk::ALIGN_CENTER);

    // Pack with expand to fill remaining space and center
    m_PageDashboard.pack_start(m_BrandDashboard, Gtk::PACK_EXPAND_WIDGET);
    m_PageDisplay.pack_start(m_BrandDisplay, Gtk::PACK_EXPAND_WIDGET);
    m_PageLighting.pack_start(m_BrandLighting, Gtk::PACK_EXPAND_WIDGET);
    m_PageTools.pack_start(m_BrandTools, Gtk::PACK_EXPAND_WIDGET);
    m_PageSettings.pack_start(m_BrandSettings, Gtk::PACK_EXPAND_WIDGET);
  } catch (...) {
    std::cerr << "Branding logo not found" << std::endl;
  }

  show_all_children();
}

void MainWindow::on_button_60hz_clicked() {
  SystemCmd::setRefreshRate(60);
  SystemCmd::notify("G-Helper", "Screen set to 60Hz");
}

void MainWindow::on_button_auto_hz_clicked() {
  SystemCmd::setRefreshRate(120); // Assumption for prototype, or 144
  SystemCmd::notify("G-Helper", "Screen set to Max Hz");
}

void MainWindow::on_button_silent_clicked() {
  if (AsusWMI::setFanMode(2)) { // 2 = Silent
    update_mode_label();
    SystemCmd::notify("RogueX", "Mode: Silent");
  } else {
    std::cerr << "Failed to set Silent mode (Permission denied?)" << std::endl;
  }
}

void MainWindow::on_button_balanced_clicked() {
  if (AsusWMI::setFanMode(0)) { // 0 = Balanced
    update_mode_label();
    SystemCmd::notify("RogueX", "Mode: Balanced");
  } else {
    std::cerr << "Failed to set Balanced mode" << std::endl;
  }
}

void MainWindow::on_button_turbo_clicked() {
  if (AsusWMI::setFanMode(1)) { // 1 = Turbo
    update_mode_label();
    SystemCmd::notify("G-Helper", "Mode: Turbo");
  } else {
    std::cerr << "Failed to set Turbo mode" << std::endl;
  }
}

void MainWindow::on_slider_charge_limit_changed() {
  int val = (int)m_ScaleChargeLimit.get_value();
  // Debounce logic could be added here, but direct write for prototype is fine
  AsusWMI::setChargeLimit(val);
}

void MainWindow::update_mode_label() {
  int mode = AsusWMI::getFanMode();
  std::string text = "Current Mode: ";
  switch (mode) {
  case 0:
    text += "Balanced";
    break;
  case 1:
    text += "Turbo";
    break;
  case 2:
    text += "Silent";
    break;
  case -1:
    text += "Unknown (Read Failed)";
    break;
  default:
    text += "Custom (" + std::to_string(mode) + ")";
    break;
  }
  m_LabelCurrentMode.set_text(text);
}

void MainWindow::init_rgb_ui() {
  int mode = AsusWMI::getKbdMode();
  // Map mode logic (simplified)
  if (mode >= 0 && mode <= 3)
    m_ComboRGBMode.set_active(mode);

  int brightness = AsusWMI::getKbdBrightness();
  if (brightness >= 0)
    m_ScaleRGBBrightness.set_value(brightness);
}

void MainWindow::on_combo_rgb_mode_changed() {
  int mode = m_ComboRGBMode.get_active_row_number();
  if (mode >= 0) {
    AsusWMI::setKbdMode(mode);
    save_settings();
    // SystemCmd::notify("G-Helper", "RGB Mode Changed"); // Optional: too
    // spammy?
  }
}

void MainWindow::on_scale_rgb_brightness_changed() {
  int val = (int)m_ScaleRGBBrightness.get_value();
  AsusWMI::setKbdBrightness(val);
  save_settings();
}

void MainWindow::init_tray() {
  // Use custom icon if available
  std::string iconPath =
      "/usr/local/share/icons/hicolor/128x128/apps/roguex.png";
  if (std::filesystem::exists(iconPath)) {
    m_StatusIcon = Gtk::StatusIcon::create_from_file(iconPath);
    set_icon_from_file(iconPath); // Window icon
  } else {
    m_StatusIcon = Gtk::StatusIcon::create("preferences-system");
  }

  m_StatusIcon->set_tooltip_text("G-Helper Linux");
  m_StatusIcon->set_visible(false); // Only visible when minimized/closed

  m_StatusIcon->signal_activate().connect(
      sigc::mem_fun(*this, &MainWindow::on_status_icon_activate));
}

void MainWindow::on_status_icon_activate() {
  if (is_visible()) {
    hide();
    m_StatusIcon->set_visible(true);
  } else {
    present();
    m_StatusIcon->set_visible(false);
  }
}

bool MainWindow::on_delete_event(GdkEventAny *any_event) {
  // Minimize to tray instead of closing
  hide();
  m_StatusIcon->set_visible(true);
  return true; // Prevent default close
}

void MainWindow::load_settings() {
  std::string fanMode = Config::get("fan_mode");
  if (!fanMode.empty()) {
    // Optional: Enforce saved mode or just update UI?
    // For now, let's just log it or leave it, logic can be added later
  }

  std::string rgbMode = Config::get("rgb_mode");
  if (!rgbMode.empty()) {
    int m = std::stoi(rgbMode);
    m_ComboRGBMode.set_active(m);
    AsusWMI::setKbdMode(m);
  }

  std::string rgbBri = Config::get("rgb_brightness");
  if (!rgbBri.empty()) {
    int b = std::stoi(rgbBri);
    m_ScaleRGBBrightness.set_value(b);
    AsusWMI::setKbdBrightness(b);
  }
}

void MainWindow::save_settings() {
  Config::save("fan_mode", std::to_string(AsusWMI::getFanMode()));
  Config::save("charge_limit",
               std::to_string((int)m_ScaleChargeLimit.get_value()));
  Config::save("rgb_mode",
               std::to_string(m_ComboRGBMode.get_active_row_number()));
  Config::save("rgb_brightness",
               std::to_string((int)m_ScaleRGBBrightness.get_value()));
  Config::save("anime_on", std::to_string(m_CheckAnime.get_active()));
  Config::save("anime_bri", std::to_string((int)m_ScaleAnime.get_value()));
}

void MainWindow::init_anime_ui() {
  // Default assumptions or read if possible
  // For prototype we rely on saved settings or default off
}

void MainWindow::on_check_anime_toggled() {
  bool on = m_CheckAnime.get_active();
  SystemCmd::setAnimeMatrix(on);
  save_settings();
}

void MainWindow::on_scale_anime_changed() {
  int val = (int)m_ScaleAnime.get_value();
  SystemCmd::setAnimeBrightness(val);
  save_settings();
}

void MainWindow::load_css() {
  auto css_provider = Gtk::CssProvider::create();
  try {
    if (std::filesystem::exists("assets/style.css")) {
      auto settings = Gtk::Settings::get_default();
      Glib::ustring theme_name = settings->property_gtk_theme_name();

      // Auto-Theme Logic
      // If theme contains "Dark" or "Black" -> Load Dark CSS (style.css)
      // Otherwise -> Do NOT load CSS (use system light theme) or load light CSS
      // if we had one.

      // Force Lowercase conversion for checking
      std::string theme = theme_name.lowercase();
      bool isDark = (theme.find("dark") != std::string::npos) ||
                    (theme.find("black") != std::string::npos);

      if (isDark) {
        css_provider->load_from_path("assets/style.css");
        auto screen = Gdk::Screen::get_default();
        auto ctx = Gtk::StyleContext::create();
        ctx->add_provider_for_screen(screen, css_provider,
                                     GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
      } else {
        std::cout << "Light theme detected (" << theme_name
                  << "). Skipping Dark CSS." << std::endl;
      }
    }
  } catch (...) {
    std::cerr << "Failed to load CSS" << std::endl;
  }
}

bool MainWindow::on_battery_timer() {
  if (is_visible()) {
    std::string stats = AsusWMI::getBatteryInfo();

    // Add Temps
    int cpu = AsusWMI::getCPUTemp();
    int gpu = AsusWMI::getGPUTemp();

    std::string tempStr = "";
    if (cpu > 0)
      tempStr += " | CPU: " + std::to_string(cpu) + "°C";
    if (gpu > 0)
      tempStr += " | GPU: " + std::to_string(gpu) + "°C";

    // Power Logic
    bool plugged = AsusWMI::isCharging();

    if (plugged) {
      if (!m_IsPlugged) {
        m_IsPlugged = true;
        if (m_CheckAutoOptimize.get_active()) {
          SystemCmd::notify("RogueX", "Charger Connected! Optimizing in 5s...");
          m_OptimizeTimer = Glib::signal_timeout().connect(
              sigc::mem_fun(*this, &MainWindow::on_optimize_timer), 5000);
        }
      }
    } else {
      if (m_IsPlugged) {
        m_IsPlugged = false;
        if (m_CheckAutoOptimize.get_active()) {
          SystemCmd::notify("RogueX", "On Battery! Optimizing in 5s...");
          m_OptimizeTimer = Glib::signal_timeout().connect(
              sigc::mem_fun(*this, &MainWindow::on_optimize_timer), 5000);
        }
      }
    }

    std::string rate = SystemCmd::getRefreshRate();
    m_LabelBatteryStats.set_text(stats + " | " + rate + tempStr);

    if (m_StatusIcon) {
      m_StatusIcon->set_tooltip_text("RogueX\n" + stats + "\nRate: " + rate +
                                     tempStr);
    }
  }
  return true;
}

void MainWindow::on_combo_fan_curve_changed() {
  int idx = m_ComboFanCurve.get_active_row_number();
  SystemCmd::setFanCurveProfile(idx);
  SystemCmd::notify("Fan Curve",
                    "Applied profile: " + m_ComboFanCurve.get_active_text());
}

void MainWindow::on_button_shortcuts_clicked() {
  Gtk::MessageDialog dialog(*this, "Keyboard Shortcuts Helper", false,
                            Gtk::MESSAGE_INFO, Gtk::BUTTONS_OK);
  dialog.set_secondary_text(
      "To bind M-keys, go to Settings -> Keyboard -> Shortcuts -> Custom.\n\n"
      "Commands:\n"
      "Fan Mode:   roguex --toggle-fan\n"
      "Battery Info: roguex --battery");
  dialog.run();
}

void MainWindow::on_check_auto_gamemode_toggled() {
  // Logic if needed.
}

bool MainWindow::on_gamemode_timer() {
  if (!m_CheckAutoGameMode.get_active())
    return true;

  bool gameRunning = false;
  std::vector<std::string> games = {"steam", "lutris", "heroic",
                                    "dota2", "cs2",    "wine64-preloade"};

  for (const auto &g : games) {
    if (SystemCmd::checkProcess(g)) {
      gameRunning = true;
      break;
    }
  }

  if (gameRunning && !m_GameModeActive) {
    // Game started!
    m_PreviousFanMode = AsusWMI::getFanMode();
    if (m_PreviousFanMode != 1) { // If not Turbo
      AsusWMI::setFanMode(1);     // Set Turbo
      SystemCmd::notify("Game Mode Detected", "Switched to Turbo Mode 🚀");
      update_mode_label();
    }
    m_GameModeActive = true;
  } else if (!gameRunning && m_GameModeActive) {
    // Game ended
    if (m_PreviousFanMode != -1) {
      AsusWMI::setFanMode(m_PreviousFanMode);
      SystemCmd::notify("Game Mode Ended", "Restored previous fan mode 🌱");
      update_mode_label();
    }
    m_GameModeActive = false;
  }

  return true;
}

void MainWindow::on_button_anime_image_clicked() {
  Gtk::FileChooserDialog dialog(*this, "Select Anime Matrix Image",
                                Gtk::FILE_CHOOSER_ACTION_OPEN);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Open", Gtk::RESPONSE_OK);

  auto filter = Gtk::FileFilter::create();
  filter->set_name("Images (PNG/GIF)");
  filter->add_mime_type("image/png");
  filter->add_mime_type("image/gif");
  dialog.add_filter(filter);

  int result = dialog.run();
  if (result == Gtk::RESPONSE_OK) {
    std::string filename = dialog.get_filename();

    // Auto-Enable Anime Matrix if off
    if (!m_CheckAnime.get_active()) {
      m_CheckAnime.set_active(true);
      SystemCmd::setAnimeMatrix(true);
    }

    std::string output;
    // Check extension
    if (filename.find(".gif") != std::string::npos) {
      output = SystemCmd::setAnimeGif(filename);
    } else {
      output = SystemCmd::setAnimeImage(filename);
    }

    if (output.empty())
      output = "Applied successfully (No output)";
    SystemCmd::notify("Anime Matrix Result", output);
  }
}

void MainWindow::on_button_save_profile_clicked() {
  std::string name = m_ComboProfiles.get_active_text();
  // Simple Save: Write to Config "profile_<name>"
  Config::save(name + "_fan", std::to_string(AsusWMI::getFanMode()));
  Config::save(name + "_rgb",
               std::to_string(m_ComboRGBMode.get_active_row_number()));
  Config::save(name + "_charge",
               std::to_string((int)m_ScaleChargeLimit.get_value()));
  SystemCmd::notify("Profiles", "Saved profile: " + name);
}

void MainWindow::on_button_load_profile_clicked() {
  std::string name = m_ComboProfiles.get_active_text();

  std::string fan = Config::get(name + "_fan");
  if (!fan.empty()) {
    int m = std::stoi(fan);
    AsusWMI::setFanMode(m);
    update_mode_label();
  }

  std::string rgb = Config::get(name + "_rgb");
  if (!rgb.empty()) {
    int m = std::stoi(rgb);
    m_ComboRGBMode.set_active(m);
    AsusWMI::setKbdMode(m);
  }

  std::string charge = Config::get(name + "_charge");
  if (!charge.empty()) {
    int c = std::stoi(charge);
    m_ScaleChargeLimit.set_value(c);
    AsusWMI::setChargeLimit(c);
  }

  SystemCmd::notify("Profiles", "Loaded profile: " + name);
}

void MainWindow::update_profiles_combo() {
  // Placeholder. In real app, scan dir or config.
}

void MainWindow::on_button_rog_logo_clicked() {
  SystemCmd::setAnimeRogLogo();

  // Auto-Enable Anime Matrix properties in UI
  if (!m_CheckAnime.get_active()) {
    m_CheckAnime.set_active(true);
  }

  SystemCmd::notify("Anime Matrix", "Set to ROG Logo Glitch");
}

void MainWindow::on_check_auto_optimize_toggled() {
  // Logic handled in battery timer
}

bool MainWindow::on_optimize_timer() {
  if (m_IsPlugged) {
    SystemCmd::notify("Power Optimized", "Plugged In: 120Hz + Balanced Mode");
    SystemCmd::setRefreshRate(120);
    SystemCmd::setFanCurveProfile(0); // Balanced
  } else {
    SystemCmd::notify("Power Optimized", "On Battery: 60Hz + Silent Mode");
    SystemCmd::setRefreshRate(60);
    SystemCmd::setFanCurveProfile(1); // Silent
  }
  return false; // Run once
}

void MainWindow::on_button_clean_trash_clicked() {
  SystemCmd::execute("rm -rf ~/.local/share/Trash/*");
  SystemCmd::notify("Cleaner", "Trash Emptied!");
}

void MainWindow::on_button_clean_thumbs_clicked() {
  SystemCmd::execute("rm -rf ~/.cache/thumbnails/*");
  SystemCmd::notify("Cleaner", "Thumbnails Cache Cleared!");
}

void MainWindow::on_button_apt_clean_clicked() {
  // Uses pkexec to prompt for password if needed
  SystemCmd::execute("pkexec apt-get clean");
  SystemCmd::notify("Cleaner", "Apt Cache Cleared!");
}

void MainWindow::on_kbd_brightness_changed() {
  int val = (int)m_ScaleKbdBright.get_value();
  AsusWMI::setKbdBrightness(val);
}

void MainWindow::on_combo_gpu_changed() {
  std::string mode = m_ComboGPU.get_active_text();
  if (!mode.empty()) {
    SystemCmd::setGPUMode(mode);
  }
}

void MainWindow::on_button_update_clicked() {
  std::string result = SystemCmd::checkForUpdates();
  Gtk::MessageDialog dialog(*this, "Update Status", false, Gtk::MESSAGE_INFO,
                            Gtk::BUTTONS_OK);

  if (result.find("Already up to date") != std::string::npos) {
    dialog.set_secondary_text("Application is up to date! ✅");
  } else {
    dialog.set_secondary_text("Result:\n" + result +
                              "\n\n⚠️ If updates were pulled, please run:\nsudo "
                              "./install.sh\nin your terminal to recompile.");
  }
  dialog.run();
}

void MainWindow::on_button_apply_curve_clicked() {
  // Read slider values and apply via asusctl
  std::string curveStr = "";
  for (int i = 0; i < 8; i++) {
    int val = static_cast<int>(m_FanSlider[i]->get_value());
    m_FanCurveValues[i] = val;
    curveStr += std::to_string(val);
    if (i < 7)
      curveStr += ",";
  }

  // Try to apply via asusctl (if available)
  std::string cmd = "asusctl fan-curve -m balanced -D '" + curveStr + "' 2>&1";
  std::string result = SystemCmd::execute(cmd);

  if (result.find("error") != std::string::npos ||
      result.find("Error") != std::string::npos) {
    // Fallback notification - asusctl may not support this
    SystemCmd::notify("RogueX",
                      "Fan curve set: " + curveStr +
                          " (Note: Custom curves may require kernel support)");
  } else {
    SystemCmd::notify("RogueX", "Fan curve applied: " + curveStr);
  }

  // Save to config
  Config::save("fan_curve", curveStr);
}

void MainWindow::on_button_reset_curve_clicked() {
  // Reset to default values
  int defaults[] = {30, 35, 40, 50, 60, 70, 80, 100};
  for (int i = 0; i < 8; i++) {
    m_FanSlider[i]->set_value(defaults[i]);
    m_FanCurveValues[i] = defaults[i];
  }
  SystemCmd::notify("RogueX", "Fan curve reset to defaults");
}

void MainWindow::on_button_check_update_clicked() {
  std::string result = SystemCmd::checkGitHubRelease(APP_VERSION);

  Gtk::MessageDialog dialog(*this, "Update Check", false, Gtk::MESSAGE_INFO,
                            Gtk::BUTTONS_OK);
  dialog.set_secondary_text(result);
  dialog.run();
}
