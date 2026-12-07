// Bytecode verifier

#pragma once

#include "bytecode.hpp"

#include <cstdint>
#include <vector>

namespace lama {

// The second operand of BEGIN/BEGIN_CLOSURE holds `n_locals` in the low 16 bits.
// Verifier writes required operand stack depth in the high 16 bits.
constexpr unsigned FrameFieldBits = 16;
constexpr std::uint32_t FrameFieldMax = (std::uint32_t{1} << FrameFieldBits) - 1;

constexpr std::int32_t pack_locals(std::uint32_t n_locals, std::uint32_t max_stack) {
  return static_cast<std::int32_t>((max_stack << FrameFieldBits) | n_locals);
}

constexpr std::uint32_t unpack_n_locals(std::int32_t operand) {
  return static_cast<std::uint32_t>(operand) & FrameFieldMax;
}

constexpr std::uint32_t unpack_max_stack(std::int32_t operand) {
  return static_cast<std::uint32_t>(operand) >> FrameFieldBits;
}

#ifndef NDEBUG
// Debug info for verified functions
struct FrameInfo {
  Offset entry;
  std::uint32_t n_locals;
  std::uint32_t max_stack;
};

using VerificationResult = std::vector<FrameInfo>;
#else
using VerificationResult = void;
#endif

VerificationResult verify(Bytecode& bc);

} // namespace lama
