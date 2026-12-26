#include "util/shared_cache.h"

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

int main() {
	omw::SharedCache<int> cache(10);
	auto large = std::make_shared<int>(1);
	cache.insert("large", large, 20, false);
	CHECK(cache.find("large") == large);
	CHECK(cache.retained_count() == 0 && cache.retained_bytes() == 0);
	large.reset();
	CHECK(!cache.find("large"));

	auto a = std::make_shared<int>(2);
	auto b = std::make_shared<int>(3);
	cache.insert("a", a, 6);
	cache.insert("b", b, 6);
	CHECK(cache.retained_bytes() == 6);
	CHECK(cache.find("a") == a);
	CHECK(cache.retained_bytes() == 6 && cache.retained_count() == 1);
	b.reset();
	CHECK(!cache.find("b"));
	a.reset();
	CHECK(cache.find("a"));
	cache.insert("a", std::make_shared<int>(4), 20, false);
	CHECK(!cache.find("a") && cache.retained_count() == 0);
}
