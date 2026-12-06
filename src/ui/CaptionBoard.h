#pragma once

// The list of caption lines currently on screen, plus the bookkeeping the UI doesn't need.
// Kept separate from the UI code so it is easy to test.

#include "Stabilizer.h"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace ui {

// One line as the UI should draw it.
struct DisplayLine {
    std::string stable;
    std::string tentative;
    std::string translation;
    bool isFinal = false;

    bool operator==(const DisplayLine& other) const = default;
};

class CaptionBoard {
  public:
    explicit CaptionBoard(int maxLines);

    void clear();
    void setMaxLines(int maxLines);

    // Adds a new caption line or updates an existing one.
    void applyCaption(const Caption& caption);

    // Shows accumulated text from the same or a newer translation request for this line.
    void applyTranslation(uint64_t captionId, uint64_t requestNumber, const std::string& text);

    // The lines to draw, oldest first.
    std::vector<DisplayLine> displayLines() const;

  private:
    struct Line {
        uint64_t captionId = 0;
        uint64_t shownTranslationRequest = 0;
        DisplayLine display;
    };

    Line* findLine(uint64_t captionId);
    void dropOldLines();

    std::deque<Line> m_lines;
    size_t m_maxLines;
};

} // namespace ui
