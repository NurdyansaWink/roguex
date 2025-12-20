#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "Config.h"
#include <gtkmm.h>

class MainWindow : public Gtk::Window {
public:
  MainWindow();
  // virtual ~MainWindow();

protected:
  // Signal handlers
  void on_button_silent_clicked();
  void on_button_balanced_clicked();
  void on_button_turbo_clicked();
  void on_slider_charge_limit_changed();

  // UI Widgets
  Gtk::Box m_VBox;

  // Tab Container
  Gtk::Notebook m_Notebook;

  // Logic Pages
  Gtk::Box m_PageDashboard;
  Gtk::Label m_LabelSystemInfo; // Linux distro and kernel version
  Gtk::Box m_PageDisplay;
  Gtk::Box m_PageLighting;
  // KB Brightness
  Gtk::Label m_LabelKbdBright;
  Gtk::Scale m_ScaleKbdBright;
  void on_kbd_brightness_changed();

  // Settings Tab
  Gtk::Box m_PageSettings;
  Gtk::Label m_LabelGPU; // Keep this
  // m_ComboGPU and on_combo_gpu_changed moved to logic section to avoid dupes

  Gtk::Label
      m_LabelLimit; // This seems to be a new label, but its purpose is unclear
                    // from the snippet. Assuming it's related to settings.

  Gtk::Frame m_FrameMode;
  Gtk::Box m_ModeBox;
  Gtk::Button m_ButtonSilent;
  Gtk::Button m_ButtonBalanced;
  Gtk::Button m_ButtonTurbo;
  Gtk::Button m_ButtonShortcuts; // Keybinder
  Gtk::Label m_LabelCurrentMode;

  void on_button_shortcuts_clicked();

  Gtk::Label m_LabelFanCurve;
  Gtk::ComboBoxText m_ComboFanCurve;
  void on_combo_fan_curve_changed();

  Gtk::CheckButton m_CheckAutoGameMode;
  void on_check_auto_gamemode_toggled();
  bool on_gamemode_timer();
  int m_PreviousFanMode = -1;
  bool m_GameModeActive = false;

  Gtk::Frame m_FrameBattery;
  Gtk::Box m_BatteryBox;
  Gtk::Label m_LabelChargeLimit;
  Gtk::Scale m_ScaleChargeLimit;
  // Tools Tab
  Gtk::Box m_PageTools;
  Gtk::Frame m_FrameClean;
  Gtk::Box m_CleanBox;
  Gtk::Button m_ButtonCleanTrash;
  Gtk::Button m_ButtonCleanThumbs;
  Gtk::Button m_ButtonAptClean;
  Gtk::Button m_ButtonUpdate; // New Update Button

  void on_button_clean_trash_clicked();
  void on_button_clean_thumbs_clicked();
  void on_button_apt_clean_clicked();
  void on_button_update_clicked();

  Gtk::Label m_LabelBatteryStats;
  bool on_battery_timer();

  // GPU & Display
  void on_combo_gpu_changed();
  void on_button_60hz_clicked();
  void on_button_auto_hz_clicked();

  Gtk::Frame m_FrameGPU;
  Gtk::Box m_GPUBox;
  Gtk::ComboBoxText m_ComboGPU;
  Gtk::Label m_LabelGPUStatus;

  // Screen Section
  Gtk::Frame m_FrameScreen;
  Gtk::Box m_ScreenBox;
  Gtk::Button m_Button60Hz;
  Gtk::Button m_ButtonAutoHz;

  // RGB Section
  void on_combo_rgb_mode_changed();
  void on_scale_rgb_brightness_changed();

  Gtk::Frame m_FrameRGB;
  Gtk::Box m_RGBBox;
  Gtk::ComboBoxText m_ComboRGBMode;
  Gtk::Label m_LabelRGBBrightness;
  Gtk::Scale m_ScaleRGBBrightness;

  // System Tray
  Glib::RefPtr<Gtk::StatusIcon> m_StatusIcon;
  void on_status_icon_activate();
  bool on_delete_event(GdkEventAny *any_event) override;

  // Auto Game Mode
  Gtk::Frame m_FrameAuto;
  Gtk::Box m_AutoBox;
  Gtk::CheckButton m_CheckAutoOptimize; // New: Safe Auto-Optimize

  bool m_IsPlugged = false; // Track previous state
  sigc::connection m_OptimizeTimer;

  bool on_optimize_timer(); // The delayed action
  void on_check_auto_optimize_toggled();

  // Anime Matrix
  Gtk::Frame m_FrameAnime;
  Gtk::Box m_AnimeBox;
  Gtk::CheckButton m_CheckAnime;
  Gtk::Scale m_ScaleAnime;
  Gtk::Button m_ButtonAnimeImage; // Choose Image
  Gtk::Button m_ButtonRogLogo;    // Preset: ROG Logo
  void on_check_anime_toggled();
  void on_scale_anime_changed();
  void on_button_anime_image_clicked();
  void on_button_rog_logo_clicked();

  // Profiles (Settings Tab)
  Gtk::Frame m_FrameProfiles;
  Gtk::Box m_ProfilesBox;
  Gtk::ComboBoxText m_ComboProfiles;
  Gtk::Button m_ButtonSaveProfile;
  Gtk::Button m_ButtonLoadProfile;
  void on_button_save_profile_clicked();
  void on_button_load_profile_clicked();
  void update_profiles_combo();

  // About Tab
  Gtk::Box m_PageAbout;
  Gtk::Image m_ImageLogo;
  Gtk::Label m_LabelTitle;
  Gtk::Label m_LabelAuthor;
  Gtk::Label m_LabelEmail;
  Gtk::Label m_LabelVersion;
  Gtk::Button m_ButtonCheckUpdate;
  Gtk::LinkButton m_ButtonPaypal;
  Gtk::Image m_ImagePaypal;
  void on_button_check_update_clicked();

  // Branding logos at bottom of tabs
  Gtk::Image m_BrandDashboard;
  Gtk::Image m_BrandDisplay;
  Gtk::Image m_BrandLighting;
  Gtk::Image m_BrandTools;
  Gtk::Image m_BrandSettings;

  // Custom Fan Curve Editor
  Gtk::Frame m_FrameFanCurve;
  Gtk::Box m_FanCurveBox;
  Gtk::Scale
      *m_FanSlider[8]; // 8 temperature points (pointers for dynamic creation)
  Gtk::Label m_FanLabel[8];
  Gtk::Button m_ButtonApplyCurve;
  Gtk::Button m_ButtonResetCurve;
  void on_button_apply_curve_clicked();
  void on_button_reset_curve_clicked();
  int m_FanCurveValues[8] = {30, 35, 40, 50, 60, 70, 80, 100}; // Default fan %

  // Version for auto-update
  static constexpr const char *APP_VERSION = "1.0.0";

  void update_mode_label();

  void init_rgb_ui();
  void init_tray();
  void init_anime_ui();
  void load_css();
  void load_settings();
  void save_settings();
};

#endif
