#include "test.h"
#include "core/image_cache.h"

#include <string>

using jsp::ImageCache;

TEST("image cache stores and returns values") {
    ImageCache<std::string> cache(1024, 8);
    std::string out;
    CHECK(!cache.get("a", out));
    cache.put("a", "alpha", 10);
    CHECK(cache.get("a", out));
    CHECK_EQ(out, std::string("alpha"));
    CHECK_EQ(cache.count(), (std::size_t)1);
    CHECK_EQ(cache.bytes(), (std::size_t)10);
}

TEST("image cache evicts the least recently used by count") {
    ImageCache<std::string> cache(1 << 20, 2);
    cache.put("a", "A", 1);
    cache.put("b", "B", 1);
    cache.put("c", "C", 1);
    std::string out;
    CHECK(!cache.get("a", out));
    CHECK(cache.get("b", out));
    CHECK(cache.get("c", out));
    CHECK_EQ(cache.count(), (std::size_t)2);
}

TEST("image cache evicts by byte budget") {
    ImageCache<std::string> cache(100, 1000);
    cache.put("a", "A", 60);
    cache.put("b", "B", 60);
    std::string out;
    CHECK(!cache.get("a", out));
    CHECK(cache.get("b", out));
    CHECK_EQ(cache.bytes(), (std::size_t)60);
}

TEST("image cache get refreshes recency") {
    ImageCache<std::string> cache(1 << 20, 2);
    cache.put("a", "A", 1);
    cache.put("b", "B", 1);
    std::string out;
    CHECK(cache.get("a", out));
    cache.put("c", "C", 1);
    CHECK(cache.get("a", out));
    CHECK(!cache.get("b", out));
    CHECK(cache.get("c", out));
}

TEST("image cache updates an existing key in place") {
    ImageCache<std::string> cache(1 << 20, 8);
    cache.put("a", "A", 10);
    cache.put("a", "AA", 20);
    std::string out;
    CHECK(cache.get("a", out));
    CHECK_EQ(out, std::string("AA"));
    CHECK_EQ(cache.count(), (std::size_t)1);
    CHECK_EQ(cache.bytes(), (std::size_t)20);
}

TEST("image cache clears") {
    ImageCache<std::string> cache(1 << 20, 8);
    cache.put("a", "A", 5);
    cache.put("b", "B", 5);
    cache.clear();
    std::string out;
    CHECK(!cache.get("a", out));
    CHECK_EQ(cache.count(), (std::size_t)0);
    CHECK_EQ(cache.bytes(), (std::size_t)0);
}
