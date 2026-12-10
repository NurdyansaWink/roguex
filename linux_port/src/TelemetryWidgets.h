#ifndef TELEMETRY_WIDGETS_H
#define TELEMETRY_WIDGETS_H

#include <array>
#include <deque>
#include <functional>
#include <gtkmm/drawingarea.h>
#include <string>

// Interactive 8-point Cairo fan curve editor with live temperature indicator
class FanCurveCanvas : public Gtk::DrawingArea {
public:
  FanCurveCanvas();

  void setValues(const std::array<int, 8> &pcts);
  const std::array<int, 8> &getValues() const { return m_Values; }
  void setLiveTemp(int tempC);
  void setDarkTheme(bool dark);
  void setOnChange(std::function<void(const std::array<int, 8> &)> cb);

protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context> &cr) override;
  bool on_button_press_event(GdkEventButton *ev) override;
  bool on_button_release_event(GdkEventButton *ev) override;
  bool on_motion_notify_event(GdkEventMotion *ev) override;
  bool on_leave_notify_event(GdkEventCrossing *ev) override;

private:
  struct PlotRect {
    double x, y, w, h;
  };
  PlotRect getPlotRect() const;
  double tempToX(int tempC, const PlotRect &r) const;
  double pctToY(int pct, const PlotRect &r) const;
  int yToPct(double y, const PlotRect &r) const;
  int hitTestHandle(double mx, double my) const;

  static constexpr std::array<int, 8> kTemps = {30, 40, 50, 60, 70, 80, 90, 100};
  std::array<int, 8> m_Values = {30, 35, 40, 50, 60, 70, 80, 100};
  int m_LiveTemp = -1;
  int m_DragIdx = -1;
  int m_HoverIdx = -1;
  bool m_Dark = false;
  std::function<void(const std::array<int, 8> &)> m_OnChange;
};

// Real-time dual-series thermal sparkline (CPU + GPU over 60 samples)
class ThermalSparkline : public Gtk::DrawingArea {
public:
  ThermalSparkline();

  void pushSample(int cpuC, int gpuC);
  void setDarkTheme(bool dark);

protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context> &cr) override;

private:
  static constexpr size_t kMaxSamples = 60;
  std::deque<int> m_CpuHistory;
  std::deque<int> m_GpuHistory;
  bool m_Dark = false;
};

// Machined anodized-chassis preview of GA401 74x36 diagonal AniMe Matrix LEDs
class AnimePreviewCanvas : public Gtk::DrawingArea {
public:
  AnimePreviewCanvas();

  void setPreviewParams(const std::string &text, bool largeFont,
                        bool staticMode, int offsetPx, bool paused);

protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context> &cr) override;

private:
  void ensureBackdropCache(int w, int h);

  std::string m_Text;
  bool m_LargeFont = true;
  bool m_StaticMode = false;
  int m_OffsetPx = 0;
  bool m_Paused = false;
  int m_CacheW = 0;
  int m_CacheH = 0;
  Cairo::RefPtr<Cairo::ImageSurface> m_BackdropCache;
};

#endif
