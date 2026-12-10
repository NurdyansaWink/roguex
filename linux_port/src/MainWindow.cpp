#include "MainWindow.h"
#include "AnimeTextRenderer.h"
#include "AsusWMI.h"
#include "NativeAsusUsb.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace {

std::string autostartDesktopPath() {
  const char *xdg = std::getenv("XDG_CONFIG_HOME");
  std::string base;
  if (xdg && xdg[0] != '\0')
    base = xdg;
  else if (const char *home = std::getenv("HOME"))
    base = std::string(home) + "/.config";
  else
    return "";
  return base + "/autostart/roguex.desktop";
}

std::string rgbaToHex(const Gdk::RGBA &c) {
  int r = std::clamp(static_cast<int>(c.get_red() * 255.0 + 0.5), 0, 255);
  int g = std::clamp(static_cast<int>(c.get_green() * 255.0 + 0.5), 0, 255);
  int b = std::clamp(static_cast<int>(c.get_blue() * 255.0 + 0.5), 0, 255);
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%02x%02x%02x", r, g, b);
  return std::string(buf);
}

Gdk::RGBA hexToRgba(const std::string &hex) {
  Gdk::RGBA c("#e11d48");
  if (hex.size() == 6)
    c.set("#" + hex);
  return c;
}

std::vector<std::string> splitPipe(const std::string &s) {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, '|')) {
    if (!item.empty())
      out.push_back(item);
  }
  return out;
}

std::string joinPipe(const std::vector<std::string> &items) {
  std::string out;
  for (size_t i = 0; i < items.size(); ++i) {
    if (i > 0)
      out += "|";
    out += items[i];
  }
  return out;
}

} // namespace

MainWindow::MainWindow(const std::string &themeOverride,
                       const std::string &initialPage, bool startMinimized)
    : m_Alive(std::make_shared<std::atomic<bool>>(true)),
      m_StartMinimized(startMinimized), m_ThemeOverride(themeOverride),
      m_RootHBox(Gtk::ORIENTATION_HORIZONTAL, 0),
      m_SidebarBox(Gtk::ORIENTATION_VERTICAL, 6),
      m_PageOverview(Gtk::ORIENTATION_VERTICAL, 14),
      m_PageThermal(Gtk::ORIENTATION_VERTICAL, 14),
      m_PageDisplay(Gtk::ORIENTATION_VERTICAL, 14),
      m_RateBtnBox(Gtk::ORIENTATION_HORIZONTAL, 8),
      m_PageLighting(Gtk::ORIENTATION_VERTICAL, 10),
      m_PageSystem(Gtk::ORIENTATION_VERTICAL, 14) {

  m_LoadingUI = true;
  Config::load();

  set_title("RogueX - Control Center");
  set_default_size(940, 660);
  set_size_request(780, 560);
  get_style_context()->add_class("roguex-window");

  try {
    std::string iconPath =
        "/usr/local/share/icons/hicolor/128x128/apps/roguex.png";
    if (!fs::exists(iconPath))
      iconPath = resolve_asset("icon.png");
    if (fs::exists(iconPath))
      set_icon_from_file(iconPath);
  } catch (const std::exception &e) {
    std::cerr << "Window icon error: " << e.what() << std::endl;
  }

  // Stack transitions
  m_Stack.set_transition_type(Gtk::STACK_TRANSITION_TYPE_CROSSFADE);
  m_Stack.set_transition_duration(140);

  build_sidebar();
  build_page_overview();
  build_page_thermal();
  build_page_display();
  build_page_lighting();
  build_page_system();

  m_RootHBox.pack_start(m_SidebarBox, Gtk::PACK_SHRINK);
  m_RootHBox.pack_start(m_Stack, Gtk::PACK_EXPAND_WIDGET);
  add(m_RootHBox);

  // Sync hardware states & saved preferences BEFORE releasing m_LoadingUI
  m_IsPlugged = AsusWMI::isOnAC();
  init_rgb_ui();
  init_anime_ui();
  load_settings();
  init_tray();

  std::string themeMode =
      !m_ThemeOverride.empty() ? m_ThemeOverride : Config::get("ui_theme", "auto");
  if (themeMode == "dark")
    m_ComboTheme.set_active(2);
  else if (themeMode == "light")
    m_ComboTheme.set_active(1);
  else
    m_ComboTheme.set_active(0);
  apply_theme(themeMode);

  m_LoadingUI = false;

  update_oneshot_button_style();
  refresh_cached_display_and_gpu();
  if (m_StartMinimized && Config::getBool("restore_on_boot", true)) {
    apply_startup_restore();
  }

  update_anime_preview();
  on_telemetry_timer();
  refresh_cache_sizes_async();

  show_all_children();
  // Gtk::Stack only switches to realized/visible children, so select page after show_all_children()
  switch_page(initialPage);
  signal_show().connect([this]() { sync_timers(); });
  signal_hide().connect([this]() { sync_timers(); });
  sync_timers();
}

MainWindow::~MainWindow() {
  if (m_Alive)
    m_Alive->store(false);
  m_TelemetryTimer.disconnect();
  m_GameModeTimer.disconnect();
  m_OptimizeTimer.disconnect();
  m_ChargeDebounceTimer.disconnect();
  m_ScreenBriDebounceTimer.disconnect();
  m_PreviewTimer.disconnect();

  // Always join in-process Native USB thread cleanly to avoid std::terminate.
  // Only kill external asusctl playback when the user explicitly chose "Stop AniMe & Quit".
  if (m_StopAnimeOnQuit) {
    SystemCmd::clearAnimeDisplay();
  } else if (NativeAnimeUsb::isPlaybackRunning()) {
    std::string err;
    NativeAnimeUsb::clearDisplay(err);
  }
}

std::string MainWindow::resolve_asset(const std::string &filename) const {
  std::string sysPath = "/usr/local/share/roguex/" + filename;
  if (fs::exists(sysPath))
    return sysPath;
  return "assets/" + filename;
}

Gtk::Button *MainWindow::make_icon_button(const std::string &iconName,
                                          const std::string &labelText,
                                          const std::string &cssClass) {
  auto *btn = Gtk::manage(new Gtk::Button());
  auto *box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  if (!iconName.empty()) {
    auto *img = Gtk::manage(new Gtk::Image());
    img->set_from_icon_name(iconName, Gtk::ICON_SIZE_MENU);
    box->pack_start(*img, Gtk::PACK_SHRINK);
  }
  if (!labelText.empty()) {
    auto *lbl = Gtk::manage(new Gtk::Label(labelText));
    lbl->set_halign(Gtk::ALIGN_START);
    box->pack_start(*lbl, Gtk::PACK_EXPAND_WIDGET);
  }
  btn->add(*box);
  if (!cssClass.empty())
    btn->get_style_context()->add_class(cssClass);
  return btn;
}

Gtk::Box *MainWindow::make_card(const std::string &title, Gtk::Box *&bodyOut) {
  auto *card = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 10));
  card->get_style_context()->add_class("card");

  if (!title.empty()) {
    auto *lbl = Gtk::manage(new Gtk::Label(title));
    lbl->set_halign(Gtk::ALIGN_START);
    lbl->get_style_context()->add_class("card-title");
    card->pack_start(*lbl, Gtk::PACK_SHRINK);
  }

  bodyOut = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 10));
  card->pack_start(*bodyOut, Gtk::PACK_EXPAND_WIDGET);
  return card;
}

void MainWindow::set_temp_color_class(Gtk::Widget &w, int tempC) {
  auto ctx = w.get_style_context();
  ctx->remove_class("temp-cool");
  ctx->remove_class("temp-warm");
  ctx->remove_class("temp-hot");
  if (tempC <= 0)
    return;
  if (tempC >= 80)
    ctx->add_class("temp-hot");
  else if (tempC >= 65)
    ctx->add_class("temp-warm");
  else
    ctx->add_class("temp-cool");
}

// ==========================
// SIDEBAR & THEME ENGINE
// ==========================

void MainWindow::build_sidebar() {
  m_SidebarBox.set_size_request(198, -1);
  m_SidebarBox.get_style_context()->add_class("sidebar");

  // Compact Brand Header
  auto *brandRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  brandRow->set_margin_bottom(12);
  try {
    std::string iconPath = resolve_asset("icon.png");
    if (!fs::exists(iconPath))
      iconPath = "/usr/local/share/icons/hicolor/128x128/apps/roguex.png";
    if (fs::exists(iconPath)) {
      auto *img = Gtk::manage(new Gtk::Image(
          Gdk::Pixbuf::create_from_file(iconPath, 30, 30, true)));
      brandRow->pack_start(*img, Gtk::PACK_SHRINK);
    }
  } catch (...) {
  }

  auto *brandText = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 1));
  auto *lblTitle = Gtk::manage(new Gtk::Label("RogueX"));
  lblTitle->set_halign(Gtk::ALIGN_START);
  lblTitle->get_style_context()->add_class("brand-title");
  auto *lblSub = Gtk::manage(
      new Gtk::Label(std::string("v") + APP_VERSION + " · Control"));
  lblSub->set_halign(Gtk::ALIGN_START);
  lblSub->get_style_context()->add_class("brand-sub");
  brandText->pack_start(*lblTitle, Gtk::PACK_SHRINK);
  brandText->pack_start(*lblSub, Gtk::PACK_SHRINK);
  brandRow->pack_start(*brandText, Gtk::PACK_EXPAND_WIDGET);
  m_SidebarBox.pack_start(*brandRow, Gtk::PACK_SHRINK);

  // Navigation Buttons (Pure GTK3 Symbolic Vector Icons)
  m_NavOverview = make_icon_button("utilities-system-monitor-symbolic",
                                   "Overview", "nav-btn");
  m_NavThermal =
      make_icon_button("speedometer-symbolic", "Fan & Thermal", "nav-btn");
  m_NavDisplay =
      make_icon_button("video-display-symbolic", "Display & GPU", "nav-btn");
  m_NavLighting = make_icon_button("display-brightness-symbolic",
                                   "Lighting & AniMe", "nav-btn");
  m_NavSystem =
      make_icon_button("preferences-system-symbolic", "System", "nav-btn");

  m_NavOverview->signal_clicked().connect(
      [this]() { switch_page("overview"); });
  m_NavThermal->signal_clicked().connect([this]() { switch_page("thermal"); });
  m_NavDisplay->signal_clicked().connect([this]() { switch_page("display"); });
  m_NavLighting->signal_clicked().connect(
      [this]() { switch_page("lighting"); });
  m_NavSystem->signal_clicked().connect([this]() { switch_page("system"); });

  m_SidebarBox.pack_start(*m_NavOverview, Gtk::PACK_SHRINK);
  m_SidebarBox.pack_start(*m_NavThermal, Gtk::PACK_SHRINK);
  m_SidebarBox.pack_start(*m_NavDisplay, Gtk::PACK_SHRINK);
  m_SidebarBox.pack_start(*m_NavLighting, Gtk::PACK_SHRINK);
  m_SidebarBox.pack_start(*m_NavSystem, Gtk::PACK_SHRINK);

  // Spacer pushing footer to bottom
  auto *spacer = Gtk::manage(new Gtk::Box());
  m_SidebarBox.pack_start(*spacer, Gtk::PACK_EXPAND_WIDGET);

  // Quick Minimize-to-Tray button (keeps AniMe Matrix & automation active)
  auto *btnTray = make_icon_button("go-bottom-symbolic", "Minimize to Tray",
                                   "btn-subtle");
  btnTray->set_tooltip_text(
      "Hide window to system tray with zero CPU overhead while AniMe Matrix "
      "and Auto-Optimize keep running");
  btnTray->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::hide_to_tray));
  m_SidebarBox.pack_start(*btnTray, Gtk::PACK_SHRINK);

  // Theme Switcher
  auto *themeLabel = Gtk::manage(new Gtk::Label("APPEARANCE"));
  themeLabel->set_halign(Gtk::ALIGN_START);
  themeLabel->get_style_context()->add_class("card-title");
  m_ComboTheme.append("Theme: Auto");
  m_ComboTheme.append("Theme: Light");
  m_ComboTheme.append("Theme: Dark");
  m_ComboTheme.set_active(0);
  m_ComboTheme.signal_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_combo_theme_changed));

  m_SidebarBox.pack_start(*themeLabel, Gtk::PACK_SHRINK);
  m_SidebarBox.pack_start(m_ComboTheme, Gtk::PACK_SHRINK);

  // Live Backend Status Footer (Auto-Hybrid: asusd vs Native Standalone)
  DaemonStatus ds = SystemCmd::getDaemonStatus();
  std::string backendTag = SystemCmd::useAsusdBackend() ? "asusd" : "Native";
  std::string gpuTag = ds.gpuBackend.empty() ? "none" : ds.gpuBackend;
  std::string foot = "Mode: " + backendTag + " · GPU: " + gpuTag;
  m_LabelDaemonStatus.set_text(foot);
  m_LabelDaemonStatus.set_tooltip_text(
      "Backend: " + SystemCmd::getBackendSummary() +
      "\nhwmon fan curve: " + (ds.nativeHwmonFan ? "OK" : "N/A") +
      "\nAura HID (0x5D): " + (ds.nativeAuraHid ? "OK" : "N/A") +
      "\nAniMe USB (193B): " + (ds.nativeAnimeUsb ? "OK" : "N/A") +
      "\nGPU switcher: " + gpuTag);
  m_LabelDaemonStatus.set_halign(Gtk::ALIGN_START);
  m_LabelDaemonStatus.set_margin_top(6);
  m_LabelDaemonStatus.get_style_context()->add_class("daemon-foot");
  m_SidebarBox.pack_start(m_LabelDaemonStatus, Gtk::PACK_SHRINK);
}

void MainWindow::switch_page(const std::string &name) {
  std::string target = name;
  if (target != "overview" && target != "thermal" && target != "display" &&
      target != "lighting" && target != "system") {
    target = "overview";
  }
  m_ActivePage = target;
  m_Stack.set_visible_child(target);

  auto setNav = [&](Gtk::Button *btn, bool active) {
    if (!btn)
      return;
    if (active)
      btn->get_style_context()->add_class("nav-active");
    else
      btn->get_style_context()->remove_class("nav-active");
  };
  setNav(m_NavOverview, target == "overview");
  setNav(m_NavThermal, target == "thermal");
  setNav(m_NavDisplay, target == "display");
  setNav(m_NavLighting, target == "lighting");
  setNav(m_NavSystem, target == "system");
  sync_timers();
}

void MainWindow::on_combo_theme_changed() {
  if (m_LoadingUI)
    return;
  int idx = m_ComboTheme.get_active_row_number();
  std::string mode = (idx == 2) ? "dark" : (idx == 1 ? "light" : "auto");
  Config::save("ui_theme", mode);
  apply_theme(mode);
}

void MainWindow::apply_theme(const std::string &mode) {
  bool useDark = false;
  if (mode == "dark") {
    useDark = true;
  } else if (mode == "light") {
    useDark = false;
  } else {
    auto settings = Gtk::Settings::get_default();
    std::string theme = settings->property_gtk_theme_name().get_value().lowercase();
    useDark = (theme.find("dark") != std::string::npos ||
               theme.find("black") != std::string::npos);
  }
  m_IsDark = useDark;

  std::string cssFile =
      resolve_asset(useDark ? "theme-dark.css" : "theme-light.css");
  auto screen = Gdk::Screen::get_default();

  if (m_CssProvider) {
    Gtk::StyleContext::remove_provider_for_screen(screen, m_CssProvider);
  }
  m_CssProvider = Gtk::CssProvider::create();
  if (fs::exists(cssFile)) {
    try {
      m_CssProvider->load_from_path(cssFile);
      Gtk::StyleContext::add_provider_for_screen(
          screen, m_CssProvider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    } catch (const std::exception &e) {
      std::cerr << "CSS load error (" << cssFile << "): " << e.what()
                << std::endl;
    }
  }

  m_FanCurveCanvas.setDarkTheme(useDark);
  m_ThermalSparkline.setDarkTheme(useDark);
}

// ==========================
// PAGE 1: OVERVIEW
// ==========================

void MainWindow::build_page_overview() {
  m_PageOverview.set_border_width(20);
  m_ScrollOverview.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  m_ScrollOverview.add(m_PageOverview);
  m_Stack.add(m_ScrollOverview, "overview");

  // Header
  auto *hdrBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));
  auto *title = Gtk::manage(new Gtk::Label("Overview"));
  title->set_halign(Gtk::ALIGN_START);
  title->get_style_context()->add_class("page-title");
  auto *sub = Gtk::manage(new Gtk::Label(
      SystemCmd::getDistroName() + " · Kernel " + SystemCmd::getKernelVersion() +
      " · " + AsusWMI::getHardwareModel()));
  sub->set_halign(Gtk::ALIGN_START);
  sub->get_style_context()->add_class("page-sub");
  hdrBox->pack_start(*title, Gtk::PACK_SHRINK);
  hdrBox->pack_start(*sub, Gtk::PACK_SHRINK);
  m_PageOverview.pack_start(*hdrBox, Gtk::PACK_SHRINK);

  // 4-Column KPI Telemetry Grid (JetBrains Mono)
  auto *kpiGrid = Gtk::manage(new Gtk::Grid());
  kpiGrid->set_column_homogeneous(true);
  kpiGrid->set_column_spacing(10);

  auto addKpi = [&](int col, const std::string &icon, const std::string &lbl,
                    Gtk::Label &valLbl, Gtk::Label &metaLbl) {
    auto *box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 4));
    box->get_style_context()->add_class("kpi-card");

    auto *top = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 6));
    auto *ic = Gtk::manage(new Gtk::Image());
    ic->set_from_icon_name(icon, Gtk::ICON_SIZE_MENU);
    auto *titleL = Gtk::manage(new Gtk::Label(lbl));
    titleL->set_halign(Gtk::ALIGN_START);
    titleL->get_style_context()->add_class("kpi-label");
    top->pack_start(*ic, Gtk::PACK_SHRINK);
    top->pack_start(*titleL, Gtk::PACK_SHRINK);

    valLbl.set_halign(Gtk::ALIGN_START);
    valLbl.set_text("--");
    valLbl.get_style_context()->add_class("kpi-value");

    metaLbl.set_halign(Gtk::ALIGN_START);
    metaLbl.set_text("--");
    metaLbl.get_style_context()->add_class("kpi-meta");

    box->pack_start(*top, Gtk::PACK_SHRINK);
    box->pack_start(valLbl, Gtk::PACK_SHRINK);
    box->pack_start(metaLbl, Gtk::PACK_SHRINK);
    kpiGrid->attach(*box, col, 0, 1, 1);
  };

  addKpi(0, "computer-symbolic", "CPU", m_KpiCpuVal, m_KpiCpuMeta);
  addKpi(1, "speedometer-symbolic", "GPU", m_KpiGpuVal, m_KpiGpuMeta);
  addKpi(2, "battery-good-symbolic", "BATTERY", m_KpiBatVal, m_KpiBatMeta);
  addKpi(3, "video-display-symbolic", "DISPLAY", m_KpiDispVal, m_KpiDispMeta);
  m_PageOverview.pack_start(*kpiGrid, Gtk::PACK_SHRINK);

  // Card: Performance Profile & CPU Boost
  Gtk::Box *perfBody = nullptr;
  auto *perfCard = make_card("PERFORMANCE PROFILE", perfBody);

  auto *segBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  m_BtnSilent =
      make_icon_button("power-profile-power-saver-symbolic", "Silent", "seg-btn");
  m_BtnBalanced = make_icon_button("power-profile-balanced-symbolic",
                                   "Balanced", "seg-btn");
  m_BtnTurbo = make_icon_button("power-profile-performance-symbolic", "Turbo",
                                "seg-btn");

  m_BtnSilent->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_silent_clicked));
  m_BtnBalanced->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_balanced_clicked));
  m_BtnTurbo->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_turbo_clicked));

  segBox->pack_start(*m_BtnSilent, Gtk::PACK_EXPAND_WIDGET);
  segBox->pack_start(*m_BtnBalanced, Gtk::PACK_EXPAND_WIDGET);
  segBox->pack_start(*m_BtnTurbo, Gtk::PACK_EXPAND_WIDGET);
  perfBody->pack_start(*segBox, Gtk::PACK_SHRINK);

  // CPU Boost row
  auto *boostRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  auto *boostInfo = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 1));
  auto *boostTitle = Gtk::manage(new Gtk::Label("CPU Turbo Boost"));
  boostTitle->set_halign(Gtk::ALIGN_START);
  m_LabelBoostStatus.set_halign(Gtk::ALIGN_START);
  m_LabelBoostStatus.get_style_context()->add_class("page-sub");
  boostInfo->pack_start(*boostTitle, Gtk::PACK_SHRINK);
  boostInfo->pack_start(m_LabelBoostStatus, Gtk::PACK_SHRINK);

  int boostState = AsusWMI::getCPUBoost();
  if (boostState < 0) {
    m_SwitchCpuBoost.set_sensitive(false);
    m_LabelBoostStatus.set_text("CPU boost control unavailable on this kernel");
  } else {
    m_SwitchCpuBoost.set_active(boostState == 1);
    m_LabelBoostStatus.set_text(
        boostState == 1 ? "Enabled (maximum clock, higher thermal output)"
                        : "Disabled (cooler & quieter operation)");
  }
  m_SwitchCpuBoost.set_valign(Gtk::ALIGN_CENTER);
  m_SwitchCpuBoost.signal_state_set().connect(
      sigc::mem_fun(*this, &MainWindow::on_switch_cpu_boost), false);

  boostRow->pack_start(*boostInfo, Gtk::PACK_EXPAND_WIDGET);
  boostRow->pack_end(m_SwitchCpuBoost, Gtk::PACK_SHRINK);
  perfBody->pack_start(*boostRow, Gtk::PACK_SHRINK);

  set_active_mode_button(AsusWMI::getFanMode());
  m_PageOverview.pack_start(*perfCard, Gtk::PACK_SHRINK);

  // Card: Battery Health & Charge Limit
  Gtk::Box *batBody = nullptr;
  auto *batCard = make_card("BATTERY HEALTH & CHARGE LIMIT", batBody);

  m_LabelBatDetail.set_halign(Gtk::ALIGN_START);
  m_LabelBatDetail.get_style_context()->add_class("mono");
  m_BarBatHealth.set_fraction(0.9);
  batBody->pack_start(m_LabelBatDetail, Gtk::PACK_SHRINK);
  batBody->pack_start(m_BarBatHealth, Gtk::PACK_SHRINK);

  auto *limRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  int currentLimit = AsusWMI::getChargeLimit();
  if (currentLimit < 40 || currentLimit > 100)
    currentLimit = Config::getInt("charge_limit", 80);

  m_LabelChargeLimit.set_text("Limit: " + std::to_string(currentLimit) + "%");
  m_LabelChargeLimit.get_style_context()->add_class("mono");
  m_ScaleChargeLimit.set_range(40, 100);
  m_ScaleChargeLimit.set_increments(5, 10);
  m_ScaleChargeLimit.set_digits(0);
  m_ScaleChargeLimit.set_draw_value(false);
  m_ScaleChargeLimit.set_value(currentLimit);
  m_ScaleChargeLimit.signal_value_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_slider_charge_limit_changed));

  m_BtnOneShot = make_icon_button("battery-good-charging-symbolic",
                                  "One-Shot 100%", "btn-subtle");
  m_BtnOneShot->set_tooltip_text(
      "Charge once to 100% and automatically restore your permanent limit when "
      "full (works natively without asusd)");
  m_BtnOneShot->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_oneshot_charge_clicked));

  limRow->pack_start(m_LabelChargeLimit, Gtk::PACK_SHRINK);
  limRow->pack_start(m_ScaleChargeLimit, Gtk::PACK_EXPAND_WIDGET);
  limRow->pack_end(*m_BtnOneShot, Gtk::PACK_SHRINK);
  batBody->pack_start(*limRow, Gtk::PACK_SHRINK);

  m_PageOverview.pack_start(*batCard, Gtk::PACK_SHRINK);
}

void MainWindow::set_active_mode_button(int mode) {
  auto setCls = [](Gtk::Button *b, bool active) {
    if (!b)
      return;
    if (active)
      b->get_style_context()->add_class("active-mode");
    else
      b->get_style_context()->remove_class("active-mode");
  };
  setCls(m_BtnSilent, mode == 2);
  setCls(m_BtnBalanced, mode == 0);
  setCls(m_BtnTurbo, mode == 1);
}

void MainWindow::set_performance_mode(int mode, const std::string &label) {
  if (SystemCmd::setPlatformProfile(mode)) {
    set_active_mode_button(mode);
    Config::save("fan_mode", std::to_string(mode));
    SystemCmd::notify("RogueX", "Performance Mode: " + label);
  } else {
    SystemCmd::notify("RogueX", "Failed to set " + label + " mode");
  }
}

void MainWindow::on_button_silent_clicked() {
  set_performance_mode(2, "Silent");
}

void MainWindow::on_button_balanced_clicked() {
  set_performance_mode(0, "Balanced");
}

void MainWindow::on_button_turbo_clicked() { set_performance_mode(1, "Turbo"); }

bool MainWindow::on_switch_cpu_boost(bool state) {
  if (m_LoadingUI)
    return false;
  std::string err;
  if (AsusWMI::setCPUBoost(state, err)) {
    m_SwitchCpuBoost.set_state(state);
    m_LabelBoostStatus.set_text(
        state ? "Enabled (maximum clock, higher thermal output)"
              : "Disabled (cooler & quieter operation)");
    SystemCmd::notify("RogueX CPU Boost",
                      state ? "CPU Turbo Boost enabled"
                            : "CPU Turbo Boost disabled");
    return true;
  }
  m_LabelBoostStatus.set_text("Boost change failed: " + err);
  m_LoadingUI = true;
  m_SwitchCpuBoost.set_active(!state);
  m_LoadingUI = false;
  return true;
}

void MainWindow::on_slider_charge_limit_changed() {
  int val = static_cast<int>(m_ScaleChargeLimit.get_value());
  m_LabelChargeLimit.set_text("Limit: " + std::to_string(val) + "%");
  if (m_LoadingUI)
    return;
  m_ChargeDebounceTimer.disconnect();
  m_ChargeDebounceTimer = Glib::signal_timeout().connect(
      sigc::mem_fun(*this, &MainWindow::on_charge_limit_debounce), 250);
}

bool MainWindow::on_charge_limit_debounce() {
  int val = static_cast<int>(m_ScaleChargeLimit.get_value());
  if (AsusWMI::setChargeLimit(val)) {
    Config::set("charge_limit", std::to_string(val));
    if (val < 100 && SystemCmd::isNativeOneShotActive()) {
      Config::set("oneshot_active", "0");
      update_oneshot_button_style();
    }
    Config::flush();
  }
  return false;
}

void MainWindow::update_oneshot_button_style() {
  if (!m_BtnOneShot)
    return;
  if (SystemCmd::isNativeOneShotActive())
    m_BtnOneShot->get_style_context()->add_class("active-mode");
  else
    m_BtnOneShot->get_style_context()->remove_class("active-mode");
}

void MainWindow::on_button_oneshot_charge_clicked() {
  CmdResult r = SystemCmd::toggleOneShotCharge();
  update_oneshot_button_style();
  int liveLimit = AsusWMI::getChargeLimit();
  if (liveLimit >= 40 && liveLimit <= 100) {
    m_LoadingUI = true;
    m_ScaleChargeLimit.set_value(liveLimit);
    m_LabelChargeLimit.set_text("Limit: " + std::to_string(liveLimit) + "%");
    m_LoadingUI = false;
  }
  SystemCmd::notify("RogueX Battery",
                    r.ok ? r.output : ("One-shot charge failed: " + r.output));
}

// ==========================
// PAGE 2: FAN & THERMAL
// ==========================

void MainWindow::build_page_thermal() {
  m_PageThermal.set_border_width(20);
  m_ScrollThermal.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  m_ScrollThermal.add(m_PageThermal);
  m_Stack.add(m_ScrollThermal, "thermal");

  auto *hdrRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  auto *hdrText = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));
  auto *title = Gtk::manage(new Gtk::Label("Fan & Thermal"));
  title->set_halign(Gtk::ALIGN_START);
  title->get_style_context()->add_class("page-title");
  auto *sub = Gtk::manage(
      new Gtk::Label("Drag points on the graph to shape custom fan response "
                     "(thermal safety floor enforced at 90-100°C)."));
  sub->set_halign(Gtk::ALIGN_START);
  sub->get_style_context()->add_class("page-sub");
  hdrText->pack_start(*title, Gtk::PACK_SHRINK);
  hdrText->pack_start(*sub, Gtk::PACK_SHRINK);

  m_LabelRpmBadge.set_text("CPU -- RPM · GPU -- RPM");
  m_LabelRpmBadge.set_valign(Gtk::ALIGN_CENTER);
  m_LabelRpmBadge.get_style_context()->add_class("status-pill");

  hdrRow->pack_start(*hdrText, Gtk::PACK_EXPAND_WIDGET);
  hdrRow->pack_end(m_LabelRpmBadge, Gtk::PACK_SHRINK);
  m_PageThermal.pack_start(*hdrRow, Gtk::PACK_SHRINK);

  // Card: Interactive Fan Curve Editor
  Gtk::Box *curveBody = nullptr;
  auto *curveCard = make_card("INTERACTIVE FAN CURVE", curveBody);

  auto *ctrlRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  m_ComboCurveProfile.append("Balanced");
  m_ComboCurveProfile.append("Performance");
  m_ComboCurveProfile.append("Quiet");
  m_ComboCurveProfile.set_active(0);

  m_ComboCurveTarget.append("CPU + GPU");
  m_ComboCurveTarget.append("CPU");
  m_ComboCurveTarget.append("GPU");
  m_ComboCurveTarget.set_active(0);

  m_ComboCurvePreset.append("Preset: Custom");
  m_ComboCurvePreset.append("Preset: Quiet");
  m_ComboCurvePreset.append("Preset: Cool");
  m_ComboCurvePreset.set_active(0);
  m_ComboCurvePreset.signal_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_combo_curve_preset_changed));

  auto *lblP = Gtk::manage(new Gtk::Label("Profile:"));
  auto *lblF = Gtk::manage(new Gtk::Label("Target:"));
  ctrlRow->pack_start(*lblP, Gtk::PACK_SHRINK);
  ctrlRow->pack_start(m_ComboCurveProfile, Gtk::PACK_SHRINK);
  ctrlRow->pack_start(*lblF, Gtk::PACK_SHRINK);
  ctrlRow->pack_start(m_ComboCurveTarget, Gtk::PACK_SHRINK);
  ctrlRow->pack_end(m_ComboCurvePreset, Gtk::PACK_SHRINK);

  curveBody->pack_start(*ctrlRow, Gtk::PACK_SHRINK);
  curveBody->pack_start(m_FanCurveCanvas, Gtk::PACK_EXPAND_WIDGET);

  auto *btnRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  auto *btnApply = make_icon_button("media-playback-start-symbolic",
                                    "Apply & Enable Curve", "btn-primary");
  auto *btnReset = make_icon_button("view-refresh-symbolic",
                                    "Reset to Default", "btn-subtle");
  btnApply->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_apply_curve_clicked));
  btnReset->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_reset_curve_clicked));

  m_LabelCurveStatus.set_halign(Gtk::ALIGN_START);
  m_LabelCurveStatus.get_style_context()->add_class("status-pill");
  m_LabelCurveStatus.set_text("Ready — drag points and click Apply");

  btnRow->pack_start(*btnApply, Gtk::PACK_SHRINK);
  btnRow->pack_start(*btnReset, Gtk::PACK_SHRINK);
  btnRow->pack_start(m_LabelCurveStatus, Gtk::PACK_EXPAND_WIDGET);
  curveBody->pack_start(*btnRow, Gtk::PACK_SHRINK);

  m_PageThermal.pack_start(*curveCard, Gtk::PACK_SHRINK);

  // Card: Live Thermal History Sparkline
  Gtk::Box *sparkBody = nullptr;
  auto *sparkCard = make_card("LIVE THERMAL TREND", sparkBody);
  sparkBody->pack_start(m_ThermalSparkline, Gtk::PACK_EXPAND_WIDGET);
  m_PageThermal.pack_start(*sparkCard, Gtk::PACK_SHRINK);
}

void MainWindow::on_combo_curve_preset_changed() {
  if (m_LoadingUI)
    return;
  int idx = m_ComboCurvePreset.get_active_row_number();
  if (idx == 1) {
    m_FanCurveCanvas.setValues({0, 0, 10, 25, 45, 65, 80, 100});
  } else if (idx == 2) {
    m_FanCurveCanvas.setValues({20, 30, 45, 60, 75, 90, 100, 100});
  }
}

void MainWindow::on_button_apply_curve_clicked() {
  std::string prof = m_ComboCurveProfile.get_active_text();
  std::string target = m_ComboCurveTarget.get_active_text();
  if (prof.empty())
    prof = "Balanced";
  if (target.empty())
    target = "CPU + GPU";

  auto vals = m_FanCurveCanvas.getValues();
  CmdResult r = SystemCmd::applyCustomFanCurve(prof, target, vals);
  if (r.ok) {
    std::ostringstream oss;
    for (size_t i = 0; i < 8; ++i) {
      if (i > 0)
        oss << ",";
      oss << vals[i];
    }
    Config::set("fan_curve", oss.str());
    Config::set("fan_curve_profile", prof);
    Config::set("fan_curve_target", target);
    Config::set("fan_curve_enabled", "1");
    Config::flush();
    m_LabelCurveStatus.set_text("Active: " + r.output);
    SystemCmd::notify("RogueX Fan Curve", "Applied: " + r.output);
  } else {
    m_LabelCurveStatus.set_text("Error: " + r.output);
  }
}

void MainWindow::on_button_reset_curve_clicked() {
  std::string prof = m_ComboCurveProfile.get_active_text();
  if (prof.empty())
    prof = "Balanced";
  m_FanCurveCanvas.setValues({30, 35, 40, 50, 60, 70, 80, 100});
  CmdResult r = SystemCmd::resetFanCurve(prof);
  if (r.ok)
    Config::save("fan_curve_enabled", "0");
  m_LabelCurveStatus.set_text(
      r.ok ? ("Reset " + prof + " curve to hardware defaults")
           : ("Reset error: " + r.output));
}

// ==========================
// PAGE 3: DISPLAY & GPU
// ==========================

void MainWindow::build_page_display() {
  m_PageDisplay.set_border_width(20);
  m_ScrollDisplay.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  m_ScrollDisplay.add(m_PageDisplay);
  m_Stack.add(m_ScrollDisplay, "display");

  auto *hdrBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));
  auto *title = Gtk::manage(new Gtk::Label("Display & GPU"));
  title->set_halign(Gtk::ALIGN_START);
  title->get_style_context()->add_class("page-title");

  std::string primary = SystemCmd::getPrimaryDisplay();
  std::string curRate = SystemCmd::getRefreshRate();
  m_LabelDisplaySubtitle.set_text(
      "Primary Output: " + (primary.empty() ? "Unknown" : primary) + " (" +
      curRate + ")");
  m_LabelDisplaySubtitle.set_halign(Gtk::ALIGN_START);
  m_LabelDisplaySubtitle.get_style_context()->add_class("page-sub");
  hdrBox->pack_start(*title, Gtk::PACK_SHRINK);
  hdrBox->pack_start(m_LabelDisplaySubtitle, Gtk::PACK_SHRINK);
  m_PageDisplay.pack_start(*hdrBox, Gtk::PACK_SHRINK);

  // Card: Refresh Rate & Brightness
  Gtk::Box *dispBody = nullptr;
  auto *dispCard = make_card("PANEL REFRESH RATE & BRIGHTNESS", dispBody);

  auto rates = SystemCmd::getAvailableRefreshRates();
  if (rates.empty())
    rates = {60, 120};
  int activeHz = 0;
  try {
    activeHz = std::stoi(curRate);
  } catch (...) {
  }

  m_RateButtons.clear();
  for (int hz : rates) {
    auto *btn = Gtk::manage(new Gtk::Button(std::to_string(hz) + " Hz"));
    btn->get_style_context()->add_class("seg-btn");
    btn->signal_clicked().connect(sigc::bind(
        sigc::mem_fun(*this, &MainWindow::on_refresh_rate_clicked), hz));
    m_RateBtnBox.pack_start(*btn, Gtk::PACK_EXPAND_WIDGET);
    m_RateButtons.push_back({hz, btn});
  }
  set_active_rate_button(activeHz);
  dispBody->pack_start(m_RateBtnBox, Gtk::PACK_SHRINK);

  // Screen Brightness
  auto *briRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  auto *briIcon = Gtk::manage(new Gtk::Image());
  briIcon->set_from_icon_name("display-brightness-symbolic",
                              Gtk::ICON_SIZE_MENU);
  int briPct = AsusWMI::getScreenBrightnessPct();
  m_LabelScreenBri.set_text(
      "Brightness: " + (briPct >= 0 ? std::to_string(briPct) + "%" : "N/A"));
  m_LabelScreenBri.get_style_context()->add_class("mono");
  m_ScaleScreenBri.set_range(5, 100);
  m_ScaleScreenBri.set_increments(5, 10);
  m_ScaleScreenBri.set_digits(0);
  m_ScaleScreenBri.set_draw_value(false);
  if (briPct >= 0) {
    m_ScaleScreenBri.set_value(briPct);
  } else {
    m_ScaleScreenBri.set_sensitive(false);
  }
  m_ScaleScreenBri.signal_value_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_slider_screen_brightness_changed));

  briRow->pack_start(*briIcon, Gtk::PACK_SHRINK);
  briRow->pack_start(m_LabelScreenBri, Gtk::PACK_SHRINK);
  briRow->pack_start(m_ScaleScreenBri, Gtk::PACK_EXPAND_WIDGET);
  dispBody->pack_start(*briRow, Gtk::PACK_SHRINK);
  m_PageDisplay.pack_start(*dispCard, Gtk::PACK_SHRINK);

  // Card: GPU Switching (supergfxctl / envycontrol / prime-select)
  Gtk::Box *gpuBody = nullptr;
  std::string gpuBackend = SystemCmd::getGPUBackendName();
  std::string gpuCardTitle = "GPU MODE";
  if (!gpuBackend.empty()) {
    std::string upper = gpuBackend;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return std::toupper(c); });
    gpuCardTitle += " (" + upper + ")";
  } else {
    gpuCardTitle += " (OPTIONAL)";
  }
  auto *gpuCard = make_card(gpuCardTitle, gpuBody);

  auto *gpuRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  auto gpuModes = SystemCmd::getSupportedGPUModes();
  std::string currentGpu = SystemCmd::getCurrentGPUMode();
  if (gpuModes.empty()) {
    m_ComboGPU.append("No GPU switcher installed");
    m_ComboGPU.set_active(0);
    m_ComboGPU.set_sensitive(false);
    m_LabelGPUStatus.set_text(
        "Optional: install prime-select, envycontrol, or supergfxctl to switch "
        "GPU modes.");
  } else {
    for (const auto &m : gpuModes)
      m_ComboGPU.append(m);
    if (!currentGpu.empty())
      m_ComboGPU.set_active_text(currentGpu);
    else
      m_ComboGPU.set_active(0);
    m_ComboGPU.signal_changed().connect(
        sigc::mem_fun(*this, &MainWindow::on_combo_gpu_changed));
    m_LabelGPUStatus.set_text("Active mode: " + currentGpu + " via " +
                              gpuBackend +
                              " (logout or reboot may be required)");
  }

  m_LabelDgpuPill.set_text("dGPU: " + AsusWMI::getDGPUState());
  m_LabelDgpuPill.get_style_context()->add_class("status-pill");
  m_LabelGPUStatus.set_halign(Gtk::ALIGN_START);
  m_LabelGPUStatus.get_style_context()->add_class("page-sub");

  gpuRow->pack_start(m_ComboGPU, Gtk::PACK_EXPAND_WIDGET);
  gpuRow->pack_end(m_LabelDgpuPill, Gtk::PACK_SHRINK);
  gpuBody->pack_start(*gpuRow, Gtk::PACK_SHRINK);
  gpuBody->pack_start(m_LabelGPUStatus, Gtk::PACK_SHRINK);

  m_PageDisplay.pack_start(*gpuCard, Gtk::PACK_SHRINK);
}

void MainWindow::set_active_rate_button(int activeHz) {
  for (const auto &pair : m_RateButtons) {
    if (pair.first == activeHz)
      pair.second->get_style_context()->add_class("active-mode");
    else
      pair.second->get_style_context()->remove_class("active-mode");
  }
}

void MainWindow::on_refresh_rate_clicked(int hz) {
  if (SystemCmd::setRefreshRate(hz)) {
    set_active_rate_button(hz);
    m_CachedRefreshRate = std::to_string(hz) + "Hz";
    if (m_CachedPrimaryDisplay.empty())
      m_CachedPrimaryDisplay = SystemCmd::getPrimaryDisplay();
    m_LabelDisplaySubtitle.set_text(
        "Primary Output: " +
        (m_CachedPrimaryDisplay.empty() ? "Unknown" : m_CachedPrimaryDisplay) +
        " (" + m_CachedRefreshRate + ")");
    m_KpiDispVal.set_text(m_CachedRefreshRate);
    SystemCmd::notify("RogueX Display",
                      "Refresh rate switched to " + std::to_string(hz) + "Hz");
  }
}

void MainWindow::on_slider_screen_brightness_changed() {
  int val = static_cast<int>(m_ScaleScreenBri.get_value());
  m_LabelScreenBri.set_text("Brightness: " + std::to_string(val) + "%");
  if (m_LoadingUI)
    return;
  m_ScreenBriDebounceTimer.disconnect();
  m_ScreenBriDebounceTimer = Glib::signal_timeout().connect(
      sigc::mem_fun(*this, &MainWindow::on_screen_brightness_debounce), 80);
}

bool MainWindow::on_screen_brightness_debounce() {
  AsusWMI::setScreenBrightnessPct(
      static_cast<int>(m_ScaleScreenBri.get_value()));
  return false;
}

void MainWindow::on_combo_gpu_changed() {
  if (m_LoadingUI)
    return;
  std::string mode = m_ComboGPU.get_active_text();
  if (mode.empty())
    return;
  CmdResult r = SystemCmd::setGPUMode(mode);
  if (r.ok)
    m_CachedGpuMode = mode;
  m_LabelGPUStatus.set_text(
      r.ok ? ("Switched to " + mode + " — logout to apply")
           : ("GPU switch error: " + r.output));
  SystemCmd::notify("RogueX GPU", r.ok ? ("Requested " + mode) : r.output);
}

// ==========================
// PAGE 4: LIGHTING & ANIME STUDIO
// ==========================

void MainWindow::build_page_lighting() {
  m_PageLighting.set_border_width(16);
  m_ScrollLighting.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  m_ScrollLighting.add(m_PageLighting);
  m_Stack.add(m_ScrollLighting, "lighting");

  auto *hdrBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));
  auto *title = Gtk::manage(new Gtk::Label("Lighting & AniMe Studio"));
  title->set_halign(Gtk::ALIGN_START);
  title->get_style_context()->add_class("page-title");
  auto *sub = Gtk::manage(new Gtk::Label(
      "Keyboard Aura backlight and native 74x36 GA401 diagonal AniMe Matrix "
      "renderer."));
  sub->set_halign(Gtk::ALIGN_START);
  sub->get_style_context()->add_class("page-sub");
  hdrBox->pack_start(*title, Gtk::PACK_SHRINK);
  hdrBox->pack_start(*sub, Gtk::PACK_SHRINK);
  m_PageLighting.pack_start(*hdrBox, Gtk::PACK_SHRINK);

  // Card: Keyboard Backlight & Aura RGB
  Gtk::Box *kbdBody = nullptr;
  auto *kbdCard = make_card("KEYBOARD BACKLIGHT & AURA RGB", kbdBody);

  auto *kbdBriRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 6));
  auto *kbdIcon = Gtk::manage(new Gtk::Image());
  kbdIcon->set_from_icon_name("input-keyboard-symbolic", Gtk::ICON_SIZE_MENU);
  auto *kbdLbl = Gtk::manage(new Gtk::Label("Backlight:"));
  kbdBriRow->pack_start(*kbdIcon, Gtk::PACK_SHRINK);
  kbdBriRow->pack_start(*kbdLbl, Gtk::PACK_SHRINK);

  const char *briNames[4] = {"Off", "Low", "Med", "High"};
  for (int i = 0; i < 4; ++i) {
    m_KbdBriButtons[static_cast<size_t>(i)] =
        Gtk::manage(new Gtk::Button(briNames[i]));
    m_KbdBriButtons[static_cast<size_t>(i)]->get_style_context()->add_class(
        "seg-btn");
    m_KbdBriButtons[static_cast<size_t>(i)]->signal_clicked().connect(sigc::bind(
        sigc::mem_fun(*this, &MainWindow::on_kbd_bri_clicked), i));
    kbdBriRow->pack_start(*m_KbdBriButtons[static_cast<size_t>(i)],
                          Gtk::PACK_EXPAND_WIDGET);
  }
  kbdBody->pack_start(*kbdBriRow, Gtk::PACK_SHRINK);

  auto *auraRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  m_ColorRGB.set_rgba(hexToRgba(Config::get("rgb_color", "e11d48")));
  m_BtnApplyRGB = make_icon_button("", "Apply Aura", "btn-subtle");
  m_BtnApplyRGB->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_apply_aura_clicked));

  auraRow->pack_start(m_ComboRGBMode, Gtk::PACK_EXPAND_WIDGET);
  auraRow->pack_start(m_ColorRGB, Gtk::PACK_SHRINK);

  const std::vector<std::pair<std::string, std::string>> swatches = {
      {"Red", "e11d48"}, {"White", "ffffff"}, {"Cyan", "38bdf8"}};
  for (const auto &sw : swatches) {
    auto *b = Gtk::manage(new Gtk::Button(sw.first));
    b->get_style_context()->add_class("btn-subtle");
    b->signal_clicked().connect(
        sigc::bind(sigc::mem_fun(*this, &MainWindow::on_swatch_clicked),
                   sw.second));
    auraRow->pack_start(*b, Gtk::PACK_SHRINK);
  }
  auraRow->pack_start(*m_BtnApplyRGB, Gtk::PACK_SHRINK);
  kbdBody->pack_start(*auraRow, Gtk::PACK_SHRINK);
  m_PageLighting.pack_start(*kbdCard, Gtk::PACK_SHRINK);

  // Card: AniMe Matrix Studio
  Gtk::Box *animeBody = nullptr;
  auto *animeCard = make_card("ANIME MATRIX STUDIO", animeBody);

  // Top Control Strip
  auto *topRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  auto *lblDisp = Gtk::manage(new Gtk::Label("Power:"));
  m_SwitchAnimeDisplay.set_valign(Gtk::ALIGN_CENTER);
  m_SwitchAnimeDisplay.signal_state_set().connect(
      sigc::mem_fun(*this, &MainWindow::on_switch_anime_display), false);

  m_CheckAnimeBattery.set_label("Keep ON on Battery");
  m_CheckAnimeBattery.set_tooltip_text(
      "Disable asusd off-when-unplugged so AniMe stays lit on battery");
  m_CheckAnimeBattery.signal_toggled().connect(
      sigc::mem_fun(*this, &MainWindow::on_check_anime_battery_toggled));

  auto *lblBri = Gtk::manage(new Gtk::Label("Brightness:"));
  m_ComboAnimeBrightness.append("Off");
  m_ComboAnimeBrightness.append("Low");
  m_ComboAnimeBrightness.append("Med");
  m_ComboAnimeBrightness.append("High");
  m_ComboAnimeBrightness.set_active(2);
  m_ComboAnimeBrightness.signal_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_combo_anime_brightness_changed));

  m_BtnTogglePreview = make_icon_button("media-playback-stop-symbolic",
                                        "Pause Preview", "btn-subtle");
  m_BtnTogglePreview->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_toggle_preview_clicked));

  topRow->pack_start(*lblDisp, Gtk::PACK_SHRINK);
  topRow->pack_start(m_SwitchAnimeDisplay, Gtk::PACK_SHRINK);
  topRow->pack_start(m_CheckAnimeBattery, Gtk::PACK_SHRINK);
  topRow->pack_end(*m_BtnTogglePreview, Gtk::PACK_SHRINK);
  topRow->pack_end(m_ComboAnimeBrightness, Gtk::PACK_SHRINK);
  topRow->pack_end(*lblBri, Gtk::PACK_SHRINK);
  animeBody->pack_start(*topRow, Gtk::PACK_SHRINK);

  // Cairo LED Preview
  animeBody->pack_start(m_AnimePreview, Gtk::PACK_SHRINK);

  // Text Entry + Favorites Row
  auto *textRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  m_EntryScrollText.set_placeholder_text(
      "Enter text to display on AniMe Matrix...");
  m_EntryScrollText.signal_activate().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_apply_text_clicked));
  m_EntryScrollText.signal_changed().connect([this]() {
    m_PreviewOffset = 0;
    update_anime_preview();
    sync_timers();
  });

  m_BtnSaveFavorite =
      make_icon_button("document-save-symbolic", "Save", "btn-subtle");
  m_BtnSaveFavorite->set_tooltip_text("Save current text to quick favorites");
  m_BtnSaveFavorite->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_save_favorite_clicked));

  m_ComboFavorites.signal_changed().connect(
      sigc::mem_fun(*this, &MainWindow::on_combo_favorites_changed));

  textRow->pack_start(m_EntryScrollText, Gtk::PACK_EXPAND_WIDGET);
  textRow->pack_start(*m_BtnSaveFavorite, Gtk::PACK_SHRINK);
  textRow->pack_start(m_ComboFavorites, Gtk::PACK_SHRINK);
  animeBody->pack_start(*textRow, Gtk::PACK_SHRINK);

  // Text Options + Primary Actions
  auto *optsRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  m_ComboTextMode.append("Scrolling Text");
  m_ComboTextMode.append("Static Text");
  m_ComboTextMode.set_active(0);
  m_ComboTextMode.signal_changed().connect([this]() {
    m_PreviewOffset = 0;
    update_anime_preview();
    sync_timers();
  });

  m_ComboScrollSpeed.append("Slow");
  m_ComboScrollSpeed.append("Medium");
  m_ComboScrollSpeed.append("Fast");
  m_ComboScrollSpeed.set_active(1);

  m_ComboTextSize.append("Large (14px)");
  m_ComboTextSize.append("Compact (7px)");
  m_ComboTextSize.set_active(0);
  m_ComboTextSize.signal_changed().connect([this]() {
    m_PreviewOffset = 0;
    update_anime_preview();
  });

  m_BtnApplyText = make_icon_button("media-playback-start-symbolic",
                                    "Apply Text", "btn-primary");
  m_BtnApplyText->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_apply_text_clicked));

  m_BtnStopAnime = make_icon_button("media-playback-stop-symbolic",
                                    "Stop / Clear", "btn-subtle");
  m_BtnStopAnime->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_stop_anime_clicked));

  optsRow->pack_start(m_ComboTextMode, Gtk::PACK_SHRINK);
  optsRow->pack_start(m_ComboScrollSpeed, Gtk::PACK_SHRINK);
  optsRow->pack_start(m_ComboTextSize, Gtk::PACK_SHRINK);
  optsRow->pack_start(*m_BtnApplyText, Gtk::PACK_EXPAND_WIDGET);
  optsRow->pack_start(*m_BtnStopAnime, Gtk::PACK_SHRINK);
  animeBody->pack_start(*optsRow, Gtk::PACK_SHRINK);

  // Official ASUS GIF Gallery & Built-in Presets Row
  auto *galRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  m_GalleryItems = SystemCmd::getAnimeGallery();
  if (m_GalleryItems.empty()) {
    m_ComboGallery.append("No system GIF gallery found");
    m_ComboGallery.set_sensitive(false);
  } else {
    for (const auto &it : m_GalleryItems) {
      m_ComboGallery.append(it.category + " / " + it.name);
    }
  }
  m_ComboGallery.set_active(0);

  m_BtnPlayGallery = make_icon_button("media-playback-start-symbolic",
                                      "Play GIF", "btn-subtle");
  m_BtnPlayGallery->set_sensitive(!m_GalleryItems.empty());
  m_BtnPlayGallery->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_play_gallery_clicked));

  m_BtnAnimeImage =
      make_icon_button("document-open-symbolic", "Browse File", "btn-subtle");
  m_BtnAnimeImage->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_anime_image_clicked));

  m_BtnRogLogo = make_icon_button("", "ROG Logo", "btn-subtle");
  m_BtnRogLogo->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_rog_logo_clicked));

  m_BtnBinaryScroll = make_icon_button("", "Binary Scroll", "btn-subtle");
  m_BtnBinaryScroll->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_binary_scroll_clicked));

  galRow->pack_start(m_ComboGallery, Gtk::PACK_EXPAND_WIDGET);
  galRow->pack_start(*m_BtnPlayGallery, Gtk::PACK_SHRINK);
  galRow->pack_start(*m_BtnAnimeImage, Gtk::PACK_SHRINK);
  galRow->pack_start(*m_BtnRogLogo, Gtk::PACK_SHRINK);
  galRow->pack_start(*m_BtnBinaryScroll, Gtk::PACK_SHRINK);
  animeBody->pack_start(*galRow, Gtk::PACK_SHRINK);

  m_LabelAnimeStatus.set_halign(Gtk::ALIGN_START);
  m_LabelAnimeStatus.set_ellipsize(Pango::ELLIPSIZE_END);
  m_LabelAnimeStatus.get_style_context()->add_class("status-pill");
  animeBody->pack_start(m_LabelAnimeStatus, Gtk::PACK_SHRINK);

  m_PageLighting.pack_start(*animeCard, Gtk::PACK_SHRINK);
}

void MainWindow::init_rgb_ui() {
  m_ComboRGBMode.remove_all();
  auto auraModes = SystemCmd::getSupportedAuraModes();
  if (!auraModes.empty()) {
    for (const auto &m : auraModes)
      m_ComboRGBMode.append(m);
  } else if (AsusWMI::hasKbdRgbSysfs()) {
    m_ComboRGBMode.append("Static");
    m_ComboRGBMode.append("Breathing");
    m_ComboRGBMode.append("Cycle");
    m_ComboRGBMode.append("Strobing");
  } else {
    m_ComboRGBMode.append("Static");
    m_ComboRGBMode.set_sensitive(false);
    m_ColorRGB.set_sensitive(false);
    if (m_BtnApplyRGB)
      m_BtnApplyRGB->set_sensitive(false);
  }
  m_ComboRGBMode.set_active(0);

  int bri = AsusWMI::getKbdBrightness();
  if (bri >= 0 && bri <= 3)
    set_active_kbd_bri_button(bri);
}

void MainWindow::set_active_kbd_bri_button(int level) {
  for (int i = 0; i < 4; ++i) {
    auto *b = m_KbdBriButtons[static_cast<size_t>(i)];
    if (!b)
      continue;
    if (i == level)
      b->get_style_context()->add_class("active-mode");
    else
      b->get_style_context()->remove_class("active-mode");
  }
}

void MainWindow::on_kbd_bri_clicked(int level) {
  bool ok = AsusWMI::setKbdBrightness(level);
  if (!ok) {
    std::string err;
    ok = NativeAuraHid::setBrightness(level, err);
  }
  if (ok) {
    set_active_kbd_bri_button(level);
    Config::save("rgb_brightness", std::to_string(level));
  }
}

void MainWindow::on_swatch_clicked(const std::string &hex) {
  m_ColorRGB.set_rgba(hexToRgba(hex));
  on_apply_aura_clicked();
}

void MainWindow::on_apply_aura_clicked() {
  if (m_LoadingUI)
    return;
  std::string mode = m_ComboRGBMode.get_active_text();
  std::string hex = rgbaToHex(m_ColorRGB.get_rgba());

  CmdResult r = SystemCmd::setAuraMode(mode, hex);
  if (r.ok) {
    Config::set("rgb_mode_name", mode);
    Config::set("rgb_color", hex);
    Config::flush();
    SystemCmd::notify("RogueX Keyboard",
                      "Aura set to " + mode + " (#" + hex + ")");
    return;
  }

  if (AsusWMI::hasKbdRgbSysfs()) {
    int idx = m_ComboRGBMode.get_active_row_number();
    if (idx >= 0 && AsusWMI::setKbdMode(idx)) {
      Config::save("rgb_mode", std::to_string(idx));
      SystemCmd::notify("RogueX Keyboard", "Keyboard mode updated via WMI");
      return;
    }
  }

  SystemCmd::notify("RogueX Keyboard", "Aura error: " + r.output);
}

void MainWindow::init_anime_ui() {
  AnimeState state = SystemCmd::getAnimeState();
  m_AnimeSupported = state.supported;

  if (!state.supported) {
    m_SwitchAnimeDisplay.set_sensitive(false);
    m_CheckAnimeBattery.set_sensitive(false);
    m_ComboAnimeBrightness.set_sensitive(false);
    m_EntryScrollText.set_sensitive(false);
    m_BtnApplyText->set_sensitive(false);
    m_BtnStopAnime->set_sensitive(false);
    m_BtnPlayGallery->set_sensitive(false);
    m_BtnAnimeImage->set_sensitive(false);
    m_BtnRogLogo->set_sensitive(false);
    m_BtnBinaryScroll->set_sensitive(false);
    set_anime_status("AniMe Matrix hardware (USB 0b05:193b) not detected.",
                     true);
    return;
  }

  m_SwitchAnimeDisplay.set_active(state.displayEnabled);
  m_CheckAnimeBattery.set_active(!state.offWhenUnplugged);
  m_ComboAnimeBrightness.set_active(std::clamp(state.brightness, 0, 3));

  AnimeModelSpec spec = NativeAnimeUsb::detectModel();
  std::string backendLabel =
      SystemCmd::useAsusdBackend() ? "asusd" : "Native USB";
  std::string msg =
      state.displayEnabled
          ? (std::string("Ready · ") + spec.name + " AniMe Matrix (" +
             backendLabel + ")")
          : (std::string("AniMe Matrix currently OFF (") + backendLabel + ")");
  if (state.offWhenUnplugged && !AsusWMI::isOnAC())
    msg += " · unplugged: check Keep ON on Battery";
  set_anime_status(msg, false);
}

void MainWindow::set_anime_status(const std::string &msg, bool isError) {
  auto ctx = m_LabelAnimeStatus.get_style_context();
  ctx->remove_class("status-ok");
  ctx->remove_class("status-err");
  ctx->add_class(isError ? "status-err" : "status-ok");
  m_LabelAnimeStatus.set_text(msg);
}

void MainWindow::update_anime_preview() {
  std::string text = m_EntryScrollText.get_text();
  bool staticMode = (m_ComboTextMode.get_active_row_number() == 1);
  bool largeFont = (m_ComboTextSize.get_active_row_number() == 0);
  m_AnimePreview.setPreviewParams(text, largeFont, staticMode, m_PreviewOffset,
                                  m_PreviewPaused);
}

bool MainWindow::on_anime_preview_timer() {
  if (m_PreviewPaused || !is_visible() || m_IsIconified ||
      m_ActivePage != "lighting")
    return true;
  if (m_ComboTextMode.get_active_row_number() != 0)
    return true;
  std::string text = m_EntryScrollText.get_text();
  if (text.empty())
    return true;

  bool largeFont = (m_ComboTextSize.get_active_row_number() == 0);
  int textW = AnimeTextRenderer::measureTextWidth(text, largeFont);
  int speedIdx = m_ComboScrollSpeed.get_active_row_number();
  int step = (speedIdx == 2) ? 3 : (speedIdx == 1 ? 2 : 1);

  m_PreviewOffset += step;
  if (m_PreviewOffset > textW + 18)
    m_PreviewOffset = -48;
  update_anime_preview();
  return true;
}

void MainWindow::on_button_toggle_preview_clicked() {
  m_PreviewPaused = !m_PreviewPaused;
  if (m_BtnTogglePreview) {
    auto *box = dynamic_cast<Gtk::Box *>(m_BtnTogglePreview->get_child());
    if (box) {
      auto children = box->get_children();
      if (children.size() >= 2) {
        if (auto *img = dynamic_cast<Gtk::Image *>(children[0])) {
          img->set_from_icon_name(m_PreviewPaused
                                      ? "media-playback-start-symbolic"
                                      : "media-playback-stop-symbolic",
                                  Gtk::ICON_SIZE_MENU);
        }
        if (auto *lbl = dynamic_cast<Gtk::Label *>(children[1])) {
          lbl->set_text(m_PreviewPaused ? "Play Preview" : "Pause Preview");
        }
      }
    }
  }
  update_anime_preview();
  sync_timers();
}

bool MainWindow::on_switch_anime_display(bool state) {
  if (m_LoadingUI)
    return false;
  CmdResult r = SystemCmd::setAnimeMatrix(state);
  if (r.ok) {
    m_SwitchAnimeDisplay.set_state(state);
    set_anime_status(state ? "AniMe Matrix enabled" : "AniMe Matrix OFF", false);
    return true;
  }
  set_anime_status("Power switch error: " + r.output, true);
  return true;
}

void MainWindow::on_check_anime_battery_toggled() {
  if (m_LoadingUI)
    return;
  bool keepOn = m_CheckAnimeBattery.get_active();
  CmdResult r = SystemCmd::setAnimeOffWhenUnplugged(!keepOn);
  set_anime_status(
      r.ok ? (keepOn ? "AniMe Matrix stays ON on battery"
                     : "AniMe Matrix turns OFF on battery")
           : ("Error: " + r.output),
      !r.ok);
}

void MainWindow::on_combo_anime_brightness_changed() {
  if (m_LoadingUI)
    return;
  int level = m_ComboAnimeBrightness.get_active_row_number();
  if (level < 0)
    return;
  CmdResult r = SystemCmd::setAnimeBrightness(level);
  std::string briName = m_ComboAnimeBrightness.get_active_text();
  set_anime_status(r.ok ? ("Brightness: " + briName) : ("Error: " + r.output),
                   !r.ok);
}

void MainWindow::reload_favorites_combo() {
  m_LoadingUI = true;
  m_ComboFavorites.remove_all();
  m_ComboFavorites.append("Favorites...");
  auto favs = splitPipe(Config::get("anime_favorites",
                                    "Fortis Fortuna Adiuvat|ROG Zephyrus G14"));
  for (const auto &f : favs)
    m_ComboFavorites.append(f);
  m_ComboFavorites.set_active(0);
  m_LoadingUI = false;
}

void MainWindow::on_button_save_favorite_clicked() {
  std::string text = m_EntryScrollText.get_text();
  if (text.empty())
    return;
  // Strip delimiter '|' to keep pipe-separated list safe
  text.erase(std::remove(text.begin(), text.end(), '|'), text.end());
  auto favs = splitPipe(Config::get("anime_favorites",
                                    "Fortis Fortuna Adiuvat|ROG Zephyrus G14"));
  if (std::find(favs.begin(), favs.end(), text) == favs.end()) {
    favs.insert(favs.begin(), text);
    if (favs.size() > 8)
      favs.resize(8);
    Config::save("anime_favorites", joinPipe(favs));
    reload_favorites_combo();
    set_anime_status("Saved to favorites: " + text, false);
  }
}

void MainWindow::on_combo_favorites_changed() {
  if (m_LoadingUI)
    return;
  if (m_ComboFavorites.get_active_row_number() <= 0)
    return;
  std::string chosen = m_ComboFavorites.get_active_text();
  m_EntryScrollText.set_text(chosen);
  m_PreviewOffset = 0;
  update_anime_preview();
  sync_timers();
}

void MainWindow::on_button_apply_text_clicked() {
  std::string text = m_EntryScrollText.get_text();
  if (text.empty()) {
    set_anime_status("Enter text before clicking Apply Text.", true);
    return;
  }

  int speedIdx = m_ComboScrollSpeed.get_active_row_number();
  bool staticMode = (m_ComboTextMode.get_active_row_number() == 1);
  bool largeFont = (m_ComboTextSize.get_active_row_number() == 0);

  if (m_ComboAnimeBrightness.get_active_row_number() == 0) {
    m_LoadingUI = true;
    m_ComboAnimeBrightness.set_active(2);
    m_LoadingUI = false;
    SystemCmd::setAnimeBrightness(2);
  }

  CmdResult r = SystemCmd::playAnimeText(text, speedIdx, staticMode, largeFont);
  if (r.ok) {
    m_LoadingUI = true;
    m_SwitchAnimeDisplay.set_active(true);
    m_SwitchAnimeDisplay.set_state(true);
    m_LoadingUI = false;

    Config::set("scroll_text", text);
    Config::set("scroll_speed", std::to_string(speedIdx));
    Config::set("anime_text_static", staticMode ? "1" : "0");
    Config::set("anime_text_large", largeFont ? "1" : "0");
    Config::flush();

    set_anime_status(r.output, false);
    SystemCmd::notify("RogueX AniMe Matrix", r.output);
  } else {
    set_anime_status(r.output, true);
  }
}

void MainWindow::on_button_stop_anime_clicked() {
  CmdResult r = SystemCmd::clearAnimeDisplay();
  set_anime_status(r.ok ? "Playback stopped and display cleared."
                        : ("Clear error: " + r.output),
                   !r.ok);
}

void MainWindow::on_button_play_gallery_clicked() {
  int idx = m_ComboGallery.get_active_row_number();
  if (idx < 0 || static_cast<size_t>(idx) >= m_GalleryItems.size())
    return;
  const auto &item = m_GalleryItems[static_cast<size_t>(idx)];
  CmdResult r = SystemCmd::setAnimeGif(item.path);
  if (r.ok) {
    m_LoadingUI = true;
    m_SwitchAnimeDisplay.set_active(true);
    m_SwitchAnimeDisplay.set_state(true);
    m_LoadingUI = false;
  }
  set_anime_status(r.ok ? r.output : ("Gallery error: " + r.output), !r.ok);
}

void MainWindow::on_button_anime_image_clicked() {
  Gtk::FileChooserDialog dialog(*this, "Select AniMe Matrix Image or GIF",
                                Gtk::FILE_CHOOSER_ACTION_OPEN);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Open", Gtk::RESPONSE_OK);

  auto filter = Gtk::FileFilter::create();
  filter->set_name("Images & Animations (PNG / GIF / JPG)");
  filter->add_mime_type("image/png");
  filter->add_mime_type("image/gif");
  filter->add_mime_type("image/jpeg");
  dialog.add_filter(filter);

  if (dialog.run() != Gtk::RESPONSE_OK)
    return;

  std::string filename = dialog.get_filename();
  std::string lower = filename;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  CmdResult r = (lower.size() >= 4 &&
                 lower.compare(lower.size() - 4, 4, ".gif") == 0)
                    ? SystemCmd::setAnimeGif(filename)
                    : SystemCmd::setAnimeImage(filename);
  if (r.ok) {
    m_LoadingUI = true;
    m_SwitchAnimeDisplay.set_active(true);
    m_SwitchAnimeDisplay.set_state(true);
    m_LoadingUI = false;
  }
  set_anime_status(r.ok ? r.output : ("Error: " + r.output), !r.ok);
}

void MainWindow::on_button_rog_logo_clicked() {
  CmdResult r = SystemCmd::setAnimeBuiltin("RogLogoGlitch");
  if (r.ok) {
    m_LoadingUI = true;
    m_SwitchAnimeDisplay.set_active(true);
    m_SwitchAnimeDisplay.set_state(true);
    m_LoadingUI = false;
  }
  set_anime_status(r.ok ? "Built-in animation: ROG Logo Glitch"
                        : ("Error: " + r.output),
                   !r.ok);
}

void MainWindow::on_button_binary_scroll_clicked() {
  CmdResult r = SystemCmd::setAnimeBuiltin("BinaryBannerScroll");
  if (r.ok) {
    m_LoadingUI = true;
    m_SwitchAnimeDisplay.set_active(true);
    m_SwitchAnimeDisplay.set_state(true);
    m_LoadingUI = false;
  }
  set_anime_status(r.ok ? "Built-in animation: Binary Banner Scroll"
                        : ("Error: " + r.output),
                   !r.ok);
}

// ==========================
// PAGE 5: SYSTEM, MAINTENANCE & ABOUT
// ==========================

void MainWindow::build_page_system() {
  m_PageSystem.set_border_width(20);
  m_ScrollSystem.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  m_ScrollSystem.add(m_PageSystem);
  m_Stack.add(m_ScrollSystem, "system");

  auto *hdrBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));
  auto *title = Gtk::manage(new Gtk::Label("System & Settings"));
  title->set_halign(Gtk::ALIGN_START);
  title->get_style_context()->add_class("page-title");
  auto *sub = Gtk::manage(new Gtk::Label(
      "Automation rules, user profiles, cache maintenance, and updates."));
  sub->set_halign(Gtk::ALIGN_START);
  sub->get_style_context()->add_class("page-sub");
  hdrBox->pack_start(*title, Gtk::PACK_SHRINK);
  hdrBox->pack_start(*sub, Gtk::PACK_SHRINK);
  m_PageSystem.pack_start(*hdrBox, Gtk::PACK_SHRINK);

  // Card: Automation & Profiles
  Gtk::Box *autoBody = nullptr;
  auto *autoCard = make_card("AUTOMATION & PROFILES", autoBody);

  auto addSwitchRow = [&](const std::string &lbl, const std::string &desc,
                          Gtk::Switch &sw,
                          bool (MainWindow::*handler)(bool)) {
    auto *row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
    auto *txt = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 1));
    auto *t = Gtk::manage(new Gtk::Label(lbl));
    t->set_halign(Gtk::ALIGN_START);
    auto *d = Gtk::manage(new Gtk::Label(desc));
    d->set_halign(Gtk::ALIGN_START);
    d->get_style_context()->add_class("page-sub");
    txt->pack_start(*t, Gtk::PACK_SHRINK);
    txt->pack_start(*d, Gtk::PACK_SHRINK);
    sw.set_valign(Gtk::ALIGN_CENTER);
    sw.signal_state_set().connect(sigc::mem_fun(*this, handler), false);
    row->pack_start(*txt, Gtk::PACK_EXPAND_WIDGET);
    row->pack_end(sw, Gtk::PACK_SHRINK);
    autoBody->pack_start(*row, Gtk::PACK_SHRINK);
  };

  addSwitchRow("Auto-Switch Power Profile (AC / Battery)",
               "Switch to Silent on battery and Balanced on AC without touching "
               "display refresh rate (5s delay, zero X11 freeze)",
               m_SwitchAutoOptimize, &MainWindow::on_switch_auto_optimize);
  addSwitchRow("Auto-Switch Refresh Rate (60Hz on Battery)",
               "Optional: also switch panel to hardware EDID 60Hz on battery "
               "(keep OFF on AMD Renoir TearFree setups)",
               m_SwitchAutoHz, &MainWindow::on_switch_auto_hz);
  addSwitchRow("Auto Game Mode",
               "Switch to Turbo when Steam, Lutris, Heroic, Dota 2, or CS2 is "
               "running",
               m_SwitchAutoGameMode, &MainWindow::on_switch_auto_gamemode);
  addSwitchRow("Start Minimized on Login",
               "Autostart RogueX in system tray after 5s Cinnamon delay "
               "(~/.config/autostart/roguex.desktop)",
               m_SwitchAutostart, &MainWindow::on_switch_autostart);
  addSwitchRow("Restore Hardware State on Startup",
               "Re-apply saved charge limit, fan mode/curve, and Aura RGB on boot",
               m_SwitchRestoreBoot, &MainWindow::on_switch_restore_boot);
  addSwitchRow("Restore AniMe Matrix on Login",
               "Automatically resume saved AniMe Matrix text when autostarted",
               m_SwitchRestoreAnime, &MainWindow::on_switch_restore_anime);

  DaemonStatus ds = SystemCmd::getDaemonStatus();
  m_LabelBackendDiag.set_text(
      "Active Backend: " + SystemCmd::getBackendSummary() +
      " · hwmon Fan: " + (ds.nativeHwmonFan ? "OK" : "N/A") +
      " · Aura HID: " + (ds.nativeAuraHid ? "OK" : "N/A") +
      " · AniMe USB: " + (ds.nativeAnimeUsb ? "OK" : "N/A"));
  m_LabelBackendDiag.set_halign(Gtk::ALIGN_START);
  m_LabelBackendDiag.get_style_context()->add_class("status-pill");
  autoBody->pack_start(m_LabelBackendDiag, Gtk::PACK_SHRINK);

  auto *profRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
  m_ComboProfiles.append("Profile 1");
  m_ComboProfiles.append("Profile 2");
  m_ComboProfiles.append("Profile 3");
  m_ComboProfiles.set_active(0);

  auto *btnSave =
      make_icon_button("document-save-symbolic", "Save Profile", "btn-subtle");
  auto *btnLoad =
      make_icon_button("document-open-symbolic", "Load Profile", "btn-subtle");
  auto *btnKeys = make_icon_button(
      "preferences-desktop-keyboard-shortcuts-symbolic", "Shortcuts",
      "btn-subtle");
  btnSave->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_save_profile_clicked));
  btnLoad->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_load_profile_clicked));
  btnKeys->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_shortcuts_clicked));

  profRow->pack_start(m_ComboProfiles, Gtk::PACK_EXPAND_WIDGET);
  profRow->pack_start(*btnSave, Gtk::PACK_SHRINK);
  profRow->pack_start(*btnLoad, Gtk::PACK_SHRINK);
  profRow->pack_start(*btnKeys, Gtk::PACK_SHRINK);
  autoBody->pack_start(*profRow, Gtk::PACK_SHRINK);
  m_PageSystem.pack_start(*autoCard, Gtk::PACK_SHRINK);

  // Card: System Maintenance (with real MB cache readouts)
  Gtk::Box *cleanBody = nullptr;
  auto *cleanCard = make_card("SYSTEM MAINTENANCE", cleanBody);

  auto *trashRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  m_LabelTrashSize.set_text("User Trash: scanning...");
  m_LabelTrashSize.set_halign(Gtk::ALIGN_START);
  m_LabelTrashSize.get_style_context()->add_class("mono");
  m_BtnCleanTrash =
      make_icon_button("user-trash-symbolic", "Empty Trash", "btn-subtle");
  m_BtnCleanTrash->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_clean_trash_clicked));
  trashRow->pack_start(m_LabelTrashSize, Gtk::PACK_EXPAND_WIDGET);
  trashRow->pack_end(*m_BtnCleanTrash, Gtk::PACK_SHRINK);

  auto *thumbRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  m_LabelThumbsSize.set_text("Thumbnails Cache: scanning...");
  m_LabelThumbsSize.set_halign(Gtk::ALIGN_START);
  m_LabelThumbsSize.get_style_context()->add_class("mono");
  m_BtnCleanThumbs = make_icon_button("edit-clear-all-symbolic",
                                      "Clean Thumbnails", "btn-subtle");
  m_BtnCleanThumbs->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_clean_thumbs_clicked));
  thumbRow->pack_start(m_LabelThumbsSize, Gtk::PACK_EXPAND_WIDGET);
  thumbRow->pack_end(*m_BtnCleanThumbs, Gtk::PACK_SHRINK);

  auto *aptRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 10));
  auto *aptLbl = Gtk::manage(new Gtk::Label("APT Package Cache (requires pkexec)"));
  aptLbl->set_halign(Gtk::ALIGN_START);
  m_BtnAptClean =
      make_icon_button("system-run-symbolic", "Apt Clean", "btn-subtle");
  m_BtnAptClean->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_apt_clean_clicked));
  aptRow->pack_start(*aptLbl, Gtk::PACK_EXPAND_WIDGET);
  aptRow->pack_end(*m_BtnAptClean, Gtk::PACK_SHRINK);

  cleanBody->pack_start(*trashRow, Gtk::PACK_SHRINK);
  cleanBody->pack_start(*thumbRow, Gtk::PACK_SHRINK);
  cleanBody->pack_start(*aptRow, Gtk::PACK_SHRINK);
  m_PageSystem.pack_start(*cleanCard, Gtk::PACK_SHRINK);

  // Card: Compact About & Updates
  Gtk::Box *aboutBody = nullptr;
  auto *aboutCard = make_card("ABOUT ROGUEX", aboutBody);

  auto *aboutRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 14));
  try {
    std::string logoPath = resolve_asset("ROGueX.png");
    if (fs::exists(logoPath)) {
      auto *logo = Gtk::manage(new Gtk::Image(
          Gdk::Pixbuf::create_from_file(logoPath, 52, 52, true)));
      aboutRow->pack_start(*logo, Gtk::PACK_SHRINK);
    }
  } catch (...) {
  }

  auto *meta = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));
  auto *lblV = Gtk::manage(
      new Gtk::Label(std::string("RogueX v") + APP_VERSION +
                     " — ASUS ROG Hardware Control Center"));
  lblV->set_halign(Gtk::ALIGN_START);
  auto *lblA = Gtk::manage(
      new Gtk::Label("Author: Nurdyansa (nurdyansa@gmail.com) · GPL-3.0"));
  lblA->set_halign(Gtk::ALIGN_START);
  lblA->get_style_context()->add_class("page-sub");
  meta->pack_start(*lblV, Gtk::PACK_SHRINK);
  meta->pack_start(*lblA, Gtk::PACK_SHRINK);

  m_BtnCheckUpdate =
      make_icon_button("view-refresh-symbolic", "Check Updates", "btn-subtle");
  m_BtnCheckUpdate->signal_clicked().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_check_update_clicked));

  auto *btnDonate = Gtk::manage(
      new Gtk::LinkButton("https://www.paypal.com/paypalme/nurdyansa", "Donate"));
  btnDonate->set_valign(Gtk::ALIGN_CENTER);

  aboutRow->pack_start(*meta, Gtk::PACK_EXPAND_WIDGET);
  aboutRow->pack_end(*btnDonate, Gtk::PACK_SHRINK);
  aboutRow->pack_end(*m_BtnCheckUpdate, Gtk::PACK_SHRINK);
  aboutBody->pack_start(*aboutRow, Gtk::PACK_SHRINK);
  m_PageSystem.pack_start(*aboutCard, Gtk::PACK_SHRINK);
}

// ==========================
// TELEMETRY & AUTOMATION LOOP
// ==========================

void MainWindow::refresh_cached_display_and_gpu() {
  m_CachedPrimaryDisplay = SystemCmd::getPrimaryDisplay();
  m_CachedRefreshRate = SystemCmd::getRefreshRate();
  m_CachedGpuMode = SystemCmd::getCurrentGPUMode();
}

void MainWindow::poll_dgpu_temp_async() {
  if (m_DgpuPollInFlight.exchange(true))
    return;
  auto alive = m_Alive;
  std::thread([this, alive]() {
    int temp = AsusWMI::getDGPUTemp();
    if (alive && alive->load()) {
      m_CachedDgpuTemp.store(temp);
      m_DgpuPollInFlight.store(false);
    }
  }).detach();
}

bool MainWindow::on_telemetry_timer() {
  BatteryTelemetry bat = AsusWMI::getBatteryTelemetry();

  // Native One-Shot 100% Charge auto-restore when battery reaches Full / 100%
  int restoredLimit = 0;
  if (SystemCmd::checkAndCompleteNativeOneShot(bat.status, bat.percent,
                                               restoredLimit)) {
    m_LoadingUI = true;
    m_ScaleChargeLimit.set_value(restoredLimit);
    m_LabelChargeLimit.set_text("Limit: " + std::to_string(restoredLimit) +
                                "%");
    m_LoadingUI = false;
    update_oneshot_button_style();
    SystemCmd::notify("RogueX Battery",
                      "Battery reached 100%. Charge limit restored to " +
                          std::to_string(restoredLimit) + "%.");
  }

  // Power transition logic runs even while minimized to tray
  if (bat.onAC != m_IsPlugged) {
    m_IsPlugged = bat.onAC;
    if (m_SwitchAutoOptimize.get_active() || m_SwitchAutoHz.get_active()) {
      m_OptimizeTimer.disconnect();
      m_OptimizeTimer = Glib::signal_timeout().connect(
          sigc::mem_fun(*this, &MainWindow::on_optimize_timer), 5000);
    }
    // Native Standalone enforcement of AniMe Matrix off-on-battery policy
    if (!SystemCmd::useAsusdBackend() && m_AnimeSupported &&
        !m_CheckAnimeBattery.get_active()) {
      if (!bat.onAC && m_SwitchAnimeDisplay.get_active()) {
        SystemCmd::setAnimeMatrix(false);
        m_AnimeOffByBattery = true;
      } else if (bat.onAC && m_AnimeOffByBattery) {
        SystemCmd::setAnimeMatrix(true);
        m_AnimeOffByBattery = false;
      }
    }
  }

  // Tray-idle fast path: when window is hidden or minimized, skip all GPU/sensor
  // polling and UI redraws so RogueX uses ~0% CPU and spawns 0 subprocesses.
  if (!is_visible() || m_IsIconified) {
    if (m_StatusIcon) {
      std::string trayTip = "RogueX v" + std::string(APP_VERSION) + " (Tray)\n" +
                            (bat.onAC ? "AC " : "Bat ") +
                            (bat.percent >= 0 ? std::to_string(bat.percent) + "%"
                                              : "--");
      m_StatusIcon->set_tooltip_text(trayTip);
    }
    return true;
  }

  // Fast pure-sysfs sensor reads (< 0.3ms, zero fork/exec)
  int cpuC = AsusWMI::getCPUTemp();
  int igpuC = AsusWMI::getIGPUTemp();
  int cpuRpm = AsusWMI::getCPUFanRPM();
  int gpuRpm = AsusWMI::getGPUFanRPM();
  std::string dgpuState = AsusWMI::getDGPUState();

  // Poll nvidia-smi asynchronously every ~7.5s ONLY when dGPU is already Active
  if (dgpuState != "Active") {
    m_CachedDgpuTemp.store(-1);
  } else if ((m_TelemetryTick % 3) == 0) {
    poll_dgpu_temp_async();
  }
  ++m_TelemetryTick;
  int dgpuC = m_CachedDgpuTemp.load();

  const std::string &rate = m_CachedRefreshRate;
  const std::string &gpuMode = m_CachedGpuMode;

  // KPI 1: CPU
  m_KpiCpuVal.set_text(cpuC > 0 ? std::to_string(cpuC) + "°C" : "--");
  set_temp_color_class(m_KpiCpuVal, cpuC);
  m_KpiCpuMeta.set_text(cpuRpm >= 0 ? std::to_string(cpuRpm) + " RPM"
                                    : "Fan N/A");

  // KPI 2: GPU
  int mainGpu = (dgpuC > 0) ? dgpuC : igpuC;
  std::string gpuTag = (dgpuC > 0) ? "dGPU " : "iGPU ";
  m_KpiGpuVal.set_text(mainGpu > 0 ? gpuTag + std::to_string(mainGpu) + "°C"
                                   : "--");
  set_temp_color_class(m_KpiGpuVal, mainGpu);
  std::string gpuMeta =
      (gpuRpm >= 0 ? std::to_string(gpuRpm) + " RPM" : "Fan N/A") + " · " +
      dgpuState;
  m_KpiGpuMeta.set_text(gpuMeta);

  // KPI 3: Battery
  std::ostringstream bVal, bMeta, bDet;
  bVal << (bat.percent >= 0 ? std::to_string(bat.percent) + "%" : "--")
       << (bat.onAC ? " · AC" : " · Bat");
  m_KpiBatVal.set_text(bVal.str());

  bMeta << std::fixed << std::setprecision(1);
  if (bat.onAC && bat.status == "Charging" && bat.watts > 0.1)
    bMeta << "+" << bat.watts << "W";
  else if (!bat.onAC && bat.watts > 0.1)
    bMeta << "-" << bat.watts << "W";
  else
    bMeta << "Idle";
  bMeta << std::setprecision(0) << " · H:" << bat.healthPct << "%";
  m_KpiBatMeta.set_text(bMeta.str());

  bDet << std::fixed << std::setprecision(1) << bat.energyNowWh << " / "
       << bat.energyFullWh << " Wh  (Design " << bat.energyDesignWh
       << " Wh · Health " << std::setprecision(0) << bat.healthPct << "% · "
       << std::setprecision(1) << bat.voltageV << "V)";
  m_LabelBatDetail.set_text(bDet.str());
  m_BarBatHealth.set_fraction(std::clamp(bat.healthPct / 100.0, 0.0, 1.0));

  // KPI 4: Display (uses cached xrandr/GPU values to avoid X11 RandR stutters)
  m_KpiDispVal.set_text(rate.empty() ? "? Hz" : rate);
  m_KpiDispMeta.set_text((gpuMode.empty() ? "GPU" : gpuMode) + " · " +
                         (m_CachedPrimaryDisplay.empty()
                              ? "Display"
                              : m_CachedPrimaryDisplay));

  // Sync Thermal Page Widgets
  m_FanCurveCanvas.setLiveTemp(cpuC);
  m_ThermalSparkline.pushSample(cpuC, mainGpu);
  std::string rpmStr =
      "CPU " + (cpuRpm >= 0 ? std::to_string(cpuRpm) : "--") + " RPM · GPU " +
      (gpuRpm >= 0 ? std::to_string(gpuRpm) : "--") + " RPM";
  m_LabelRpmBadge.set_text(rpmStr);
  m_LabelDgpuPill.set_text("NVIDIA dGPU: " + dgpuState);

  if (m_StatusIcon) {
    m_StatusIcon->set_tooltip_text("RogueX v" + std::string(APP_VERSION) +
                                   "\nCPU: " + std::to_string(cpuC) +
                                   "°C (" + std::to_string(cpuRpm) +
                                   " RPM)\nGPU: " + std::to_string(mainGpu) +
                                   "°C\n" + AsusWMI::getBatteryInfo());
  }
  return true;
}

bool MainWindow::on_optimize_timer() {
  std::vector<std::string> applied;

  if (m_IsPlugged) {
    if (m_SwitchAutoOptimize.get_active()) {
      // Avoid redundant daemon write if asusd already switched to Balanced (0)
      if (AsusWMI::getFanMode() != 0)
        SystemCmd::setPlatformProfile(0);
      set_active_mode_button(0);
      applied.push_back("Balanced");
    }
    if (m_SwitchAutoHz.get_active()) {
      int maxHz = SystemCmd::getMaxRefreshRate();
      SystemCmd::setRefreshRate(maxHz);
      m_CachedRefreshRate = std::to_string(maxHz) + "Hz";
      set_active_rate_button(maxHz);
      applied.push_back(m_CachedRefreshRate);
    }
    if (!applied.empty()) {
      std::string msg = "AC: " + applied[0] +
                        (applied.size() > 1 ? " + " + applied[1] : "");
      SystemCmd::notify("RogueX Power Transition", msg);
    }
  } else {
    if (m_SwitchAutoOptimize.get_active()) {
      // Avoid redundant daemon write if asusd already switched to Silent (2)
      if (AsusWMI::getFanMode() != 2)
        SystemCmd::setPlatformProfile(2);
      set_active_mode_button(2);
      applied.push_back("Silent");
    }
    if (m_SwitchAutoHz.get_active()) {
      SystemCmd::setRefreshRate(60);
      m_CachedRefreshRate = "60Hz";
      set_active_rate_button(60);
      applied.push_back("60Hz (EDID)");
    }
    if (!applied.empty()) {
      std::string msg = "Battery: " + applied[0] +
                        (applied.size() > 1 ? " + " + applied[1] : "");
      SystemCmd::notify("RogueX Power Transition", msg);
    }
  }
  return false;
}

bool MainWindow::on_gamemode_timer() {
  if (!m_SwitchAutoGameMode.get_active())
    return true;

  static const std::vector<std::string> kGames = {
      "steam", "lutris", "heroic", "dota2", "cs2", "wine64-preloade"};
  bool gameRunning = SystemCmd::checkAnyProcess(kGames);

  if (gameRunning && !m_GameModeActive) {
    m_PreviousFanMode = AsusWMI::getFanMode();
    if (m_PreviousFanMode != 1) {
      SystemCmd::setPlatformProfile(1);
      set_active_mode_button(1);
      SystemCmd::notify("RogueX Game Mode", "Game detected: Turbo enabled");
    }
    m_GameModeActive = true;
  } else if (!gameRunning && m_GameModeActive) {
    if (m_PreviousFanMode >= 0) {
      SystemCmd::setPlatformProfile(m_PreviousFanMode);
      set_active_mode_button(m_PreviousFanMode);
      SystemCmd::notify("RogueX Game Mode", "Game ended: Profile restored");
    }
    m_GameModeActive = false;
  }
  return true;
}

bool MainWindow::on_switch_auto_optimize(bool state) {
  if (m_LoadingUI)
    return false;
  Config::save("auto_optimize", state ? "1" : "0");
  m_SwitchAutoOptimize.set_state(state);
  return true;
}

bool MainWindow::on_switch_auto_hz(bool state) {
  if (m_LoadingUI)
    return false;
  Config::save("auto_optimize_hz", state ? "1" : "0");
  m_SwitchAutoHz.set_state(state);
  return true;
}

void MainWindow::sync_timers() {
  bool activeVisible = is_visible() && !m_IsIconified && !m_StartMinimized;
  // Once user shows window after --minimized launch, clear initial flag
  if (is_visible() && !m_IsIconified) {
    m_StartMinimized = false;
    activeVisible = true;
  }

  // Adaptive telemetry interval: 2.5s while visible, 8s while hidden in tray
  int desiredTelemetryMs = activeVisible ? 2500 : 8000;
  if (m_TelemetryIntervalMs != desiredTelemetryMs || !m_TelemetryTimer.connected()) {
    m_TelemetryTimer.disconnect();
    m_TelemetryIntervalMs = desiredTelemetryMs;
    m_TelemetryTimer = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &MainWindow::on_telemetry_timer),
        static_cast<unsigned int>(desiredTelemetryMs));
  }

  // Connect Game Mode polling ONLY when enabled (0 wakeups when OFF)
  bool wantGameMode = m_SwitchAutoGameMode.get_active();
  if (wantGameMode && !m_GameModeTimer.connected()) {
    m_GameModeTimer = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &MainWindow::on_gamemode_timer), 5000);
  } else if (!wantGameMode && m_GameModeTimer.connected()) {
    m_GameModeTimer.disconnect();
  }

  // Connect AniMe preview timer ONLY while Lighting scrolling preview is visible
  bool wantPreview = activeVisible && m_ActivePage == "lighting" &&
                     !m_PreviewPaused &&
                     m_ComboTextMode.get_active_row_number() == 0 &&
                     !m_EntryScrollText.get_text().empty();
  if (wantPreview && !m_PreviewTimer.connected()) {
    m_PreviewTimer = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &MainWindow::on_anime_preview_timer), 180);
  } else if (!wantPreview && m_PreviewTimer.connected()) {
    m_PreviewTimer.disconnect();
  }
}

bool MainWindow::on_switch_auto_gamemode(bool state) {
  if (m_LoadingUI)
    return false;
  Config::save("auto_gamemode", state ? "1" : "0");
  m_SwitchAutoGameMode.set_state(state);
  sync_timers();
  return true;
}

bool MainWindow::on_switch_autostart(bool state) {
  if (m_LoadingUI)
    return false;
  std::string path = autostartDesktopPath();
  if (path.empty())
    return false;

  std::error_code ec;
  if (state) {
    fs::create_directories(fs::path(path).parent_path(), ec);
    std::ofstream out(path, std::ios::trunc);
    if (out.is_open()) {
      out << "[Desktop Entry]\n"
          << "Type=Application\n"
          << "Name=RogueX Control Center\n"
          << "Comment=ASUS ROG Hardware Control Center (Tray + Hardware Restore)\n"
          << "Exec=/usr/local/bin/roguex --minimized\n"
          << "Icon=roguex\n"
          << "Terminal=false\n"
          << "X-GNOME-Autostart-enabled=true\n"
          << "X-GNOME-Autostart-Delay=5\n"
          << "X-MATE-Autostart-Delay=5\n";
      out.flush();
    }
  } else {
    fs::remove(path, ec);
  }
  Config::save("autostart_enabled", state ? "1" : "0");
  m_SwitchAutostart.set_state(state);
  if (m_TrayAutostartItem && m_TrayAutostartItem->get_active() != state) {
    m_LoadingUI = true;
    m_TrayAutostartItem->set_active(state);
    m_LoadingUI = false;
  }
  return true;
}

bool MainWindow::on_switch_restore_boot(bool state) {
  if (m_LoadingUI)
    return false;
  Config::save("restore_on_boot", state ? "1" : "0");
  m_SwitchRestoreBoot.set_state(state);
  return true;
}

bool MainWindow::on_switch_restore_anime(bool state) {
  if (m_LoadingUI)
    return false;
  Config::save("anime_restore_on_boot", state ? "1" : "0");
  m_SwitchRestoreAnime.set_state(state);
  return true;
}

void MainWindow::apply_startup_restore() {
  // Re-apply saved hardware preferences on boot/autostart (especially vital in
  // Native Standalone mode where no asusd daemon persists hardware state).
  if (!SystemCmd::isNativeOneShotActive()) {
    int lim = Config::getInt("charge_limit", -1);
    if (lim >= 40 && lim <= 100) {
      AsusWMI::setChargeLimit(lim);
    }
  }

  int fanMode = Config::getInt("fan_mode", -1);
  if (fanMode >= 0 && fanMode <= 2) {
    SystemCmd::setPlatformProfile(fanMode);
    set_active_mode_button(fanMode);
  }

  if (Config::getBool("fan_curve_enabled", false) &&
      !SystemCmd::useAsusdBackend()) {
    std::string prof = Config::get("fan_curve_profile", "Balanced");
    std::string target = Config::get("fan_curve_target", "CPU + GPU");
    SystemCmd::applyCustomFanCurve(prof, target, m_FanCurveCanvas.getValues());
  }

  int kbdBri = Config::getInt("rgb_brightness", -1);
  if (kbdBri >= 0 && kbdBri <= 3) {
    if (!AsusWMI::setKbdBrightness(kbdBri)) {
      std::string err;
      NativeAuraHid::setBrightness(kbdBri, err);
    }
    set_active_kbd_bri_button(kbdBri);
  }

  std::string rgbName = Config::get("rgb_mode_name");
  std::string rgbColor = Config::get("rgb_color", "e11d48");
  if (!rgbName.empty() && !SystemCmd::useAsusdBackend()) {
    SystemCmd::setAuraMode(rgbName, rgbColor);
  }

  if (m_AnimeSupported && Config::getBool("anime_restore_on_boot", true)) {
    std::string scrollText = Config::get("scroll_text");
    if (!scrollText.empty() && !SystemCmd::isAnimePlaybackRunning()) {
      int speedIdx = std::clamp(Config::getInt("scroll_speed", 1), 0, 2);
      bool staticMode = Config::getBool("anime_text_static", false);
      bool largeFont = Config::getBool("anime_text_large", true);
      SystemCmd::playAnimeText(scrollText, speedIdx, staticMode, largeFont);
    }
  }
}

// ==========================
// MAINTENANCE, PROFILES & SETTINGS
// ==========================

void MainWindow::refresh_cache_sizes_async() {
  std::thread([this]() {
    uint64_t trashB = SystemCmd::getTrashSizeBytes();
    uint64_t thumbB = SystemCmd::getThumbnailsSizeBytes();
    std::string tStr = "User Trash: " + SystemCmd::formatBytes(trashB);
    std::string cStr = "Thumbnails Cache: " + SystemCmd::formatBytes(thumbB);
    Glib::signal_idle().connect_once([this, tStr, cStr]() {
      m_LabelTrashSize.set_text(tStr);
      m_LabelThumbsSize.set_text(cStr);
    });
  }).detach();
}

void MainWindow::on_button_clean_trash_clicked() {
  m_BtnCleanTrash->set_sensitive(false);
  std::thread([this]() {
    CmdResult r = SystemCmd::cleanTrash();
    Glib::signal_idle().connect_once([this, r]() {
      m_BtnCleanTrash->set_sensitive(true);
      SystemCmd::notify("RogueX Cleaner", r.output);
      refresh_cache_sizes_async();
    });
  }).detach();
}

void MainWindow::on_button_clean_thumbs_clicked() {
  m_BtnCleanThumbs->set_sensitive(false);
  std::thread([this]() {
    CmdResult r = SystemCmd::cleanThumbnails();
    Glib::signal_idle().connect_once([this, r]() {
      m_BtnCleanThumbs->set_sensitive(true);
      SystemCmd::notify("RogueX Cleaner", r.output);
      refresh_cache_sizes_async();
    });
  }).detach();
}

void MainWindow::on_button_apt_clean_clicked() {
  m_BtnAptClean->set_sensitive(false);
  std::thread([this]() {
    CmdResult r = SystemCmd::cleanAptCache();
    Glib::signal_idle().connect_once([this, r]() {
      m_BtnAptClean->set_sensitive(true);
      SystemCmd::notify("RogueX Cleaner", r.output);
    });
  }).detach();
}

void MainWindow::on_button_check_update_clicked() {
  m_BtnCheckUpdate->set_sensitive(false);
  std::thread([this]() {
    std::string result = SystemCmd::checkGitHubRelease(APP_VERSION);
    Glib::signal_idle().connect_once([this, result]() {
      m_BtnCheckUpdate->set_sensitive(true);
      Gtk::MessageDialog dialog(*this, "Update Check", false, Gtk::MESSAGE_INFO,
                                Gtk::BUTTONS_OK);
      dialog.set_secondary_text(result);
      dialog.run();
    });
  }).detach();
}

void MainWindow::on_button_shortcuts_clicked() {
  Gtk::MessageDialog dialog(*this, "Keyboard Shortcuts Helper", false,
                            Gtk::MESSAGE_INFO, Gtk::BUTTONS_OK);
  dialog.set_secondary_text(
      "Bind custom shortcuts in Settings -> Keyboard -> Shortcuts:\n\n"
      "Cycle Fan Mode:   roguex --toggle-fan\n"
      "Battery Telemetry: roguex --battery\n"
      "AniMe Scroll Text: roguex --anime-text \"Your Text\"\n"
      "Launch GUI:       roguex");
  dialog.run();
}

void MainWindow::on_button_save_profile_clicked() {
  std::string name = m_ComboProfiles.get_active_text();
  if (name.empty())
    return;
  Config::set(name + "_fan", std::to_string(AsusWMI::getFanMode()));
  Config::set(name + "_rgb_name", m_ComboRGBMode.get_active_text());
  Config::set(name + "_rgb_color", rgbaToHex(m_ColorRGB.get_rgba()));
  Config::set(name + "_charge",
              std::to_string(static_cast<int>(m_ScaleChargeLimit.get_value())));
  Config::set(name + "_scroll_text", m_EntryScrollText.get_text());
  Config::flush();
  SystemCmd::notify("RogueX Profiles", "Saved " + name);
}

void MainWindow::on_button_load_profile_clicked() {
  std::string name = m_ComboProfiles.get_active_text();
  if (name.empty())
    return;

  int fan = Config::getInt(name + "_fan", -1);
  if (fan >= 0 && fan <= 2) {
    SystemCmd::setPlatformProfile(fan);
    set_active_mode_button(fan);
  }
  int charge = Config::getInt(name + "_charge", -1);
  if (charge >= 40 && charge <= 100) {
    m_LoadingUI = true;
    m_ScaleChargeLimit.set_value(charge);
    m_LabelChargeLimit.set_text("Limit: " + std::to_string(charge) + "%");
    m_LoadingUI = false;
    AsusWMI::setChargeLimit(charge);
  }
  std::string rgbName = Config::get(name + "_rgb_name");
  std::string rgbColor = Config::get(name + "_rgb_color", "e11d48");
  if (!rgbName.empty()) {
    m_LoadingUI = true;
    m_ComboRGBMode.set_active_text(rgbName);
    m_ColorRGB.set_rgba(hexToRgba(rgbColor));
    m_LoadingUI = false;
    SystemCmd::setAuraMode(rgbName, rgbColor);
  }
  std::string scrollText = Config::get(name + "_scroll_text");
  if (!scrollText.empty()) {
    m_EntryScrollText.set_text(scrollText);
    update_anime_preview();
  }
  SystemCmd::notify("RogueX Profiles", "Loaded " + name);
}

void MainWindow::load_settings() {
  std::string rgbName = Config::get("rgb_mode_name");
  if (!rgbName.empty())
    m_ComboRGBMode.set_active_text(rgbName);
  std::string rgbColor = Config::get("rgb_color");
  if (rgbColor.size() == 6)
    m_ColorRGB.set_rgba(hexToRgba(rgbColor));

  m_SwitchAutoGameMode.set_active(Config::getBool("auto_gamemode", false));
  m_SwitchAutoOptimize.set_active(Config::getBool("auto_optimize", false));
  m_SwitchAutoHz.set_active(Config::getBool("auto_optimize_hz", false));
  std::string autoPath = autostartDesktopPath();
  m_SwitchAutostart.set_active(!autoPath.empty() && fs::exists(autoPath));
  m_SwitchRestoreBoot.set_active(Config::getBool("restore_on_boot", true));
  m_SwitchRestoreAnime.set_active(
      Config::getBool("anime_restore_on_boot", true));

  std::string scrollText = Config::get("scroll_text");
  if (!scrollText.empty())
    m_EntryScrollText.set_text(scrollText);
  m_ComboScrollSpeed.set_active(
      std::clamp(Config::getInt("scroll_speed", 1), 0, 2));
  m_ComboTextMode.set_active(
      Config::getBool("anime_text_static", false) ? 1 : 0);
  m_ComboTextSize.set_active(
      Config::getBool("anime_text_large", true) ? 0 : 1);

  reload_favorites_combo();

  std::string savedCurve = Config::get("fan_curve");
  if (!savedCurve.empty()) {
    std::array<int, 8> pts = {30, 35, 40, 50, 60, 70, 80, 100};
    std::stringstream ss(savedCurve);
    std::string tok;
    size_t idx = 0;
    while (std::getline(ss, tok, ',') && idx < 8) {
      try {
        pts[idx] = std::clamp(std::stoi(tok), 0, 100);
      } catch (...) {
      }
      ++idx;
    }
    m_FanCurveCanvas.setValues(pts);
  }
}

// ==========================
// SYSTEM TRAY
// ==========================

void MainWindow::init_tray() {
  std::string iconPath =
      "/usr/local/share/icons/hicolor/128x128/apps/roguex.png";
  if (!fs::exists(iconPath))
    iconPath = resolve_asset("icon.png");

  if (fs::exists(iconPath))
    m_StatusIcon = Gtk::StatusIcon::create_from_file(iconPath);
  else
    m_StatusIcon = Gtk::StatusIcon::create("preferences-system-symbolic");

  m_StatusIcon->set_tooltip_text(std::string("RogueX v") + APP_VERSION +
                                 " - Control Center");
  m_StatusIcon->set_visible(true);
  m_StatusIcon->signal_activate().connect(
      sigc::mem_fun(*this, &MainWindow::on_status_icon_activate));
  m_StatusIcon->signal_popup_menu().connect(
      sigc::mem_fun(*this, &MainWindow::on_status_icon_popup));

  auto *miShow = Gtk::manage(new Gtk::MenuItem("Show / Hide RogueX"));
  miShow->signal_activate().connect(
      sigc::mem_fun(*this, &MainWindow::on_status_icon_activate));

  auto *miSep1 = Gtk::manage(new Gtk::SeparatorMenuItem());
  auto *miSilent = Gtk::manage(new Gtk::MenuItem("Mode: Silent"));
  miSilent->signal_activate().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_silent_clicked));
  auto *miBalanced = Gtk::manage(new Gtk::MenuItem("Mode: Balanced"));
  miBalanced->signal_activate().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_balanced_clicked));
  auto *miTurbo = Gtk::manage(new Gtk::MenuItem("Mode: Turbo"));
  miTurbo->signal_activate().connect(
      sigc::mem_fun(*this, &MainWindow::on_button_turbo_clicked));

  auto *miSepAuto = Gtk::manage(new Gtk::SeparatorMenuItem());
  m_TrayAutostartItem =
      Gtk::manage(new Gtk::CheckMenuItem("Start Minimized on Login"));
  m_TrayAutostartItem->set_active(m_SwitchAutostart.get_active());
  m_TrayAutostartItem->signal_toggled().connect([this]() {
    if (m_LoadingUI)
      return;
    bool active = m_TrayAutostartItem->get_active();
    m_LoadingUI = true;
    m_SwitchAutostart.set_active(active);
    m_LoadingUI = false;
    on_switch_autostart(active);
  });

  auto *miSep2 = Gtk::manage(new Gtk::SeparatorMenuItem());
  auto *miQuitKeep =
      Gtk::manage(new Gtk::MenuItem("Quit RogueX (Keep AniMe Running)"));
  miQuitKeep->signal_activate().connect(
      sigc::bind(sigc::mem_fun(*this, &MainWindow::on_tray_quit), false));
  auto *miQuitStop = Gtk::manage(new Gtk::MenuItem("Stop AniMe & Quit"));
  miQuitStop->signal_activate().connect(
      sigc::bind(sigc::mem_fun(*this, &MainWindow::on_tray_quit), true));

  m_TrayMenu.append(*miShow);
  m_TrayMenu.append(*miSep1);
  m_TrayMenu.append(*miSilent);
  m_TrayMenu.append(*miBalanced);
  m_TrayMenu.append(*miTurbo);
  m_TrayMenu.append(*miSepAuto);
  m_TrayMenu.append(*m_TrayAutostartItem);
  m_TrayMenu.append(*miSep2);
  m_TrayMenu.append(*miQuitKeep);
  m_TrayMenu.append(*miQuitStop);
  m_TrayMenu.show_all();
}

void MainWindow::hide_to_tray() {
  hide();
  sync_timers();
  if (!m_ShownTrayNotice) {
    m_ShownTrayNotice = true;
    SystemCmd::notify(
        "RogueX Minimized to Tray",
        "Running in system tray (AniMe Matrix stays active). Click the tray "
        "icon to restore, or right-click to Quit.");
  }
}

void MainWindow::on_status_icon_activate() {
  if (is_visible() && !m_IsIconified) {
    hide();
    sync_timers();
  } else {
    deiconify();
    present();
    m_TelemetryTick = 0;
    on_telemetry_timer();
    sync_timers();
  }
}

void MainWindow::on_status_icon_popup(guint button, guint32 activate_time) {
  m_TrayMenu.popup(button, activate_time);
}

void MainWindow::on_tray_quit(bool stopAnime) {
  m_StopAnimeOnQuit = stopAnime;
  if (auto app = get_application())
    app->quit();
  else
    hide();
}

bool MainWindow::on_window_state_event(GdkEventWindowState *event) {
  m_IsIconified = (event->new_window_state & GDK_WINDOW_STATE_ICONIFIED) != 0;
  sync_timers();
  if (!m_IsIconified && is_visible()) {
    on_telemetry_timer();
  }
  return Gtk::Window::on_window_state_event(event);
}

bool MainWindow::on_delete_event(GdkEventAny * /*any_event*/) {
  hide_to_tray();
  return true;
}
