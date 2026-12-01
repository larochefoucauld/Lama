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

void append_escaped(std::string& out, std::string_view s) {
  char buf[8];
  for (unsigned char c : s) {
    switch (c) {
    case '"':
      out += "\\\"";
      break;
    case '\\':
      out += "\\\\";
      break;
    default:
      if (c >= 0x20 && c <= 0x7e) {
        out += static_cast<char>(c);
      } else {
        std::snprintf(buf, sizeof(buf), "\\x%02x", c);
        out += buf;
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

void append_offset(std::string& out, std::int64_t v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "0x%.8x", static_cast<unsigned>(v));
  out += buf;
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
std::size_t decode_at(std::span<const std::uint8_t> code, std::size_t offset, Insn& insn) {
  Reader r(code, offset);
  insn.offset = r.pos();
  std::uint8_t opcode = r.u8();
  insn.op = static_cast<Op>(opcode);

  const Format* format = find_format(insn.op);
  if (!format) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "unknown opcode 0x%02x at offset %zu", opcode, insn.offset);
    throw BytecodeError(buf);
  }

  insn.args.clear();
  for (OperandType type : format->operands) {
    switch (type) {
    case OperandType::U8:
      insn.args.push_back(r.u8());
      break;
    case OperandType::I32:
      insn.args.push_back(r.i32());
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
        insn.args.push_back(kind);
        insn.args.push_back(r.i32());
      }
      break;
    }
    }
  }
  return r.pos();
}

} // namespace

void Insn::decode(Insn& insn, std::span<const std::uint8_t> code, std::size_t offset) {
  insn.size = decode_at(code, offset, insn) - offset;
}

std::vector<std::size_t> decode_offsets(std::span<const std::uint8_t> code) {
  Insn insn;
  std::vector<std::size_t> offsets;
  std::size_t offset = 0;
  while (offset < code.size()) {
    offset = decode_at(code, offset, insn);
    offsets.push_back(insn.offset);
    if (insn.op == Op::Eof) {
      break;
    }
  }
  return offsets;
}

std::string Insn::serialize(const Bytecode& bc) const {
  const char* name = op_name(static_cast<std::uint8_t>(op));
  assert(name);
  std::string out = name;
  for (std::size_t i = 0; i < args.size(); ++i) {
    out += ' ';
    if (i == 0 && has_string_operand(op)) {
      out += '"';
      append_escaped(out, bc.string_at(args[i]));
      out += '"';
    } else if (i == 0 && has_code_target(op) && args[i] < 0) {
      // External reference: lookup string table
      const std::int32_t offset = static_cast<std::int32_t>(-static_cast<std::int64_t>(args[i]) - 1);
      out += bc.string_at(offset);
    } else if (i == 0 && has_code_target(op)) {
      append_offset(out, args[i]);
    } else {
      out += std::to_string(args[i]);
    }
  }
  return out;
}

} // namespace lama
