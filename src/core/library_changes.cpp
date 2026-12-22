#include "library_changes.h"

namespace jsp {

LibraryChanges::LibraryChanges(long long start, std::size_t capacity) : rev_(start), floor_(start), capacity_(capacity) {}

void LibraryChanges::record(Kind kind, const std::vector<Ref>& refs) {
    if (refs.empty()) return;
    ++rev_;
    if (entries_.size() + refs.size() > capacity_) {
        entries_.clear();
        floor_ = rev_;
        return;
    }
    for (const Ref& r : refs) entries_[r] = Entry{ rev_, kind };
}

void LibraryChanges::reset() {
    ++rev_;
    entries_.clear();
    floor_ = rev_;
}

LibraryChanges::Delta LibraryChanges::since(long long since) const {
    Delta d;
    d.rev = rev_;
    if (since < floor_ || since > rev_) {
        d.full = true;
        return d;
    }
    for (const auto& [ref, e] : entries_) {
        if (e.rev <= since) continue;
        (e.kind == Kind::Added ? d.added : e.kind == Kind::Modified ? d.modified : d.removed).push_back(ref);
    }
    return d;
}

}
