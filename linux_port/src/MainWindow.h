#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "Config.h"
#include "SystemCmd.h"
#include "TelemetryWidgets.h"
#include <array>
#include <atomic>
#include <gtkmm.h>
#include <memory>
#include <string>
#include <vector>

class MainWindow : public Gtk::Window {
public:
  explicit MainWindow(const std::string &themeOverride = "",
                      const std::string &initialPage = "overview",
                      bool startMinimized = false);
  ~MainWindow() override;

protected:
  // Window, Theme & Tray Lifecycle
  bool on_delete_event(GdkEventAny *any_event) override;
  bool on_window_state_event(GdkEventWindowState *event) override;
  void init_tray();
  void on_status_icon_activate();
  void on_status_icon_popup(guint button, guint32 activate_time);
  void on_tray_quit(bool stopAnime);
  void hide_to_tray();
  void refresh_cached_display_and_gpu();
  void poll_dgpu_temp_async();
  void apply_theme(const std::string &mode); // "auto", "light", "dark"
  void switch_page(const std::string &name);
  void on_combo_theme_changed();

  // Page Builders
  void build_sidebar();
  void build_page_overview();
  void build_page_thermal();
  void build_page_display();
  void build_page_lighting();
  void build_page_system();

  // Helpers
  Gtk::Button *make_icon_button(const std::string &iconName,
                                const std::string &labelText,
                                const std::string &cssClass = "btn-subtle");
  Gtk::Box *make_card(const std::string &title, Gtk::Box *&bodyOut);
  void set_active_mode_button(int mode);
  void set_active_rate_button(int activeHz);
  void set_active_kbd_bri_button(int level);
  void set_temp_color_class(Gtk::Widget &w, int tempC);
  std::string resolve_asset(const std::string &filename) const;

  // Overview Handlers
  void set_performance_mode(int mode, const std::string &label);
  void on_button_silent_clicked();
  void on_button_balanced_clicked();
  void on_button_turbo_clicked();
  bool on_switch_cpu_boost(bool state);
  void on_slider_charge_limit_changed();
  bool on_charge_limit_debounce();
  void on_button_oneshot_charge_clicked();
  bool on_telemetry_timer();

  // Fan & Thermal Handlers
  void on_combo_curve_preset_changed();
  void on_button_apply_curve_clicked();
  void on_button_reset_curve_clicked();

  // Display & GPU Handlers
  void on_refresh_rate_clicked(int hz);
  void on_slider_screen_brightness_changed();
  bool on_screen_brightness_debounce();
  void on_combo_gpu_changed();

  // Lighting & AniMe Studio Handlers
  void init_rgb_ui();
  void on_kbd_bri_clicked(int level);
  void on_apply_aura_clicked();
  void on_swatch_clicked(const std::string &hex);

  void init_anime_ui();
  bool on_switch_anime_display(bool state);
  void on_check_anime_battery_toggled();
  void on_combo_anime_brightness_changed();
  void on_button_apply_text_clicked();
  void on_button_stop_anime_clicked();
  void on_button_toggle_preview_clicked();
  void on_button_save_favorite_clicked();
  void on_combo_favorites_changed();
  void on_button_play_gallery_clicked();
  void on_button_anime_image_clicked();
  void on_button_rog_logo_clicked();
  void on_button_binary_scroll_clicked();
  void update_anime_preview();
  bool on_anime_preview_timer();
  void set_anime_status(const std::string &msg, bool isError = false);
  void reload_favorites_combo();

  // System & Automation Handlers
  void refresh_cache_sizes_async();
  void on_button_clean_trash_clicked();
  void on_button_clean_thumbs_clicked();
  void on_button_apt_clean_clicked();
  void on_button_check_update_clicked();
  void on_button_shortcuts_clicked();
  bool on_switch_auto_gamemode(bool state);
  bool on_switch_auto_optimize(bool state);
  bool on_switch_auto_hz(bool state);
  bool on_switch_autostart(bool state);
  bool on_switch_restore_boot(bool state);
  bool on_switch_restore_anime(bool state);
  bool on_gamemode_timer();
  bool on_optimize_timer();
  void sync_timers();
  void on_button_save_profile_clicked();
  void on_button_load_profile_clicked();

  void load_settings();
  void apply_startup_restore();
  void update_oneshot_button_style();

  static constexpr const char *APP_VERSION = "2.1.3";

  // State
  std::shared_ptr<std::atomic<bool>> m_Alive;
  std::atomic<int> m_CachedDgpuTemp{-1};
  std::atomic<bool> m_DgpuPollInFlight{false};
  int m_TelemetryTick = 0;
  int m_TelemetryIntervalMs = 0;
  std::string m_CachedRefreshRate;
  std::string m_CachedPrimaryDisplay;
  std::string m_CachedGpuMode;

  bool m_LoadingUI = false;
  bool m_IsDark = false;
  bool m_IsPlugged = false;
  bool m_IsIconified = false;
  bool m_ShownTrayNotice = false;
  bool m_StopAnimeOnQuit = false;
  bool m_GameModeActive = false;
  bool m_AnimeSupported = false;
  bool m_AnimeOffByBattery = false;
  bool m_PreviewPaused = false;
  bool m_StartMinimized = false;
  int m_PreviousFanMode = -1;
  int m_PreviewOffset = 0;
  std::string m_ActivePage = "overview";
  std::string m_ThemeOverride;
  Glib::RefPtr<Gtk::CssProvider> m_CssProvider;

  sigc::connection m_TelemetryTimer;
  sigc::connection m_GameModeTimer;
  sigc::connection m_OptimizeTimer;
  sigc::connection m_ChargeDebounceTimer;
  sigc::connection m_ScreenBriDebounceTimer;
  sigc::connection m_PreviewTimer;

  // Root Split Layout
  Gtk::Box m_RootHBox;
  Gtk::Box m_SidebarBox;
  Gtk::Stack m_Stack;

  // Sidebar Widgets
  Gtk::Button *m_NavOverview = nullptr;
  Gtk::Button *m_NavThermal = nullptr;
  Gtk::Button *m_NavDisplay = nullptr;
  Gtk::Button *m_NavLighting = nullptr;
  Gtk::Button *m_NavSystem = nullptr;
  Gtk::Label m_LabelDaemonStatus;
  Gtk::ComboBoxText m_ComboTheme;

  // Page 1: Overview
  Gtk::ScrolledWindow m_ScrollOverview;
  Gtk::Box m_PageOverview;
  Gtk::Label m_KpiCpuVal, m_KpiCpuMeta;
  Gtk::Label m_KpiGpuVal, m_KpiGpuMeta;
  Gtk::Label m_KpiBatVal, m_KpiBatMeta;
  Gtk::Label m_KpiDispVal, m_KpiDispMeta;

  Gtk::Button *m_BtnSilent = nullptr;
  Gtk::Button *m_BtnBalanced = nullptr;
  Gtk::Button *m_BtnTurbo = nullptr;
  Gtk::Switch m_SwitchCpuBoost;
  Gtk::Label m_LabelBoostStatus;

  Gtk::ProgressBar m_BarBatHealth;
  Gtk::Label m_LabelBatDetail;
  Gtk::Label m_LabelChargeLimit;
  Gtk::Scale m_ScaleChargeLimit;
  Gtk::Button *m_BtnOneShot = nullptr;

  // Page 2: Fan & Thermal
  Gtk::ScrolledWindow m_ScrollThermal;
  Gtk::Box m_PageThermal;
  Gtk::Label m_LabelRpmBadge;
  Gtk::ComboBoxText m_ComboCurveProfile;
  Gtk::ComboBoxText m_ComboCurveTarget;
  Gtk::ComboBoxText m_ComboCurvePreset;
  FanCurveCanvas m_FanCurveCanvas;
  ThermalSparkline m_ThermalSparkline;
  Gtk::Label m_LabelCurveStatus;

  // Page 3: Display & GPU
  Gtk::ScrolledWindow m_ScrollDisplay;
  Gtk::Box m_PageDisplay;
  Gtk::Label m_LabelDisplaySubtitle;
  Gtk::Box m_RateBtnBox;
  std::vector<std::pair<int, Gtk::Button *>> m_RateButtons;
  Gtk::Label m_LabelScreenBri;
  Gtk::Scale m_ScaleScreenBri;
  Gtk::ComboBoxText m_ComboGPU;
  Gtk::Label m_LabelGPUStatus;
  Gtk::Label m_LabelDgpuPill;

  // Page 4: Lighting & AniMe Studio
  Gtk::ScrolledWindow m_ScrollLighting;
  Gtk::Box m_PageLighting;
  std::array<Gtk::Button *, 4> m_KbdBriButtons{};
  Gtk::ComboBoxText m_ComboRGBMode;
  Gtk::ColorButton m_ColorRGB;
  Gtk::Button *m_BtnApplyRGB = nullptr;

  Gtk::Switch m_SwitchAnimeDisplay;
  Gtk::CheckButton m_CheckAnimeBattery;
  Gtk::ComboBoxText m_ComboAnimeBrightness;
  AnimePreviewCanvas m_AnimePreview;
  Gtk::Button *m_BtnTogglePreview = nullptr;
  Gtk::Entry m_EntryScrollText;
  Gtk::ComboBoxText m_ComboFavorites;
  Gtk::Button *m_BtnSaveFavorite = nullptr;
  Gtk::ComboBoxText m_ComboTextMode;
  Gtk::ComboBoxText m_ComboScrollSpeed;
  Gtk::ComboBoxText m_ComboTextSize;
  Gtk::Button *m_BtnApplyText = nullptr;
  Gtk::Button *m_BtnStopAnime = nullptr;
  Gtk::ComboBoxText m_ComboGallery;
  std::vector<AnimeGalleryItem> m_GalleryItems;
  Gtk::Button *m_BtnPlayGallery = nullptr;
  Gtk::Button *m_BtnAnimeImage = nullptr;
  Gtk::Button *m_BtnRogLogo = nullptr;
  Gtk::Button *m_BtnBinaryScroll = nullptr;
  Gtk::Label m_LabelAnimeStatus;

  // Page 5: System
  Gtk::ScrolledWindow m_ScrollSystem;
  Gtk::Box m_PageSystem;
  Gtk::Switch m_SwitchAutoOptimize;
  Gtk::Switch m_SwitchAutoHz;
  Gtk::Switch m_SwitchAutoGameMode;
  Gtk::Switch m_SwitchAutostart;
  Gtk::Switch m_SwitchRestoreBoot;
  Gtk::Switch m_SwitchRestoreAnime;
  Gtk::Label m_LabelBackendDiag;
  Gtk::ComboBoxText m_ComboProfiles;
  Gtk::Label m_LabelTrashSize;
  Gtk::Label m_LabelThumbsSize;
  Gtk::Button *m_BtnCleanTrash = nullptr;
  Gtk::Button *m_BtnCleanThumbs = nullptr;
  Gtk::Button *m_BtnAptClean = nullptr;
  Gtk::Button *m_BtnCheckUpdate = nullptr;

  // System Tray
  Glib::RefPtr<Gtk::StatusIcon> m_StatusIcon;
  Gtk::Menu m_TrayMenu;
  Gtk::CheckMenuItem *m_TrayAutostartItem = nullptr;
};

#endif
