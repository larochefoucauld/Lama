// Bytecode decoding utilities

#pragma once

#include "bytecode.hpp"
#include "opcodes.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lama {

struct Insn {
  std::size_t offset = 0;
  std::size_t size = 0; // encoded size in bytes
  Op op = Op::Eof;
  std::vector<std::int32_t> args;

  std::string serialize(const Bytecode& bc) const;
  
  static void decode(Insn& insn, std::span<const std::uint8_t> code, std::size_t offset);
};

// Get instruction offsets
std::vector<std::size_t> decode_offsets(std::span<const std::uint8_t> code);

} // namespace lama
