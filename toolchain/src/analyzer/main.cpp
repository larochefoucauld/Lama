// lama-analyzer: static analyzer of parameterized bytecode sequences

#include "bytecode.hpp"
#include "decoder.hpp"
#include "sequences.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

void usage(std::FILE* out) {
  std::fprintf(
      out,
      "Usage: lama-analyzer [options] <file.bc>\n"
      "Options:\n"
      "  -h, --help         Show this help message\n"
      "  -n, --top N        Show at most N most frequent sequences\n"
  );
}

} // namespace

int main(int argc, char** argv) {
  std::size_t top = 0; // print all by default
  int i = 1;
  for (; i < argc && argv[i][0] == '-'; ++i) {
    if (!std::strcmp(argv[i], "-h") || !std::strcmp(argv[i], "--help")) {
      usage(stdout);
      return 0;
    } else if (!std::strcmp(argv[i], "-n") || !std::strcmp(argv[i], "--top")) {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "lama-analyzer: option '%s' requires an argument\n", argv[i]);
        return 1;
      }
      char* end = nullptr;
      top = std::strtoul(argv[++i], &end, 10);
      if (end == argv[i] || *end) {
        std::fprintf(stderr, "lama-analyzer: invalid number of sequences '%s'\n", argv[i]);
        return 1;
      }
    } else {
      std::fprintf(stderr, "lama-analyzer: unknown option '%s'\n", argv[i]);
      usage(stderr);
      return 1;
    }
  }
  if (i >= argc) {
    std::fprintf(stderr, "lama-analyzer: no bytecode file specified\n");
    usage(stderr);
    return 1;
  }

  try {
    lama::Bytecode bc = lama::Bytecode::load(argv[i]);
    std::vector<lama::Insn> insns = lama::decode_all(bc.code());
    std::vector<lama::SequenceStats> stats = lama::count_sequences(bc, insns, 2);

    std::sort(stats.begin(), stats.end(), [](const auto& a, const auto& b) {
      if (a.count != b.count) {
        return a.count > b.count;
      }
      if (a.length != b.length) {
        return a.length < b.length;
      }
      return a.text < b.text;
    });
    if (top != 0 && stats.size() > top) {
      stats.resize(top);
    }

    for (const lama::SequenceStats& s : stats) {
      std::printf("%8zu  %s\n", s.count, s.text.c_str());
    }
    std::fflush(stdout);
    return 0;
  } catch (const lama::BytecodeError& e) {
    std::fflush(stdout);
    std::fprintf(stderr, "lama-analyzer: error: %s\n", e.what());
    return 1;
  }
}
