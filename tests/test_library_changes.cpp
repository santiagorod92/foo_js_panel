#include "test.h"
#include "core/library_changes.h"

using namespace jsp;
using Kind = LibraryChanges::Kind;

TEST("library changes: a revision gets only what changed after it, each track once in its latest state") {
    LibraryChanges c(1000);
    CHECK_EQ(c.rev(), 1000LL);
    c.record(Kind::Added, { { "a", 0 }, { "b", 0 } });
    const long long mid = c.rev();
    c.record(Kind::Modified, { { "b", 0 } });
    c.record(Kind::Removed, { { "c", 2 } });
    c.record(Kind::Modified, {});
    CHECK_EQ(c.rev(), 1003LL);

    const auto all = c.since(1000);
    CHECK(!all.full);
    CHECK_EQ(all.rev, 1003LL);
    CHECK_EQ(all.added.size(), (size_t)1);
    CHECK_EQ(all.modified.size(), (size_t)1);
    CHECK_EQ(all.removed.size(), (size_t)1);
    CHECK_EQ(all.removed[0].second, 2u);

    const auto late = c.since(mid);
    CHECK(late.added.empty());
    CHECK_EQ(late.modified.size(), (size_t)1);
    if (!late.modified.empty()) CHECK_EQ(late.modified[0].first, std::string("b"));
    CHECK_EQ(late.removed.size(), (size_t)1);

    const auto none = c.since(c.rev());
    CHECK(!none.full && none.added.empty() && none.modified.empty() && none.removed.empty());
}

TEST("library changes: a removed then re-added track comes back as added, a removed one stays removed") {
    LibraryChanges c(0);
    c.record(Kind::Removed, { { "a", 0 } });
    c.record(Kind::Added, { { "a", 0 } });
    c.record(Kind::Added, { { "b", 0 } });
    c.record(Kind::Removed, { { "b", 0 } });
    const auto d = c.since(0);
    CHECK_EQ(d.added.size(), (size_t)1);
    CHECK_EQ(d.added[0].first, std::string("a"));
    CHECK_EQ(d.removed.size(), (size_t)1);
    CHECK_EQ(d.removed[0].first, std::string("b"));
}

TEST("library changes: an unknown, future or forgotten revision asks for a full read") {
    LibraryChanges c(500, 3);
    CHECK(c.since(499).full);
    CHECK(c.since(501).full);
    CHECK(!c.since(500).full);
    c.record(Kind::Added, { { "a", 0 }, { "b", 0 } });
    CHECK(!c.since(500).full);
    c.record(Kind::Added, { { "c", 0 }, { "d", 0 } });
    CHECK(c.since(500).full);
    CHECK(c.since(501).full);
    CHECK(!c.since(c.rev()).full);
    c.reset();
    CHECK(c.since(c.rev() - 1).full);
    CHECK(!c.since(c.rev()).full);
}
