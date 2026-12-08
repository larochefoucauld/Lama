// Bytecode decoding utilities

#pragma once

#include "bytecode.hpp"
#include "opcodes.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>

namespace lama {

class Args {
public:
  unsigned size() const {
    return size_;
  }

  bool empty() const {
    return size_ == 0;
  }

  void clear() {
    size_ = 0;
  }

  const std::int32_t& operator[](unsigned i) const {
    return data_[i];
  }

  const std::int32_t& front() const {
    return data_[0];
  }

  const std::int32_t& back() const {
    return data_[size_ - 1];
  }

  bool push_back(std::int32_t value) {
    if (size_ == MaxOperands) {
      return false;
    }
    data_[size_++] = value;
    return true;
  }

private:
  // Maximal number of operands of an instruction
  static constexpr unsigned MaxOperands = 32;
  
  std::int32_t data_[MaxOperands] = {};
  unsigned size_ = 0;
};

struct Insn {
  Offset offset = 0;
  unsigned size = 0; // encoded size in bytes
  Op op = Op::Eof;
  Args args;

  void print(std::FILE* out, const Bytecode& bc) const;

  static void decode(Insn& insn, std::span<const std::uint8_t> code, Offset offset);
};

} // namespace lama
