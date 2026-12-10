#include "TelemetryWidgets.h"
#include "AnimeTextRenderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

void drawRoundedRect(const Cairo::RefPtr<Cairo::Context> &cr, double x,
                     double y, double w, double h, double r) {
  constexpr double kPi = 3.14159265358979323846;
  cr->begin_new_sub_path();
  cr->arc(x + w - r, y + r, r, -kPi / 2.0, 0.0);
  cr->arc(x + w - r, y + h - r, r, 0.0, kPi / 2.0);
  cr->arc(x + r, y + h - r, r, kPi / 2.0, kPi);
  cr->arc(x + r, y + r, r, kPi, 3.0 * kPi / 2.0);
  cr->close_path();
}

} // namespace

// ==========================
// FanCurveCanvas
// ==========================

FanCurveCanvas::FanCurveCanvas() {
  set_size_request(520, 230);
  add_events(Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK |
             Gdk::POINTER_MOTION_MASK | Gdk::LEAVE_NOTIFY_MASK);
}

void FanCurveCanvas::setValues(const std::array<int, 8> &pcts) {
  m_Values = pcts;
  queue_draw();
}

void FanCurveCanvas::setLiveTemp(int tempC) {
  if (m_LiveTemp != tempC) {
    m_LiveTemp = tempC;
    queue_draw();
  }
}

void FanCurveCanvas::setDarkTheme(bool dark) {
  m_Dark = dark;
  queue_draw();
}

void FanCurveCanvas::setOnChange(
    std::function<void(const std::array<int, 8> &)> cb) {
  m_OnChange = std::move(cb);
}

FanCurveCanvas::PlotRect FanCurveCanvas::getPlotRect() const {
  double w = static_cast<double>(get_allocated_width());
  double h = static_cast<double>(get_allocated_height());
  return {46.0, 18.0, std::max(100.0, w - 66.0), std::max(80.0, h - 48.0)};
}

double FanCurveCanvas::tempToX(int tempC, const PlotRect &r) const {
  double norm = static_cast<double>(tempC - 30) / 70.0;
  return r.x + std::clamp(norm, 0.0, 1.0) * r.w;
}

double FanCurveCanvas::pctToY(int pct, const PlotRect &r) const {
  double norm = static_cast<double>(std::clamp(pct, 0, 100)) / 100.0;
  return r.y + (1.0 - norm) * r.h;
}

int FanCurveCanvas::yToPct(double y, const PlotRect &r) const {
  double norm = 1.0 - (y - r.y) / r.h;
  int raw = static_cast<int>(std::round(std::clamp(norm, 0.0, 1.0) * 100.0));
  // Snap to 5% steps for clean tactile curve control
  return std::clamp(((raw + 2) / 5) * 5, 0, 100);
}

int FanCurveCanvas::hitTestHandle(double mx, double my) const {
  PlotRect r = getPlotRect();
  int best = -1;
  double bestDist = 18.0;
  for (int i = 0; i < 8; ++i) {
    double hx = tempToX(kTemps[static_cast<size_t>(i)], r);
    double hy = pctToY(m_Values[static_cast<size_t>(i)], r);
    double d = std::hypot(mx - hx, my - hy);
    if (d < bestDist) {
      bestDist = d;
      best = i;
    }
  }
  return best;
}

bool FanCurveCanvas::on_button_press_event(GdkEventButton *ev) {
  if (ev->button != 1)
    return false;
  PlotRect r = getPlotRect();
  int hit = hitTestHandle(ev->x, ev->y);
  if (hit < 0) {
    // Allow clicking directly in a temperature column to move that point
    double normX = std::clamp((ev->x - r.x) / r.w, 0.0, 1.0);
    hit = std::clamp(static_cast<int>(std::round(normX * 7.0)), 0, 7);
  }
  m_DragIdx = hit;
  int pct = yToPct(ev->y, r);
  m_Values[static_cast<size_t>(m_DragIdx)] = pct;
  // Keep monotonic non-decreasing visually as the user drags
  for (int i = m_DragIdx + 1; i < 8; ++i) {
    if (m_Values[static_cast<size_t>(i)] < m_Values[static_cast<size_t>(i - 1)])
      m_Values[static_cast<size_t>(i)] = m_Values[static_cast<size_t>(i - 1)];
  }
  for (int i = m_DragIdx - 1; i >= 0; --i) {
    if (m_Values[static_cast<size_t>(i)] > m_Values[static_cast<size_t>(i + 1)])
      m_Values[static_cast<size_t>(i)] = m_Values[static_cast<size_t>(i + 1)];
  }
  if (m_OnChange)
    m_OnChange(m_Values);
  queue_draw();
  return true;
}

bool FanCurveCanvas::on_button_release_event(GdkEventButton * /*ev*/) {
  m_DragIdx = -1;
  queue_draw();
  return true;
}

bool FanCurveCanvas::on_motion_notify_event(GdkEventMotion *ev) {
  if (m_DragIdx >= 0) {
    PlotRect r = getPlotRect();
    int pct = yToPct(ev->y, r);
    m_Values[static_cast<size_t>(m_DragIdx)] = pct;
    for (int i = m_DragIdx + 1; i < 8; ++i) {
      if (m_Values[static_cast<size_t>(i)] <
          m_Values[static_cast<size_t>(i - 1)])
        m_Values[static_cast<size_t>(i)] = m_Values[static_cast<size_t>(i - 1)];
    }
    for (int i = m_DragIdx - 1; i >= 0; --i) {
      if (m_Values[static_cast<size_t>(i)] >
          m_Values[static_cast<size_t>(i + 1)])
        m_Values[static_cast<size_t>(i)] = m_Values[static_cast<size_t>(i + 1)];
    }
    if (m_OnChange)
      m_OnChange(m_Values);
    queue_draw();
    return true;
  }

  int hover = hitTestHandle(ev->x, ev->y);
  if (hover != m_HoverIdx) {
    m_HoverIdx = hover;
    queue_draw();
  }
  return false;
}

bool FanCurveCanvas::on_leave_notify_event(GdkEventCrossing * /*ev*/) {
  if (m_HoverIdx != -1) {
    m_HoverIdx = -1;
    queue_draw();
  }
  return false;
}

bool FanCurveCanvas::on_draw(const Cairo::RefPtr<Cairo::Context> &cr) {
  double allocW = static_cast<double>(get_allocated_width());
  double allocH = static_cast<double>(get_allocated_height());
  PlotRect r = getPlotRect();

  // Plot background
  drawRoundedRect(cr, 0.5, 0.5, allocW - 1.0, allocH - 1.0, 10.0);
  if (m_Dark)
    cr->set_source_rgb(0.086, 0.098, 0.129); // #161921
  else
    cr->set_source_rgb(0.968, 0.973, 0.984); // #F7F8FB
  cr->fill_preserve();
  if (m_Dark)
    cr->set_source_rgb(0.165, 0.188, 0.243);
  else
    cr->set_source_rgb(0.875, 0.890, 0.918);
  cr->set_line_width(1.0);
  cr->stroke();

  // Subtle thermal warning band >= 85C
  double warnX = tempToX(85, r);
  cr->rectangle(warnX, r.y, (r.x + r.w) - warnX, r.h);
  cr->set_source_rgba(0.88, 0.11, 0.28, m_Dark ? 0.10 : 0.06);
  cr->fill();

  // Horizontal & vertical grid lines
  cr->select_font_face("JetBrains Mono", Cairo::FONT_SLANT_NORMAL,
                       Cairo::FONT_WEIGHT_NORMAL);
  cr->set_font_size(10.0);

  for (int pct = 0; pct <= 100; pct += 25) {
    double y = pctToY(pct, r);
    cr->move_to(r.x, y);
    cr->line_to(r.x + r.w, y);
    if (m_Dark)
      cr->set_source_rgba(1.0, 1.0, 1.0, 0.08);
    else
      cr->set_source_rgba(0.07, 0.10, 0.16, 0.08);
    cr->set_line_width(1.0);
    cr->stroke();

    char lbl[8];
    std::snprintf(lbl, sizeof(lbl), "%d%%", pct);
    if (m_Dark)
      cr->set_source_rgb(0.61, 0.64, 0.69);
    else
      cr->set_source_rgb(0.32, 0.36, 0.42);
    cr->move_to(8.0, y + 3.5);
    cr->show_text(lbl);
  }

  for (int i = 0; i < 8; ++i) {
    double x = tempToX(kTemps[static_cast<size_t>(i)], r);
    cr->move_to(x, r.y);
    cr->line_to(x, r.y + r.h);
    if (m_Dark)
      cr->set_source_rgba(1.0, 1.0, 1.0, 0.06);
    else
      cr->set_source_rgba(0.07, 0.10, 0.16, 0.06);
    cr->set_line_width(1.0);
    cr->stroke();

    char lbl[12];
    std::snprintf(lbl, sizeof(lbl), "%d°C", kTemps[static_cast<size_t>(i)]);
    Cairo::TextExtents ext;
    cr->get_text_extents(lbl, ext);
    if (m_Dark)
      cr->set_source_rgb(0.61, 0.64, 0.69);
    else
      cr->set_source_rgb(0.32, 0.36, 0.42);
    cr->move_to(x - ext.width / 2.0, r.y + r.h + 18.0);
    cr->show_text(lbl);
  }

  // Area fill under fan curve
  auto grad = Cairo::LinearGradient::create(0, r.y, 0, r.y + r.h);
  grad->add_color_stop_rgba(0.0, 0.882, 0.114, 0.282, m_Dark ? 0.36 : 0.24);
  grad->add_color_stop_rgba(1.0, 0.882, 0.114, 0.282, 0.02);

  cr->move_to(tempToX(kTemps[0], r), r.y + r.h);
  for (int i = 0; i < 8; ++i) {
    cr->line_to(tempToX(kTemps[static_cast<size_t>(i)], r),
                pctToY(m_Values[static_cast<size_t>(i)], r));
  }
  cr->line_to(tempToX(kTemps[7], r), r.y + r.h);
  cr->close_path();
  cr->set_source(grad);
  cr->fill();

  // Curve stroke
  for (int i = 0; i < 8; ++i) {
    double x = tempToX(kTemps[static_cast<size_t>(i)], r);
    double y = pctToY(m_Values[static_cast<size_t>(i)], r);
    if (i == 0)
      cr->move_to(x, y);
    else
      cr->line_to(x, y);
  }
  cr->set_source_rgb(0.882, 0.114, 0.282); // ROG Crimson #E11D48
  cr->set_line_width(2.5);
  cr->stroke();

  // Live CPU temperature vertical indicator
  if (m_LiveTemp >= 30 && m_LiveTemp <= 100) {
    double lx = tempToX(m_LiveTemp, r);
    cr->save();
    std::vector<double> dash = {4.0, 3.0};
    cr->set_dash(dash, 0.0);
    cr->move_to(lx, r.y);
    cr->line_to(lx, r.y + r.h);
    cr->set_source_rgba(0.063, 0.725, 0.506, 0.85); // Emerald #10B981
    cr->set_line_width(1.5);
    cr->stroke();
    cr->restore();

    char tbuf[16];
    std::snprintf(tbuf, sizeof(tbuf), "CPU %d°C", m_LiveTemp);
    cr->set_font_size(9.5);
    cr->set_source_rgb(0.063, 0.725, 0.506);
    double tx = std::min(lx + 4.0, r.x + r.w - 54.0);
    cr->move_to(tx, r.y + 12.0);
    cr->show_text(tbuf);
  }

  // Draggable handles + value readouts
  cr->set_font_size(9.5);
  for (int i = 0; i < 8; ++i) {
    double hx = tempToX(kTemps[static_cast<size_t>(i)], r);
    double hy = pctToY(m_Values[static_cast<size_t>(i)], r);
    bool active = (i == m_DragIdx || i == m_HoverIdx);

    if (active) {
      cr->begin_new_path();
      cr->arc(hx, hy, 10.0, 0, 2.0 * 3.1415926535);
      cr->set_source_rgba(0.882, 0.114, 0.282, 0.25);
      cr->fill();
    }

    cr->begin_new_path();
    cr->arc(hx, hy, active ? 6.0 : 5.0, 0, 2.0 * 3.1415926535);
    if (m_Dark)
      cr->set_source_rgb(0.95, 0.96, 0.98);
    else
      cr->set_source_rgb(1.0, 1.0, 1.0);
    cr->fill_preserve();
    cr->set_source_rgb(0.882, 0.114, 0.282);
    cr->set_line_width(2.2);
    cr->stroke();

    char vbuf[8];
    std::snprintf(vbuf, sizeof(vbuf), "%d%%", m_Values[static_cast<size_t>(i)]);
    Cairo::TextExtents ext;
    cr->get_text_extents(vbuf, ext);
    double ly = (hy > r.y + 18.0) ? (hy - 10.0) : (hy + 18.0);
    if (m_Dark)
      cr->set_source_rgb(0.92, 0.94, 0.97);
    else
      cr->set_source_rgb(0.11, 0.15, 0.22);
    cr->move_to(hx - ext.width / 2.0, ly);
    cr->show_text(vbuf);
  }
  cr->begin_new_path();
  return true;
}

// ==========================
// ThermalSparkline
// ==========================

ThermalSparkline::ThermalSparkline() { set_size_request(520, 110); }

void ThermalSparkline::pushSample(int cpuC, int gpuC) {
  m_CpuHistory.push_back(cpuC);
  m_GpuHistory.push_back(gpuC);
  if (m_CpuHistory.size() > kMaxSamples)
    m_CpuHistory.pop_front();
  if (m_GpuHistory.size() > kMaxSamples)
    m_GpuHistory.pop_front();
  queue_draw();
}

void ThermalSparkline::setDarkTheme(bool dark) {
  m_Dark = dark;
  queue_draw();
}

bool ThermalSparkline::on_draw(const Cairo::RefPtr<Cairo::Context> &cr) {
  double w = static_cast<double>(get_allocated_width());
  double h = static_cast<double>(get_allocated_height());

  drawRoundedRect(cr, 0.5, 0.5, w - 1.0, h - 1.0, 10.0);
  if (m_Dark)
    cr->set_source_rgb(0.086, 0.098, 0.129);
  else
    cr->set_source_rgb(0.968, 0.973, 0.984);
  cr->fill_preserve();
  if (m_Dark)
    cr->set_source_rgb(0.165, 0.188, 0.243);
  else
    cr->set_source_rgb(0.875, 0.890, 0.918);
  cr->set_line_width(1.0);
  cr->stroke();

  double px = 42.0, py = 24.0, pw = std::max(80.0, w - 56.0),
         ph = std::max(40.0, h - 36.0);

  cr->select_font_face("JetBrains Mono", Cairo::FONT_SLANT_NORMAL,
                       Cairo::FONT_WEIGHT_NORMAL);
  cr->set_font_size(9.5);

  // Reference lines at 40C, 70C, 100C
  for (int t : {40, 70, 100}) {
    double norm = static_cast<double>(t - 30) / 70.0;
    double y = py + (1.0 - norm) * ph;
    cr->move_to(px, y);
    cr->line_to(px + pw, y);
    cr->set_source_rgba(m_Dark ? 1.0 : 0.07, m_Dark ? 1.0 : 0.10,
                        m_Dark ? 1.0 : 0.16, 0.08);
    cr->set_line_width(1.0);
    cr->stroke();

    char lbl[8];
    std::snprintf(lbl, sizeof(lbl), "%d°", t);
    cr->set_source_rgb(m_Dark ? 0.61 : 0.35, m_Dark ? 0.64 : 0.40,
                       m_Dark ? 0.69 : 0.46);
    cr->move_to(8.0, y + 3.5);
    cr->show_text(lbl);
  }

  auto drawSeries = [&](const std::deque<int> &series, double r, double g,
                        double b, bool dashed) {
    if (series.empty())
      return;
    cr->save();
    if (series.size() == 1) {
      if (series[0] > 0) {
        double norm =
            std::clamp(static_cast<double>(series[0] - 30) / 70.0, 0.0, 1.0);
        double y = py + (1.0 - norm) * ph;
        cr->begin_new_path();
        cr->arc(px + 4.0, y, 3.2, 0, 2.0 * 3.1415926535);
        cr->set_source_rgb(r, g, b);
        cr->fill();
      }
      cr->restore();
      return;
    }
    if (dashed) {
      std::vector<double> d = {5.0, 3.0};
      cr->set_dash(d, 0.0);
    }
    bool started = false;
    double lastX = px, lastY = py + ph;
    for (size_t i = 0; i < series.size(); ++i) {
      if (series[i] <= 0)
        continue;
      double x =
          px + (static_cast<double>(i) / static_cast<double>(kMaxSamples - 1)) *
                   pw;
      double norm = std::clamp(static_cast<double>(series[i] - 30) / 70.0, 0.0,
                               1.0);
      double y = py + (1.0 - norm) * ph;
      if (!started) {
        cr->begin_new_path();
        cr->move_to(x, y);
        started = true;
      } else {
        cr->line_to(x, y);
      }
      lastX = x;
      lastY = y;
    }
    if (started) {
      cr->set_source_rgb(r, g, b);
      cr->set_line_width(2.0);
      cr->stroke();
      cr->begin_new_path();
      cr->arc(lastX, lastY, 3.0, 0, 2.0 * 3.1415926535);
      cr->fill();
    }
    cr->restore();
  };

  drawSeries(m_GpuHistory, 0.231, 0.510, 0.965, true);  // GPU Cobalt #3B82F6
  drawSeries(m_CpuHistory, 0.882, 0.114, 0.282, false); // CPU Crimson #E11D48

  // Top Legend
  int curCpu = m_CpuHistory.empty() ? -1 : m_CpuHistory.back();
  int curGpu = m_GpuHistory.empty() ? -1 : m_GpuHistory.back();
  char leg[64];
  std::snprintf(leg, sizeof(leg), "CPU: %s   GPU: %s   (60-sample trend)",
                curCpu > 0 ? (std::to_string(curCpu) + "°C").c_str() : "--",
                curGpu > 0 ? (std::to_string(curGpu) + "°C").c_str() : "--");
  cr->set_source_rgb(m_Dark ? 0.85 : 0.18, m_Dark ? 0.88 : 0.22,
                     m_Dark ? 0.92 : 0.28);
  cr->move_to(px, 15.0);
  cr->show_text(leg);
  return true;
}

// ==========================
// AnimePreviewCanvas
// ==========================

AnimePreviewCanvas::AnimePreviewCanvas() { set_size_request(440, 146); }

void AnimePreviewCanvas::setPreviewParams(const std::string &text,
                                          bool largeFont, bool staticMode,
                                          int offsetPx, bool paused) {
  m_Text = text;
  m_LargeFont = largeFont;
  m_StaticMode = staticMode;
  m_OffsetPx = offsetPx;
  m_Paused = paused;
  queue_draw();
}

void AnimePreviewCanvas::ensureBackdropCache(int w, int h) {
  if (m_BackdropCache && m_CacheW == w && m_CacheH == h)
    return;

  m_CacheW = w;
  m_CacheH = h;
  m_BackdropCache = Cairo::ImageSurface::create(Cairo::FORMAT_ARGB32, w, h);
  auto cr = Cairo::Context::create(m_BackdropCache);

  double dw = static_cast<double>(w);
  double dh = static_cast<double>(h);

  // Machined anodized-aluminum G14 lid bezel (pre-rendered once per resize)
  drawRoundedRect(cr, 0.5, 0.5, dw - 1.0, dh - 1.0, 12.0);
  auto bg = Cairo::LinearGradient::create(0, 0, dw, dh);
  bg->add_color_stop_rgb(0.0, 0.075, 0.082, 0.106);
  bg->add_color_stop_rgb(1.0, 0.047, 0.055, 0.071);
  cr->set_source(bg);
  cr->fill_preserve();
  cr->set_source_rgb(0.20, 0.23, 0.30);
  cr->set_line_width(1.2);
  cr->stroke();

  constexpr int kGridW = AnimeTextRenderer::WIDTH;
  constexpr int kGridH = AnimeTextRenderer::HEIGHT;
  double cell = std::min((dw - 28.0) / kGridW, (dh - 24.0) / kGridH);
  double ox = (dw - cell * kGridW) / 2.0;
  double oy = (dh - cell * kGridH) / 2.0;
  double rDot = cell * 0.26;

  // Batch all ~1,200 unlit GA401 diagonal LEDs into a single Cairo fill
  cr->begin_new_path();
  for (int y = 0; y < kGridH; ++y) {
    for (int x = 0; x < kGridW; ++x) {
      if (!AnimeTextRenderer::isGA401ActiveLed(x, y))
        continue;
      double cx = ox + (x + 0.5) * cell;
      double cy = oy + (y + 0.5) * cell;
      cr->begin_new_sub_path();
      cr->arc(cx, cy, rDot, 0, 2.0 * 3.1415926535);
    }
  }
  cr->set_source_rgba(0.45, 0.48, 0.56, 0.32);
  cr->fill();
}

bool AnimePreviewCanvas::on_draw(const Cairo::RefPtr<Cairo::Context> &cr) {
  int iw = std::max(1, get_allocated_width());
  int ih = std::max(1, get_allocated_height());
  ensureBackdropCache(iw, ih);

  // Fast blit of cached bezel + unlit LED matrix (< 0.1 ms)
  cr->set_source(m_BackdropCache, 0.0, 0.0);
  cr->paint();

  double w = static_cast<double>(iw);
  double h = static_cast<double>(ih);
  constexpr int kGridW = AnimeTextRenderer::WIDTH;
  constexpr int kGridH = AnimeTextRenderer::HEIGHT;
  double cell = std::min((w - 28.0) / kGridW, (h - 24.0) / kGridH);
  double ox = (w - cell * kGridW) / 2.0;
  double oy = (h - cell * kGridH) / 2.0;

  if (!m_Text.empty()) {
    auto rgb = AnimeTextRenderer::renderPreviewRgb(m_Text, m_LargeFont,
                                                   m_StaticMode, 2, m_OffsetPx);
    int bufW = kGridW * 2;
    std::vector<std::pair<double, double>> litPts;
    std::vector<std::pair<double, double>> clipPts;
    litPts.reserve(256);
    clipPts.reserve(64);

    for (int y = 0; y < kGridH; ++y) {
      for (int x = 0; x < kGridW; ++x) {
        size_t idx = static_cast<size_t>(((y * 2) * bufW + (x * 2)) * 3);
        uint8_t rVal = rgb[idx];
        if (rVal <= 60)
          continue;
        bool active = AnimeTextRenderer::isGA401ActiveLed(x, y);
        double cx = ox + (x + 0.5) * cell;
        double cy = oy + (y + 0.5) * cell;
        if (active && rVal > 200)
          litPts.emplace_back(cx, cy);
        else if (!active)
          clipPts.emplace_back(cx, cy);
      }
    }

    if (!litPts.empty()) {
      // Batched glow halos (1 fill)
      cr->begin_new_path();
      for (const auto &pt : litPts) {
        cr->begin_new_sub_path();
        cr->arc(pt.first, pt.second, cell * 0.62, 0, 2.0 * 3.1415926535);
      }
      cr->set_source_rgba(0.95, 0.97, 1.0, 0.24);
      cr->fill();

      // Batched bright white LED cores (1 fill)
      cr->begin_new_path();
      for (const auto &pt : litPts) {
        cr->begin_new_sub_path();
        cr->arc(pt.first, pt.second, cell * 0.36, 0, 2.0 * 3.1415926535);
      }
      cr->set_source_rgb(1.0, 1.0, 1.0);
      cr->fill();
    }

    if (!clipPts.empty()) {
      cr->begin_new_path();
      for (const auto &pt : clipPts) {
        cr->begin_new_sub_path();
        cr->arc(pt.first, pt.second, cell * 0.22, 0, 2.0 * 3.1415926535);
      }
      cr->set_source_rgba(0.88, 0.15, 0.28, 0.45);
      cr->fill();
    }
  }

  // Subtle corner status badge
  cr->select_font_face("JetBrains Mono", Cairo::FONT_SLANT_NORMAL,
                       Cairo::FONT_WEIGHT_NORMAL);
  cr->set_font_size(9.5);
  cr->set_source_rgba(0.70, 0.74, 0.82, 0.75);
  std::string badge = m_StaticMode ? "GA401 74x36 · STATIC"
                                   : (m_Paused ? "GA401 74x36 · PAUSED"
                                               : "GA401 74x36 · PREVIEW");
  cr->move_to(12.0, 16.0);
  cr->show_text(badge);
  return true;
}
