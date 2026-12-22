#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace jsp {

class LibraryChanges {
public:
    enum class Kind { Added, Modified, Removed };
    using Ref = std::pair<std::string, unsigned>;

    struct Delta {
        bool full = false;
        long long rev = 0;
        std::vector<Ref> added, modified, removed;
    };

    explicit LibraryChanges(long long start, std::size_t capacity = 100000);

    long long rev() const { return rev_; }
    void record(Kind kind, const std::vector<Ref>& refs);
    void reset();
    Delta since(long long since) const;

private:
    struct Entry {
        long long rev;
        Kind kind;
    };
    long long rev_, floor_;
    std::size_t capacity_;
    std::map<Ref, Entry> entries_;
};

}
