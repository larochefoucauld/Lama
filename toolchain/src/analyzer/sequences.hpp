// Statistics of bytecode sequences

#pragma once

#include "bytecode.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lama {

struct InstSeq {
  const Bytecode* bc;
  std::size_t start; // start offset
  std::size_t end; // end offset
  std::size_t length; // number of instructions

  bool operator==(const InstSeq& other) const;
  bool operator<(const InstSeq& other) const;

  std::string serialize() const;
};

struct SequenceStats {
  InstSeq seq;
  std::size_t count; // number of occurrences
};

// Set labels in the bytecode and determine linear blocks reachable from the
// entry points. In each reachable block count sequences of parameterized bytecode
// instructions of length up to max_length.
std::vector<SequenceStats>
count_sequences(const Bytecode& bc, std::span<const std::size_t> offsets, std::size_t max_length);

} // namespace lama
