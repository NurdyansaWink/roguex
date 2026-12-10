#include "AnimeTextRenderer.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <unordered_map>

namespace {

// Crisp 5x7 ASCII bitmap font (printable ASCII 0x20..0x7E).
// Each glyph has 7 rows; bits 4..0 represent columns 0..4 (MSB on left).
constexpr std::array<std::array<uint8_t, 7>, 95> kFont5x7 = {{
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // ' ' (32)
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}, // '!'
    {0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00}, // '"'
    {0x0A, 0x1F, 0x0A, 0x0A, 0x1F, 0x0A, 0x00}, // '#'
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, // '$'
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, // '%'
    {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}, // '&'
    {0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00}, // '''
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, // '('
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, // ')'
    {0x00, 0x0A, 0x04, 0x1F, 0x04, 0x0A, 0x00}, // '*'
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, // '+'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x08}, // ','
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, // '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}, // '.'
    {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}, // '/'
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, // '0'
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, // '1'
    {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}, // '2'
    {0x1F, 0x01, 0x02, 0x0E, 0x01, 0x11, 0x0E}, // '3'
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, // '4'
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, // '5'
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, // '6'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, // '7'
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, // '8'
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, // '9'
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}, // ':'
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08}, // ';'
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, // '<'
    {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}, // '='
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, // '>'
    {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04}, // '?'
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E}, // '@'
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'A'
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, // 'B'
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, // 'C'
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, // 'D'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, // 'E'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, // 'F'
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, // 'G'
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'H'
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'I'
    {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C}, // 'J'
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, // 'K'
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, // 'L'
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, // 'M'
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, // 'N'
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'O'
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, // 'P'
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, // 'Q'
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, // 'R'
    {0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E}, // 'S'
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // 'T'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'U'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'V'
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}, // 'W'
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, // 'X'
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, // 'Y'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}, // 'Z'
    {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}, // '['
    {0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01}, // '\'
    {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}, // ']'
    {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00}, // '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}, // '_'
    {0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00}, // '`'
    {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}, // 'a'
    {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E}, // 'b'
    {0x00, 0x00, 0x0E, 0x11, 0x10, 0x11, 0x0E}, // 'c'
    {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F}, // 'd'
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}, // 'e'
    {0x06, 0x09, 0x08, 0x1E, 0x08, 0x08, 0x08}, // 'f'
    {0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 'g'
    {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11}, // 'h'
    {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}, // 'i'
    {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}, // 'j'
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, // 'k'
    {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'l'
    {0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x11}, // 'm'
    {0x00, 0x00, 0x1E, 0x11, 0x11, 0x11, 0x11}, // 'n'
    {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // 'o'
    {0x00, 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10}, // 'p'
    {0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x01}, // 'q'
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, // 'r'
    {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}, // 's'
    {0x08, 0x08, 0x1E, 0x08, 0x08, 0x09, 0x06}, // 't'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}, // 'u'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'v'
    {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}, // 'w'
    {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}, // 'x'
    {0x00, 0x11, 0x11, 0x0F, 0x01, 0x11, 0x0E}, // 'y'
    {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}, // 'z'
    {0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02}, // '{'
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // '|'
    {0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08}, // '}'
    {0x00, 0x08, 0x15, 0x02, 0x00, 0x00, 0x00}, // '~'
}};

// Measured active x-span [min, max] per row for ROG Zephyrus G14 GA401 AnimeDiagonal (74x36)
constexpr std::array<std::pair<int, int>, 36> kGA401Spans = {{
    {32, 35}, {31, 36}, {30, 37}, {29, 38}, {28, 39}, {27, 40},
    {26, 41}, {25, 42}, {24, 43}, {23, 44}, {22, 45}, {21, 46},
    {20, 47}, {19, 48}, {18, 49}, {17, 50}, {16, 51}, {15, 52},
    {14, 53}, {13, 54}, {12, 55}, {11, 56}, {10, 57}, {9, 58},
    {8, 59},  {7, 60},  {6, 61},  {5, 61},  {4, 60},  {3, 59},
    {2, 58},  {1, 57},  {0, 56},  {0, 55},  {0, 54},  {1, 53},
}};

inline void writeLe16(std::ofstream &out, uint16_t v) {
  char b[2] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF)};
  out.write(b, 2);
}

class BitWriter {
public:
  void writeBits(uint16_t code, int width) {
    m_Accum |= static_cast<uint32_t>(code) << m_Bits;
    m_Bits += width;
    while (m_Bits >= 8) {
      m_Bytes.push_back(static_cast<uint8_t>(m_Accum & 0xFF));
      m_Accum >>= 8;
      m_Bits -= 8;
    }
  }

  std::vector<uint8_t> finish() {
    if (m_Bits > 0) {
      m_Bytes.push_back(static_cast<uint8_t>(m_Accum & 0xFF));
      m_Accum = 0;
      m_Bits = 0;
    }
    return m_Bytes;
  }

private:
  uint32_t m_Accum = 0;
  int m_Bits = 0;
  std::vector<uint8_t> m_Bytes;
};

} // namespace

bool AnimeTextRenderer::isGA401ActiveLed(int x, int y) {
  if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT)
    return false;
  const auto &span = kGA401Spans[static_cast<size_t>(y)];
  return x >= span.first && x <= span.second;
}

int AnimeTextRenderer::measureTextWidth(const std::string &text,
                                        bool largeFont) {
  if (text.empty())
    return 0;
  int scale = largeFont ? 2 : 1;
  int advance = 6 * scale; // 5 glyph cols + 1 spacing col
  return static_cast<int>(text.size()) * advance - scale;
}

void AnimeTextRenderer::drawTextOnFrame(std::vector<uint8_t> &frame,
                                        const std::string &text, int startX,
                                        int startY, int scale) {
  int cursorX = startX;
  int advance = 6 * scale;

  for (unsigned char ch : text) {
    if (ch < 32 || ch > 126)
      ch = ' ';
    const auto &glyph = kFont5x7[static_cast<size_t>(ch - 32)];

    for (int row = 0; row < 7; ++row) {
      uint8_t bits = glyph[static_cast<size_t>(row)];
      if (bits == 0)
        continue;
      for (int col = 0; col < 5; ++col) {
        if ((bits & (1u << (4 - col))) == 0)
          continue;
        for (int sy = 0; sy < scale; ++sy) {
          int py = startY + row * scale + sy;
          if (py < 0 || py >= HEIGHT)
            continue;
          for (int sx = 0; sx < scale; ++sx) {
            int px = cursorX + col * scale + sx;
            if (px >= 0 && px < WIDTH) {
              frame[static_cast<size_t>(py * WIDTH + px)] = 1;
            }
          }
        }
      }
    }
    cursorX += advance;
  }
}

std::vector<uint8_t>
AnimeTextRenderer::lzwCompress(const std::vector<uint8_t> &indices) {
  // GIF89a requires LZW minimum code size >= 2 even for 2-color tables.
  constexpr uint16_t kClearCode = 4;
  constexpr uint16_t kEoiCode = 5;
  constexpr uint16_t kFirstCode = 6;

  BitWriter bw;
  int codeSize = 3;
  uint16_t nextCode = kFirstCode;
  std::unordered_map<uint32_t, uint16_t> table;
  table.reserve(4096);

  bw.writeBits(kClearCode, codeSize);
  if (indices.empty()) {
    bw.writeBits(kEoiCode, codeSize);
    return bw.finish();
  }

  uint16_t prefix = indices[0];
  for (size_t i = 1; i < indices.size(); ++i) {
    uint8_t k = indices[i];
    uint32_t key = (static_cast<uint32_t>(prefix) << 8) | k;
    auto it = table.find(key);
    if (it != table.end()) {
      prefix = it->second;
    } else {
      bw.writeBits(prefix, codeSize);
      if (nextCode < 4096) {
        table.emplace(key, nextCode);
        ++nextCode;
        if (nextCode > (1u << codeSize) && codeSize < 12) {
          ++codeSize;
        }
      } else {
        bw.writeBits(kClearCode, codeSize);
        table.clear();
        codeSize = 3;
        nextCode = kFirstCode;
      }
      prefix = k;
    }
  }

  bw.writeBits(prefix, codeSize);
  bw.writeBits(kEoiCode, codeSize);
  return bw.finish();
}

bool AnimeTextRenderer::writeGif89a(
    const std::string &outputPath,
    const std::vector<std::vector<uint8_t>> &frames, uint16_t delayCs,
    bool loopForever, std::string &errOut) {
  if (frames.empty()) {
    errOut = "No frames to encode";
    return false;
  }

  std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    errOut = "Failed to open output file: " + outputPath;
    return false;
  }

  // Header
  out.write("GIF89a", 6);

  // Logical Screen Descriptor: 74x36, 2-color Global Color Table
  writeLe16(out, WIDTH);
  writeLe16(out, HEIGHT);
  const char lsdPacked[3] = {static_cast<char>(0x80), 0x00, 0x00};
  out.write(lsdPacked, 3);

  // Global Color Table: index 0 = black (LED off), index 1 = white (LED on)
  const unsigned char gct[6] = {0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF};
  out.write(reinterpret_cast<const char *>(gct), 6);

  // NETSCAPE2.0 infinite loop extension
  if (loopForever && frames.size() > 1) {
    const unsigned char netscape[19] = {
        0x21, 0xFF, 0x0B, 'N',  'E',  'T',  'S',  'C',  'A', 'P',
        'E',  '2',  '.',  '0',  0x03, 0x01, 0x00, 0x00, 0x00};
    out.write(reinterpret_cast<const char *>(netscape), sizeof(netscape));
  }

  for (const auto &frame : frames) {
    // Graphic Control Extension (disposal=1 overwrite, no transparency)
    const unsigned char gceHdr[4] = {0x21, 0xF9, 0x04, 0x04};
    out.write(reinterpret_cast<const char *>(gceHdr), 4);
    writeLe16(out, delayCs);
    const unsigned char gceTail[2] = {0x00, 0x00};
    out.write(reinterpret_cast<const char *>(gceTail), 2);

    // Image Descriptor (full 74x36 frame)
    out.put(0x2C);
    writeLe16(out, 0);
    writeLe16(out, 0);
    writeLe16(out, WIDTH);
    writeLe16(out, HEIGHT);
    out.put(0x00);

    // Image Data: LZW min code size = 2
    out.put(0x02);
    std::vector<uint8_t> compressed = lzwCompress(frame);
    size_t offset = 0;
    while (offset < compressed.size()) {
      size_t chunk = std::min<size_t>(255, compressed.size() - offset);
      out.put(static_cast<char>(chunk));
      out.write(reinterpret_cast<const char *>(compressed.data() + offset),
                static_cast<std::streamsize>(chunk));
      offset += chunk;
    }
    out.put(0x00); // Block terminator
  }

  out.put(0x3B); // GIF trailer
  out.flush();
  if (!out.good()) {
    errOut = "I/O error writing GIF file";
    return false;
  }
  return true;
}

std::vector<std::vector<uint8_t>>
AnimeTextRenderer::renderScrollingFrames(const std::string &text,
                                         bool largeFont, int stepPx) {
  std::vector<std::vector<uint8_t>> frames;
  if (text.empty())
    return frames;

  int scale = largeFont ? 2 : 1;
  int startY = largeFont ? 20 : 24;
  int textWidth = measureTextWidth(text, largeFont);
  stepPx = std::max(1, stepPx);
  int endX = -textWidth - 4;

  for (int x = GA401_RIGHT_EDGE; x >= endX; x -= stepPx) {
    std::vector<uint8_t> frame(static_cast<size_t>(WIDTH * HEIGHT), 0);
    drawTextOnFrame(frame, text, x, startY, scale);
    for (uint8_t &px : frame) {
      if (px != 0)
        px = 255;
    }
    frames.push_back(std::move(frame));
  }
  return frames;
}

std::vector<uint8_t>
AnimeTextRenderer::renderStaticFrame(const std::string &text, bool largeFont) {
  std::vector<uint8_t> frame(static_cast<size_t>(WIDTH * HEIGHT), 0);
  if (text.empty())
    return frame;

  bool useLarge = largeFont && (measureTextWidth(text, true) <= 52);
  int scale = useLarge ? 2 : 1;
  int startY = useLarge ? 20 : 24;
  int textWidth = measureTextWidth(text, useLarge);
  int startX = 31 - textWidth / 2;

  drawTextOnFrame(frame, text, startX, startY, scale);
  for (uint8_t &px : frame) {
    if (px != 0)
      px = 255;
  }
  return frame;
}

bool AnimeTextRenderer::generateScrollingGif(const std::string &text,
                                             const std::string &outputPath,
                                             int delayCs, bool largeFont,
                                             int stepPx, std::string &errOut) {
  if (text.empty()) {
    errOut = "Text cannot be empty";
    return false;
  }

  int scale = largeFont ? 2 : 1;
  // Position in the widest GA401 diagonal band:
  // Large (14px): y=20..33 (x span up to 57px), Compact (7px): y=24..30 (51px unclipped)
  int startY = largeFont ? 20 : 24;
  int textWidth = measureTextWidth(text, largeFont);
  stepPx = std::max(1, stepPx);
  uint16_t clampedDelay = static_cast<uint16_t>(std::clamp(delayCs, 2, 100));

  std::vector<std::vector<uint8_t>> frames;
  // Start just off the right active edge of GA401 so text enters immediately,
  // scroll fully past x=0, then leave a brief dark gap before repeating.
  int endX = -textWidth - 4;
  for (int x = GA401_RIGHT_EDGE; x >= endX; x -= stepPx) {
    std::vector<uint8_t> frame(static_cast<size_t>(WIDTH * HEIGHT), 0);
    drawTextOnFrame(frame, text, x, startY, scale);
    frames.push_back(std::move(frame));
  }

  return writeGif89a(outputPath, frames, clampedDelay, true, errOut);
}

bool AnimeTextRenderer::generateStaticGif(const std::string &text,
                                          const std::string &outputPath,
                                          bool largeFont, std::string &errOut) {
  if (text.empty()) {
    errOut = "Text cannot be empty";
    return false;
  }

  // Auto-step down to compact if large font exceeds the visible diagonal span
  bool useLarge = largeFont && (measureTextWidth(text, true) <= 52);
  int scale = useLarge ? 2 : 1;
  int startY = useLarge ? 20 : 24;
  int textWidth = measureTextWidth(text, useLarge);
  // Active GA401 diagonal band centers around x=31
  int startX = 31 - textWidth / 2;

  std::vector<uint8_t> frame(static_cast<size_t>(WIDTH * HEIGHT), 0);
  drawTextOnFrame(frame, text, startX, startY, scale);

  std::vector<std::vector<uint8_t>> frames;
  frames.push_back(std::move(frame));
  return writeGif89a(outputPath, frames, 100, false, errOut);
}

std::vector<uint8_t> AnimeTextRenderer::renderPreviewRgb(
    const std::string &text, bool largeFont, bool staticMode, int scale,
    int offsetPx) {
  scale = std::clamp(scale, 2, 8);
  int outW = WIDTH * scale;
  int outH = HEIGHT * scale;
  std::vector<uint8_t> rgb(static_cast<size_t>(outW * outH * 3), 0);

  std::vector<uint8_t> frame(static_cast<size_t>(WIDTH * HEIGHT), 0);
  if (!text.empty()) {
    bool useLarge = largeFont;
    if (staticMode && useLarge && measureTextWidth(text, true) > 52)
      useLarge = false;
    int fontScale = useLarge ? 2 : 1;
    int startY = useLarge ? 20 : 24;
    int textWidth = measureTextWidth(text, useLarge);
    int startX = staticMode ? (31 - textWidth / 2) : (10 - offsetPx);
    drawTextOnFrame(frame, text, startX, startY, fontScale);
  }

  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      bool active = isGA401ActiveLed(x, y);
      bool lit = frame[static_cast<size_t>(y * WIDTH + x)] != 0;

      uint8_t bgR = active ? 22 : 10;
      uint8_t bgG = active ? 22 : 10;
      uint8_t bgB = active ? 26 : 12;

      uint8_t dotR = bgR, dotG = bgG, dotB = bgB;
      if (active && lit) {
        dotR = 255;
        dotG = 255;
        dotB = 255;
      } else if (active) {
        dotR = 52;
        dotG = 52;
        dotB = 60;
      } else if (lit) {
        // Dim red indicator showing pixels clipped outside GA401 triangle
        dotR = 90;
        dotG = 24;
        dotB = 24;
      }

      for (int sy = 0; sy < scale; ++sy) {
        for (int sx = 0; sx < scale; ++sx) {
          bool isDot =
              (scale <= 3) || (sx > 0 && sy > 0 && sx < scale && sy < scale);
          int px = x * scale + sx;
          int py = y * scale + sy;
          size_t idx = static_cast<size_t>((py * outW + px) * 3);
          rgb[idx] = isDot ? dotR : bgR;
          rgb[idx + 1] = isDot ? dotG : bgG;
          rgb[idx + 2] = isDot ? dotB : bgB;
        }
      }
    }
  }
  return rgb;
}
