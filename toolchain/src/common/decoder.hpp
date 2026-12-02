// Bytecode decoding utilities

#pragma once

#include "bytecode.hpp"
#include "opcodes.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <vector>

namespace lama {

struct Insn {
  Offset offset = 0;
  unsigned size = 0; // encoded size in bytes
  Op op = Op::Eof;
  std::vector<std::int32_t> args;

  void print(std::FILE* out, const Bytecode& bc) const;
  
  static void decode(Insn& insn, std::span<const std::uint8_t> code, Offset offset);
};

} // namespace lama
