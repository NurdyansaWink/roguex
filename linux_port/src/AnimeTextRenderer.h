#ifndef ANIME_TEXT_RENDERER_H
#define ANIME_TEXT_RENDERER_H

#include <cstdint>
#include <string>
#include <vector>

class AnimeTextRenderer {
public:
  // Native AnimeDiagonal dimensions in rog-anime (GA401 / GA402 / GU604)
  static constexpr int WIDTH = 74;
  static constexpr int HEIGHT = 36;
  static constexpr int GA401_RIGHT_EDGE = 62;

  static bool isGA401ActiveLed(int x, int y);

  // Generates raw 74x36 grayscale frames (0 or 255) in RAM for native USB streaming
  static std::vector<std::vector<uint8_t>>
  renderScrollingFrames(const std::string &text, bool largeFont, int stepPx);
  static std::vector<uint8_t> renderStaticFrame(const std::string &text,
                                                bool largeFont);

  // Generates a multi-frame scrolling 74x36 GIF89a ready for `asusctl anime pixel-gif -l 0`
  static bool generateScrollingGif(const std::string &text,
                                   const std::string &outputPath, int delayCs,
                                   bool largeFont, int stepPx,
                                   std::string &errOut);

  // Generates a centered single-frame 74x36 GIF89a for static display
  static bool generateStaticGif(const std::string &text,
                                const std::string &outputPath, bool largeFont,
                                std::string &errOut);

  // Renders an RGB24 preview buffer (size = WIDTH*scale * HEIGHT*scale * 3)
  // showing how text appears on the GA401 triangular diagonal LED panel.
  static std::vector<uint8_t> renderPreviewRgb(const std::string &text,
                                               bool largeFont, bool staticMode,
                                               int scale, int offsetPx = 0);

  static int measureTextWidth(const std::string &text, bool largeFont);

private:
  static void drawTextOnFrame(std::vector<uint8_t> &frame,
                              const std::string &text, int startX, int startY,
                              int scale);
  static bool writeGif89a(const std::string &outputPath,
                          const std::vector<std::vector<uint8_t>> &frames,
                          uint16_t delayCs, bool loopForever,
                          std::string &errOut);
  static std::vector<uint8_t> lzwCompress(const std::vector<uint8_t> &indices);
};

#endif
