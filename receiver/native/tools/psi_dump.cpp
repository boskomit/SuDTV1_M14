// Feeds a TS file through the project-owned parser and prints the JSON result
// (evidence for TC-I05). Exit 2 if no valid PAT/PMT result was produced.
#include <cstdio>
#include <fstream>
#include <vector>
#include "m14/psi.hpp"
int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: psi_dump file.ts\n"); return 1; }
  std::ifstream f(argv[1], std::ios::binary);
  if (!f) return 1;
  m14::PsiAssembler a(1);
  std::vector<uint8_t> buf(188 * 64);
  while (f.read(reinterpret_cast<char*>(buf.data()), buf.size()) || f.gcount() > 0)
    a.feed(buf.data(), size_t(f.gcount()));
  if (!a.result()) { std::puts("{\"status\":\"no valid result\"}"); return 2; }
  std::puts(a.result()->toJson().c_str());
  return 0;
}
