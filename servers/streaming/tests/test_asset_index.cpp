// TC-U02: previous valid IDR, invalid assets rejected.
#include <cstdio>
#include <fstream>
#include "asset_index.hpp"
#include "sha256.hpp"
#include "config.hpp"
static int fails = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("FAIL %d: %s\n", __LINE__, #__VA_ARGS__); ++fails; } } while (0)
using namespace m14;
constexpr int64_t S = 1000000;
int main() {
  auto a = AssetIndex::fromEntries({{0, 10}, {1 * S, 20}, {2 * S, 30}, {3 * S, 40}}, 4 * S);
  CHECK(a.has_value());
  CHECK(a->lookup(0)->timeUs == 0);
  CHECK(a->lookup(2900000)->timeUs == 2 * S);   // 2.9 s -> 2 s
  CHECK(a->lookup(3 * S)->timeUs == 3 * S);
  CHECK(a->lookup(3999999)->timeUs == 3 * S);
  CHECK(!a->lookup(4 * S) && !a->lookup(-1));
  std::string why;
  CHECK(!AssetIndex::fromEntries({}, S, &why) && why == "empty index");
  CHECK(!AssetIndex::fromEntries({{0, 1}, {2 * S, 1}, {1 * S, 1}}, 4 * S, &why) && why == "unsorted entries");
  CHECK(!AssetIndex::fromEntries({{5, 1}, {S, 1}}, 4 * S, &why));  // does not start at 0
  CHECK(!AssetIndex::fromEntries({{0, 1}, {9 * S, 1}}, 4 * S, &why));
  // hash binding: write asset + index, then corrupt asset
  const char* asset = "u02_asset.bin"; const char* idx = "u02_idx.json";
  { std::ofstream(asset, std::ios::binary) << "abc"; }
  CHECK(sha256File(asset) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");  // FIPS vector
  { std::ofstream(idx) << "{\"assetHash\":\"" << sha256File(asset) << "\",\"durationUs\":4000000,\"entries\":[{\"timeUs\":0,\"pos\":0},{\"timeUs\":1000000,\"pos\":5}]}"; }
  CHECK(AssetIndex::load(idx, asset).has_value());
  { std::ofstream(asset, std::ios::binary) << "abd"; }
  CHECK(!AssetIndex::load(idx, asset, &why) && why == "asset hash mismatch");
  CHECK(!AssetIndex::load("missing.json", "", &why) && why == "index missing");
  CHECK(validToken("svc-one") && !validToken("../etc") && !validToken("a/b") && !validToken(""));
  std::remove(asset); std::remove(idx);
  std::puts(fails ? "FAILED" : "OK"); return fails ? 1 : 0;
}
