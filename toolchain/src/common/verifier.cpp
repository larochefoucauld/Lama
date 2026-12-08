#include "verifier.hpp"

#include "bytecode.hpp"
#include "decoder.hpp"
#include "opcodes.hpp"
#include "stack.hpp"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace lama {

namespace {

constexpr std::uint32_t Unvisited = std::numeric_limits<std::uint32_t>().max();

// Per-instruction verification state
struct Entry {
  std::uint32_t depth = Unvisited;
  Offset func = Unvisited;
};

struct Signature {
  std::uint32_t n_args = 0;
  std::uint32_t n_locals = 0;
  std::uint32_t n_captured = 0;

  bool operator==(const Signature&) const = default;
};

struct Jump {
  Offset target;
  std::uint32_t depth;
};

bool is_begin(std::uint8_t opcode) {
  return opcode == static_cast<std::uint8_t>(Op::Begin) || opcode == static_cast<std::uint8_t>(Op::BeginClosure);
}

class Verifier {
public:
  explicit Verifier(Bytecode& bc)
      : bc_(bc)
      , code_(bc.mutable_code())
      , entries_(code_.size())
      , jumps_(stack_view<Jump, 0, StackBytes / 2>())
      , calls_(stack_view<Offset, StackBytes / 2, StackBytes / 2>()) {}

  VerificationResult run();

private:
  [[noreturn]] void fail(Offset at, const std::string& what) const;

  [[noreturn]] void fail_here(const std::string& what) const {
    fail(at_, what);
  }

  Signature signature_at(Offset func);
  void start_function(Offset func);
  void finish_function();
  void scan(Offset start, std::uint32_t depth);

  void need(std::uint32_t n) const;
  void push(std::uint32_t n);
  void pop(std::uint32_t n);
  std::uint32_t nonneg(std::int32_t n) const;
  void check_string(std::int32_t offset) const;
  void check_global(std::int32_t index) const;
  void check_index(std::int32_t index, std::uint64_t limit, const char* what) const;
  void verify_jump(std::int32_t target, std::uint32_t depth);
  void record_jump(Jump jump);
  void record_call(Offset target);
  void verify_call(const Insn& insn);
  void verify_closure(const Insn& insn);

  Bytecode& bc_;
  const std::span<std::uint8_t> code_;
  std::vector<Entry> entries_;
  StackView<Jump> jumps_;
  StackView<Offset> calls_;
#ifndef NDEBUG
  std::vector<FrameInfo> frames_;
#endif

  Insn scratch_; // temporary buffer for decoding

  // Current function
  Offset cur_func_ = 0;
  Signature cur_sig_;
  std::uint32_t max_depth_ = 0;

  // Current instruction
  Offset at_ = 0; // offset
  Insn insn_;
  std::uint32_t depth_ = 0; // stack depth just before at_
};

void Verifier::fail(Offset at, const std::string& what) const {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "0x%.8x", at);
  throw BytecodeError(std::string("verification failed at offset ") + buf + ": " + what);
}

Signature Verifier::signature_at(Offset func) {
  Insn::decode(scratch_, code_, func);
  assert(is_begin(code_[func]));
  Signature sig;
  sig.n_args = scratch_.args[0];
  sig.n_locals = unpack_n_locals(scratch_.args[1]);
  sig.n_captured = scratch_.op == Op::BeginClosure ? scratch_.args[2] : 0;
  return sig;
}

void Verifier::need(std::uint32_t n) const {
  if (depth_ < n) {
    fail_here(
        "operand stack underflow (the instruction needs " + std::to_string(n) + " value(s), the stack holds " +
        std::to_string(depth_) + ")"
    );
  }
}

void Verifier::push(std::uint32_t n) {
  std::uint64_t new_depth = depth_ + n;
  if (new_depth > FrameFieldMax) {
    fail_here("operand stack is too deep (more than " + std::to_string(FrameFieldMax) + " values)");
  }
  depth_ = new_depth;
  max_depth_ = std::max(max_depth_, depth_);
}

void Verifier::pop(std::uint32_t n) {
  if (depth_ < n) {
    fail_here("operand stack underflow (at least " + std::to_string(n) + " values required)");
  }
  depth_ -= n;
}

std::uint32_t Verifier::nonneg(std::int32_t n) const {
  if (n < 0) {
    fail_here("negative operand " + std::to_string(n));
  }
  return n;
}

void Verifier::check_string(std::int32_t offset) const {
  try {
    bc_.string_at(offset);
  } catch (const BytecodeError& e) {
    fail_here(e.what());
  }
}

void Verifier::check_global(std::int32_t index) const {
  if (index < 0) {
    fail_here("external global variables are not supported");
  }
  check_index(index, bc_.globals_count(), "global");
}

void Verifier::check_index(std::int32_t index, std::uint64_t limit, const char* what) const {
  if (index < 0 || static_cast<std::uint64_t>(index) >= limit) {
    fail_here(
        std::string(what) + " index " + std::to_string(index) + " is out of range [0, " + std::to_string(limit) + ")"
    );
  }
}

void Verifier::record_jump(Jump jump) {
  if (!jumps_.try_push(jump)) {
    fail_here("too many jumps");
  }
}

void Verifier::record_call(Offset target) {
  // Functions that were already started are verified
  if (entries_[target].func != Unvisited) {
    return;
  }
  if (!calls_.try_push(target)) {
    fail_here("too many calls");
  }
}

void Verifier::verify_jump(std::int32_t target, std::uint32_t depth) {
  if (target < 0 || static_cast<std::size_t>(target) >= code_.size()) {
    fail_here("jump target " + std::to_string(target) + " is outside the code section");
  }
  record_jump({static_cast<Offset>(target), depth});
}

void Verifier::verify_call(const Insn& insn) {
  const std::int32_t target = insn.args[0];
  const std::uint64_t n_args = nonneg(insn.args[1]);
  if (target < 0) {
    // The name is resolved by the interpreter
    check_string(static_cast<std::int32_t>(-static_cast<std::int64_t>(target) - 1));
  } else {
    if (static_cast<std::size_t>(target) >= code_.size() || code_[target] != static_cast<std::uint8_t>(Op::Begin)) {
      fail_here("CALL target " + std::to_string(target) + " is not a function entry (BEGIN)");
    }
    const Signature sig = signature_at(target);
    if (sig.n_args != n_args) {
      fail_here(
          "CALL passes " + std::to_string(n_args) + " argument(s) to the function at offset " + std::to_string(target) +
          " that takes " + std::to_string(sig.n_args)
      );
    }
    record_call(target);
  }
  pop(n_args);
  push(1);
}

void Verifier::verify_closure(const Insn& insn) {
  const std::int32_t target = insn.args[0];
  const std::uint64_t n_captured = nonneg(insn.args[1]);
  if (target < 0) {
    fail_here("external CLOSURE targets are not supported");
  }
  if (static_cast<std::size_t>(target) >= code_.size() || !is_begin(code_[target])) {
    fail_here("CLOSURE target " + std::to_string(target) + " is not a function entry (BEGIN or BEGIN_CLOSURE)");
  }
  const Signature sig = signature_at(target);
  if (sig.n_captured != n_captured) {
    fail_here(
        "CLOSURE captures " + std::to_string(n_captured) + " value(s), but the function at offset " +
        std::to_string(target) + " expects " + std::to_string(sig.n_captured)
    );
  }
  for (std::size_t k = 2; k + 1 < insn.args.size(); k += 2) {
    const std::int32_t kind = insn.args[k];
    const std::int32_t index = insn.args[k + 1];
    switch (static_cast<ClosureCaptureKind>(insn.args[k])) {
    case ClosureCaptureKind::Global:
      check_global(index);
      break;
    case ClosureCaptureKind::Local:
      check_index(index, cur_sig_.n_locals, "local variable");
      break;
    case ClosureCaptureKind::Arg:
      check_index(index, cur_sig_.n_args, "argument");
      break;
    case ClosureCaptureKind::Captured:
      check_index(index, cur_sig_.n_captured, "captured variable");
      break;
    default:
      fail_here("Unexpected CLOSURE capture kind: " + std::to_string(kind));
    }
  }
  push(n_captured + 1); // captured values + code ref
  pop(n_captured + 1);
  push(1);
  record_call(target);
}

void Verifier::start_function(Offset func) {
  cur_func_ = func;
  Insn::decode(scratch_, code_, func);
  std::int32_t n_locals = scratch_.args[1];
  std::int32_t n_captured = scratch_.op == Op::BeginClosure ? scratch_.args[2] : 0;
  at_ = func;
  if (scratch_.args[0] < 0) {
    fail_here("negative number of arguments");
  }
  if (n_locals < 0 || static_cast<std::uint32_t>(n_locals) > FrameFieldMax) {
    fail_here("number of locals " + std::to_string(n_locals) + " is out of range [0, 65536)");
  }
  if (n_captured < 0) {
    fail_here("negative number of captured variables");
  }
  cur_sig_ = {
      static_cast<std::uint32_t>(scratch_.args[0]),
      static_cast<std::uint32_t>(n_locals),
      static_cast<std::uint32_t>(n_captured)
  };
  entries_[func] = {0, func};
  max_depth_ = 0;
  record_jump({func + scratch_.size, 0});
}

void Verifier::finish_function() {
  // Write computed max_depth to BEGIN/BEGIN_CLOSURE operand for runtime stack overflow checks
  std::int32_t packed = pack_locals(cur_sig_.n_locals, max_depth_);
  std::memcpy(&code_[cur_func_ + 1 + sizeof(std::int32_t)], &packed, sizeof(packed));
#ifndef NDEBUG
  frames_.push_back({cur_func_, cur_sig_.n_locals, max_depth_});
#endif
}

void Verifier::scan(Offset offset, std::uint32_t depth) {
  depth_ = depth;
  for (;;) {
    at_ = offset;
    if (offset >= code_.size()) {
      fail_here("control flow runs past the end of the code section");
    }
    if (is_begin(code_[offset])) {
      fail_here("a function entry is reached by a jump or by falling through, not by a call");
    }

    Entry& entry = entries_[offset];
    if (entry.func != Unvisited) {
      if (entry.depth != depth_) {
        fail_here(
            "operand stack depth mismatch at a join point (" + std::to_string(entry.depth) + " vs " +
            std::to_string(depth_) + ")"
        );
      }
      if (entry.func == cur_func_) {
        // Everything below already visited
        return;
      }
      if (signature_at(entry.func) != cur_sig_) {
        fail_here(
            "the instruction is reachable inside functions at offsets " + std::to_string(entry.func) + " and " +
            std::to_string(cur_func_) + ", which have different signatures"
        );
      }
    }
    entry = {static_cast<std::uint32_t>(depth_), cur_func_};

    Insn::decode(insn_, code_, offset);
    const Insn& insn = insn_;
    const Args& args = insn.args;

    switch (insn.op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::Div:
    case Op::Mod:
    case Op::Lt:
    case Op::Le:
    case Op::Gt:
    case Op::Ge:
    case Op::Eq:
    case Op::Ne:
    case Op::And:
    case Op::Or:
    case Op::PattStrCmp:
      pop(2);
      push(1);
      break;
    case Op::Const:
      push(1);
      break;
    case Op::Dup:
      need(1);
      push(1);
      break;
    case Op::String:
      check_string(args[0]);
      push(1);
      break;
    case Op::Sexp: {
      check_string(args[0]);
      auto n_fields = nonneg(args[1]);
      need(n_fields);
      push(1); // tag
      pop(n_fields + 1);
      push(1); // result
      break;
    }
    case Op::Sta:
      pop(3);
      push(1);
      break;
    case Op::Jmp:
      verify_jump(args[0], depth_);
      return;
    case Op::End:
      if (depth_ != 1) {
        fail_here("END requires exactly one value on the stack, found " + std::to_string(depth_));
      }
      return;
    case Op::Drop:
      pop(1);
      break;
    case Op::Swap:
      pop(2);
      push(2);
      break;
    case Op::Elem:
      pop(2);
      push(1);
      break;
    case Op::LdGlo:
      check_global(args[0]);
      push(1);
      break;
    case Op::StGlo:
      check_global(args[0]);
      need(1);
      break;
    case Op::LdLoc:
      check_index(args[0], cur_sig_.n_locals, "local variable");
      push(1);
      break;
    case Op::StLoc:
      check_index(args[0], cur_sig_.n_locals, "local variable");
      need(1);
      break;
    case Op::LdArg:
      check_index(args[0], cur_sig_.n_args, "argument");
      push(1);
      break;
    case Op::StArg:
      check_index(args[0], cur_sig_.n_args, "argument");
      need(1);
      break;
    case Op::LdClo:
      check_index(args[0], cur_sig_.n_captured, "captured variable");
      push(1);
      break;
    case Op::StClo:
      check_index(args[0], cur_sig_.n_captured, "captured variable");
      need(1);
      break;
    case Op::CjmpZ:
    case Op::CjmpNz:
      pop(1);
      verify_jump(args[0], depth_);
      break;
    case Op::Closure:
      verify_closure(insn);
      break;
    case Op::Callc: {
      auto n_args = nonneg(args[0]);
      pop(n_args + 1);
      push(1); // result
      break;
    }
    case Op::Call:
      verify_call(insn);
      break;
    case Op::Tag:
      check_string(args[0]);
      pop(1);
      push(1);
      break;
    case Op::Array:
    case Op::PattString:
    case Op::PattArray:
    case Op::PattSexp:
    case Op::PattBoxed:
    case Op::PattUnboxed:
    case Op::PattClosure:
      pop(1);
      push(1);
      break;
    case Op::Fail:
    case Op::FailKeep:
      need(1);
      return;
    case Op::Line:
      break;
    case Op::Barray: {
      auto n = nonneg(args[0]);
      pop(n);
      push(1);
      break;
    }
    case Op::Eof:
      fail_here("EOF is reachable");
      break;
    case Op::Begin:
    case Op::BeginClosure:
      fail_here("unexpected function entry");
      break;
    }
    offset += insn.size;
  }
}

VerificationResult Verifier::run() {
  // Verify globals and functions
  for (const Bytecode::PublicSymbol& pub : bc_.public_symbols()) {
    at_ = 0;
    if (pub.kind == PubKind::Global) {
      if (pub.code_offset < 0 || static_cast<std::size_t>(pub.code_offset) >= bc_.globals_count()) {
        fail(
            0,
            "public global '" + std::string(pub.name) + "' has index " + std::to_string(pub.code_offset) +
                " out of range"
        );
      }
    } else if (pub.code_offset < 0 || static_cast<std::size_t>(pub.code_offset) >= code_.size()) {
      fail(0, "public function '" + std::string(pub.name) + "' is outside the code section");
    }
  }

  // Traverse from entrypoints
  for (Offset entry : bc_.entry_points()) {
    if (entry >= code_.size() || code_[entry] != static_cast<std::uint8_t>(Op::Begin)) {
      fail(entry, "entry point is not a function entry (BEGIN)");
    }
    if (!calls_.try_push(entry)) {
      fail_here("too many calls");
    }
  }

  while (!calls_.empty()) {
    const Offset func = calls_.peek();
    calls_.pop();
    if (entries_[func].func != Unvisited) {
      continue;
    }
    start_function(func);
    // Handle all blocks that are reachable (via jumps)
    // from this function before moving to the next one
    while (!jumps_.empty()) {
      const Jump jump = jumps_.peek();
      jumps_.pop();
      scan(jump.target, jump.depth);
    }
    finish_function();
  }
#ifndef NDEBUG
  return std::move(frames_);
#endif
}

} // namespace

VerificationResult verify(Bytecode& bc) {
  return Verifier(bc).run();
}

} // namespace lama
