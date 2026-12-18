#pragma once
#include <algorithm>
#include <deque>
#include <string>
#include <vector>
#include <sstream>

// Poll at most four times per second. Leave a little idle time after slow OCR.
inline double restSeconds(double elapsed) {
    return std::max(0.04, 0.25 - elapsed);
}
inline bool matchesWindow(unsigned id, int pid, bool sameSize, unsigned wanted, int owner) {
    return owner > 0 && id == wanted && pid == owner && sameSize;
}

// Input is normalized by Vision adapter. Times are monotonic seconds.
class Gate {
    using Words = std::vector<std::string>;
    Words candidate, last;
    std::deque<Words> history;
    double firstSeen = 0;
    double readySince = -1;
public:
    double stableWait = 0, voiceWait = 0;
private:
    static bool endsSentence(const std::string& word) {
        return word.find_last_of(".!?") == word.size()-1;
    }
public:
    std::string poll(const std::string& input, double now, bool busy = false) {
        Words words;
        std::istringstream stream(input);
        for (std::string word; stream >> word;) words.push_back(word);
        // A whole answer needs two identical observations. During growth only
        // a complete sentence common to both observations may be spoken.
        double previous = firstSeen;
        if (words != candidate) {
            firstSeen = now;
            bool growing = !candidate.empty() && words.size() > candidate.size() &&
                std::equal(candidate.begin(), candidate.end(), words.begin());
            size_t count = growing ? candidate.size() : 0;
            while (count && !endsSentence(candidate[count-1])) --count;
            candidate = words;
            words.resize(count);
        }
        if (words.empty()) { readySince = -1; return {}; }
        if (std::find(history.begin(), history.end(), words) != history.end()) {
            readySince = -1;
            return {};
        }

        // Ignore shrinkage. For a scrolling view match the longest suffix.
        if (words.size() <= last.size() &&
            std::search(last.begin(), last.end(), words.begin(), words.end()) != last.end()) {
            readySince = -1;
            return {};
        }
        if (busy) {
            if (readySince < 0) readySince = now;
            return {};
        }
        voiceWait = readySince < 0 ? 0 : now - std::max(previous, readySince);
        stableWait = now - previous - voiceWait;
        readySince = -1;
        auto overlap = std::min(last.size(), words.size());
        while (overlap && !std::equal(last.end()-overlap,last.end(),words.begin())) --overlap;
        if (overlap == 1 && last.size() > 1) overlap = 0;
        last = words;
        history.push_back(words);
        if (history.size() > 8) history.pop_front();
        std::string result;
        for (auto i = overlap; i < words.size(); ++i) {
            if (!result.empty()) result += " ";
            result += words[i];
        }
        return result;
    }
};
