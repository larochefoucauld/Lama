// Statistics of bytecode sequences

#pragma once

#include "bytecode.hpp"
#include "decoder.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace lama {

struct SequenceStats {
  std::string text; // rendered sequence of bytecodes
  std::size_t length; // number of instructions in the sequence
  std::size_t count; // number of occurrences
};

std::vector<SequenceStats> count_sequences(const Bytecode& bc, const std::vector<Insn>& insns, std::size_t max_length);

} // namespace lama
