#include "sequences.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace lama {

namespace {

bool has_code_target(const Insn& insn) {
  switch (insn.op) {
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

bool is_terminator(const Insn& insn) {
  switch (insn.op) {
  case Op::Jmp:
  case Op::End:
  case Op::Fail:
  case Op::FailKeep:
  case Op::Eof:
    return true;
  default:
    return false;
  }
}

std::string hex(std::int64_t v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "0x%.8llx", static_cast<unsigned long long>(v));
  return buf;
}

using Counts = std::unordered_map<std::string, std::size_t>;

} // namespace

std::vector<SequenceStats> count_sequences(const Bytecode& bc, const std::vector<Insn>& insns, std::size_t max_length) {
  if (insns.empty() || max_length == 0) {
    return {};
  }
  if (insns.back().op != Op::Eof) {
    throw BytecodeError("code does not end with EOF");
  }

  // Instruction boundaries, used to validate jump targets
  std::unordered_set<std::size_t> boundaries;
  boundaries.reserve(insns.size());
  for (const Insn& insn : insns) {
    boundaries.insert(insn.offset);
  }

  // A block starts:
  // - at the entry point
  // - at any jump target
  // - right after a  control transfer
  std::unordered_set<std::size_t> starts = {insns.front().offset};
  for (std::size_t i = 0; i < insns.size(); ++i) {
    const Insn& insn = insns[i];
    if (has_code_target(insn)) {
      std::int32_t target = insn.args.at(0);
      if (target >= 0) {
        if (!boundaries.contains(static_cast<std::size_t>(target))) {
          throw BytecodeError(
              "jump target " + hex(target) + " at offset " + hex(static_cast<std::int64_t>(insn.offset)) +
              " does not point at an instruction boundary"
          );
        }
        starts.insert(static_cast<std::size_t>(target));
      }
    }
    if (is_terminator(insn) && i + 1 < insns.size()) {
      starts.insert(insns[i + 1].offset);
    }
  }

  // Count sequences inside each linear block
  std::vector<Counts> counts(max_length);
  std::vector<SequenceStats> result;
  std::deque<std::string> window;

  for (const Insn& insn : insns) {
    if (starts.contains(insn.offset)) {
      window.clear();
    }
    std::string text = format_insn(bc, insn);

    // Obtain longer sequences by concatenating with known prefixes
    std::string seq = text;
    ++counts[0][seq];
    std::size_t available = std::min(window.size(), max_length - 1);
    for (std::size_t k = 1; k <= available; ++k) {
      seq = window[window.size() - k] + " ; " + seq;
      ++counts[k][seq];
    }
    window.push_back(std::move(text));
    if (window.size() == max_length) {
      window.pop_front();
    }
  }

  for (std::size_t len = 0; len < max_length; ++len) {
    for (auto& [text, cnt] : counts[len]) {
      result.emplace_back(std::move(text), len + 1, cnt);
    }
  }
  return result;
}

} // namespace lama
