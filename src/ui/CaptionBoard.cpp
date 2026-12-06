#include "ui/CaptionBoard.h"

#include <algorithm>

namespace ui {

CaptionBoard::CaptionBoard(int maxLines) :
    m_maxLines(std::max(maxLines, 1)) {
}

void CaptionBoard::clear() {
    m_lines.clear();
}

void CaptionBoard::setMaxLines(int maxLines) {
    m_maxLines = std::max(maxLines, 1);
    dropOldLines();
}

void CaptionBoard::applyCaption(const Caption& caption) {
    Line* line = findLine(caption.id);
    if (line == nullptr) {
        m_lines.push_back(Line{.captionId = caption.id});
        line = &m_lines.back();
    }
    line->display.stable = caption.stable;
    line->display.tentative = caption.tentative;
    line->display.isFinal = caption.isFinal;
    dropOldLines();
}

void CaptionBoard::applyTranslation(
    uint64_t captionId,
    uint64_t requestNumber,
    const std::string& text
) {
    Line* line = findLine(captionId);
    if (line == nullptr) {
        return; // the line already scrolled away
    }
    if (requestNumber >= line->shownTranslationRequest) {
        line->shownTranslationRequest = requestNumber;
        line->display.translation = text;
    }
}

std::vector<DisplayLine> CaptionBoard::displayLines() const {
    std::vector<DisplayLine> result;
    for (const Line& line : m_lines) {
        result.push_back(line.display);
    }
    return result;
}

CaptionBoard::Line* CaptionBoard::findLine(uint64_t captionId) {
    for (Line& line : m_lines) {
        if (line.captionId == captionId) {
            return &line;
        }
    }
    return nullptr;
}

void CaptionBoard::dropOldLines() {
    while (m_lines.size() > m_maxLines) {
        m_lines.pop_front();
    }
}

} // namespace ui
