#include "decoder.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>

namespace lama {

namespace {

enum class OperandType : std::uint8_t {
  U8,
  I32,
  // List of (u8 kind, i32 index)
  CaptureList,
};

struct Format {
  Op op;
  std::span<const OperandType> operands;
};

using O = OperandType;

constexpr OperandType I32[] = {O::I32};
constexpr OperandType I32_I32[] = {O::I32, O::I32};
constexpr OperandType I32_I32_I32[] = {O::I32, O::I32, O::I32};
constexpr OperandType I32_Captures[] = {O::I32, O::I32, O::CaptureList};

constexpr Format Formats[] = {
    {Op::Add, {}},
    {Op::Sub, {}},
    {Op::Mul, {}},
    {Op::Div, {}},
    {Op::Mod, {}},
    {Op::Lt, {}},
    {Op::Le, {}},
    {Op::Gt, {}},
    {Op::Ge, {}},
    {Op::Eq, {}},
    {Op::Ne, {}},
    {Op::And, {}},
    {Op::Or, {}},
    {Op::Const, I32},
    {Op::String, I32},
    {Op::Sexp, I32_I32},
    {Op::Sta, {}},
    {Op::Jmp, I32},
    {Op::End, {}},
    {Op::Drop, {}},
    {Op::Dup, {}},
    {Op::Swap, {}},
    {Op::Elem, {}},
    {Op::LdGlo, I32},
    {Op::LdLoc, I32},
    {Op::LdArg, I32},
    {Op::LdClo, I32},
    {Op::StGlo, I32},
    {Op::StLoc, I32},
    {Op::StArg, I32},
    {Op::StClo, I32},
    {Op::CjmpZ, I32},
    {Op::CjmpNz, I32},
    {Op::Begin, I32_I32},
    {Op::BeginClosure, I32_I32_I32},
    {Op::Closure, I32_Captures},
    {Op::Callc, I32},
    {Op::Call, I32_I32},
    {Op::Tag, I32_I32},
    {Op::Array, I32},
    {Op::Fail, I32_I32},
    {Op::FailKeep, I32_I32},
    {Op::Line, I32},
    {Op::PattStrCmp, {}},
    {Op::PattString, {}},
    {Op::PattArray, {}},
    {Op::PattSexp, {}},
    {Op::PattBoxed, {}},
    {Op::PattUnboxed, {}},
    {Op::PattClosure, {}},
    {Op::Barray, I32},
    {Op::Eof, {}},
};

void append_escaped(std::FILE* f, std::string_view s) {
  for (unsigned char c : s) {
    switch (c) {
    case '"':
      std::fputs("\\\"", f);
      break;
    case '\\':
      std::fputs("\\\\", f);
      break;
    default:
      if (c >= 0x20 && c <= 0x7e) {
        std::fputc(c, f);
      } else {
        std::fprintf(f, "\\x%02x", c);
      }
      break;
    }
  }
}

bool has_string_operand(Op op) {
  return op == Op::String || op == Op::Sexp || op == Op::Tag;
}

bool has_code_target(Op op) {
  switch (op) {
  case Op::Jmp:
  case Op::CjmpZ:
  case Op::CjmpNz:
  case Op::Call:
  case Op::Closure:
    return true;
  default:
    return false;
  }
}

void append_offset(std::FILE* f, std::int64_t v) {
  std::fprintf(f, "0x%.8x", static_cast<unsigned>(v));
}

const Format* find_format(Op op) {
  for (const Format& f : Formats) {
    if (f.op == op) {
      return &f;
    }
  }
  return nullptr;
}

// Decode the instruction at `offset`, return its end offset
Offset decode_at(std::span<const std::uint8_t> code, Offset offset, Insn& insn) {
  Reader r(code, offset);
  insn.offset = r.pos();
  std::uint8_t opcode = r.u8();
  insn.op = static_cast<Op>(opcode);

  const Format* format = find_format(insn.op);
  if (!format) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "unknown opcode 0x%02x at offset %u", opcode, insn.offset);
    throw BytecodeError(buf);
  }

  insn.args.clear();
  auto add = [&](std::int32_t value) {
    if (!insn.args.push_back(value)) {
      throw BytecodeError("too many operands at offset " + std::to_string(insn.offset));
    }
  };
  for (OperandType type : format->operands) {
    switch (type) {
    case OperandType::U8:
      add(r.u8());
      break;
    case OperandType::I32:
      add(r.i32());
      break;
    case OperandType::CaptureList: {
      if (insn.args.empty() || insn.args.back() < 0) {
        throw BytecodeError("malformed closure at offset " + std::to_string(insn.offset));
      }
      std::size_t n = static_cast<std::size_t>(insn.args.back());
      for (std::size_t j = 0; j < n; ++j) {
        std::uint8_t kind = r.u8();
        if (kind > static_cast<std::uint8_t>(ClosureCaptureKind::Captured)) {
          throw BytecodeError(
              "unknown capture kind " + std::to_string(kind) + " at offset " + std::to_string(insn.offset)
          );
        }
        add(kind);
        add(r.i32());
      }
      break;
    }
    }
  }
  return r.pos();
}

} // namespace

void Insn::decode(Insn& insn, std::span<const std::uint8_t> code, Offset offset) {
  insn.size = decode_at(code, offset, insn) - offset;
}

void Insn::print(std::FILE* out, const Bytecode& bc) const {
  const char* name = op_name(static_cast<std::uint8_t>(op));
  assert(name);
  std::fputs(name, out);
  for (std::size_t i = 0; i < args.size(); ++i) {
    std::fputc(' ', out);
    if (i == 0 && has_string_operand(op)) {
      std::fputc('"', out);
      append_escaped(out, bc.string_at(args[i]));
      std::fputc('"', out);
    } else if (i == 0 && has_code_target(op) && args[i] < 0) {
      // External reference: lookup string table
      const std::int32_t offset = static_cast<std::int32_t>(-static_cast<std::int64_t>(args[i]) - 1);
      std::string_view name = bc.string_at(offset);
      std::fwrite(name.data(), 1, name.size(), out);
    } else if (i == 0 && has_code_target(op)) {
      append_offset(out, args[i]);
    } else {
      std::fprintf(out, "%d", args[i]);
    }
  }
}

} // namespace lama
