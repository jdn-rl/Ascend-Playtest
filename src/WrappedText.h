#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace training {

// ImGui's text box can't wrap, so typing past the edge scrolls the start of the sentence out of view. This keeps
// a second copy of the text with line breaks put in for show. `text` never contains them.
class WrappedText {
public:
    std::string text;   // What was typed, and all that is ever saved.
    std::string shown;  // The same with soft line breaks.
    int cursor = 0;     // In `shown`.

    // `lineEnd(from, to)` returns how far a line starting at `from` fits. It may return `from` if nothing does.
    template <class LineEnd> void wrap(LineEnd&& lineEnd, int textCursor = -1)
    {
        shown.clear();
        breaks_.clear();
        const int wanted = textCursor < 0 ? static_cast<int>(text.size()) : textCursor;
        cursor = -1;
        const char* const begin = text.data();
        const char* const end = begin + text.size();
        for (const char* at = begin; at != end;) {
            const char* const hard = std::find(at, end, '\n');
            const char* stop = at == hard ? at : lineEnd(at, hard);
            if (stop == at && at != hard) stop = after(at, hard);
            while (stop != hard && *stop == ' ') ++stop; // Spaces hang off the end of a line.
            copy(begin, at, stop, wanted);
            if (stop != hard) { breaks_.push_back(static_cast<int>(shown.size())); shown += '\n'; }
            else if (hard != end) { copy(begin, hard, hard + 1, wanted); ++stop; }
            at = stop;
        }
        if (cursor < 0) cursor = static_cast<int>(shown.size());
        previousCursor_ = cursor;
    }

    // The box holds `now` after an edit. Updates `text` and returns the cursor's place in it.
    int edited(std::string_view now, int nowCursor)
    {
        const int before = static_cast<int>(shown.size()), size = static_cast<int>(now.size());
        nowCursor = std::clamp(nowCursor, 0, size);
        int head = 0;
        while (head < std::min({before, size, nowCursor}) && shown[head] == now[head]) ++head;
        int tail = 0;
        while (tail < std::min(before, size) - head && shown[before - 1 - tail] == now[size - 1 - tail]) ++tail;
        const int removedTo = before - tail;
        // Deleting only a break we put in means the player wanted the letter next to it gone.
        const bool brokeSoft = size == before - 1 && std::ranges::find(breaks_, head) != breaks_.end();
        const bool backwards = previousCursor_ > head;
        std::vector<int> kept;
        for (const int at : breaks_)
            if (at < head) kept.push_back(at);
            else if (at >= removedTo) kept.push_back(at + size - before);
        text.clear();
        int place = 0;
        for (int i = 0; i < size; ++i) {
            if (i == nowCursor) place = static_cast<int>(text.size());
            if (std::ranges::find(kept, i) == kept.end()) text += now[i];
        }
        if (nowCursor == size) place = static_cast<int>(text.size());
        if (brokeSoft && backwards && place > 0) {
            int from = place - 1;
            while (from > 0 && continues(text[from])) --from;
            text.erase(from, place - from);
            place = from;
        } else if (brokeSoft && !backwards && place < static_cast<int>(text.size())) {
            int to = place + 1;
            while (to < static_cast<int>(text.size()) && continues(text[to])) ++to;
            text.erase(place, to - place);
        }
        return place;
    }

    void moved(int nowCursor) { previousCursor_ = nowCursor; }

private:
    static bool continues(char c) { return (static_cast<unsigned char>(c) & 0xc0) == 0x80; }
    static const char* after(const char* at, const char* end)
    {
        ++at;
        while (at != end && continues(*at)) ++at;
        return at;
    }
    void copy(const char* begin, const char* from, const char* to, int wanted)
    {
        const int first = static_cast<int>(from - begin), last = static_cast<int>(to - begin);
        if (cursor < 0 && wanted >= first && wanted < last) cursor = static_cast<int>(shown.size()) + wanted - first;
        shown.append(from, to);
    }

    std::vector<int> breaks_; // Where `shown` has a break that `text` doesn't.
    int previousCursor_ = 0;
};

} // namespace training
