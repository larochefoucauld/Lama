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

// Decoded instruction
struct Insn {
  std::size_t offset = 0;
  Op op = Op::Eof;
  std::vector<std::int32_t> args;
};

std::vector<Insn> decode_all(std::span<const std::uint8_t> code);

std::string format_insn(const Bytecode& bc, const Insn& insn);

} // namespace lama
