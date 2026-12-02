// Statistics of bytecode sequences

#pragma once

#include "bytecode.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <vector>

namespace lama {

struct InstSeq {
  Offset start; // start offset
  Offset end; // end offset

  void print(std::FILE* out, const Bytecode& bc) const;

  struct Cmp {
    explicit Cmp(std::span<const std::uint8_t> code)
        : code_(code) {}

    bool operator()(const InstSeq& a, const InstSeq& b) const;

  private:
    std::span<const std::uint8_t> code_;
  };
};

using Count = unsigned;


struct SeqStats {
  InstSeq seq;
  Count count; // number of occurrences
};

// Set labels in the bytecode and determine linear blocks reachable from the
// entry points. In each reachable block count sequences of parameterized bytecode
// instructions of length up to max_length.
std::vector<SeqStats> count_sequences(const Bytecode& bc, unsigned max_length);

} // namespace lama
