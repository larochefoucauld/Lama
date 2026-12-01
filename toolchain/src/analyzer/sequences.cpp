#include "sequences.hpp"

#include "decoder.hpp"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lama {

namespace {

bool has_internal_code_target(const Insn& insn) {
  switch (insn.op) {
  case Op::Jmp:
  case Op::CjmpZ:
  case Op::CjmpNz:
  case Op::Call:
  case Op::Closure:
    return insn.args.front() >= 0;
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

} // namespace

bool InstSeq::operator==(const InstSeq& other) const {
  if (length != other.length) {
    return false;
  }
  return std::equal(bc->code().begin() + start, bc->code().begin() + end, other.bc->code().begin() + other.start);
}

bool InstSeq::operator<(const InstSeq& other) const {
  if (length != other.length) {
    return length < other.length;
  }
  return std::lexicographical_compare(
      bc->code().begin() + start,
      bc->code().begin() + end,
      other.bc->code().begin() + other.start,
      other.bc->code().begin() + other.end
  );
}

std::vector<SequenceStats>
count_sequences(const Bytecode& bc, std::span<const std::size_t> offsets, std::size_t max_length) {
  if (offsets.empty() || max_length == 0) {
    return {};
  }
  const std::span<const std::uint8_t> code = bc.code();
  if (code[offsets.back()] != static_cast<std::uint8_t>(Op::Eof)) {
    throw BytecodeError("code does not end with EOF");
  }

  // Map code offset to instruction index
  std::unordered_map<std::size_t, std::size_t> index_of;
  index_of.reserve(offsets.size());
  for (std::size_t i = 0; i < offsets.size(); ++i) {
    index_of.emplace(offsets[i], i);
  }
  auto resolve_target = [&](Insn& insn) -> std::size_t {
    assert(has_internal_code_target(insn));
    auto target = insn.args.front();
    auto at = index_of.find(static_cast<std::size_t>(target));
    if (at == index_of.end()) {
      throw BytecodeError(
          "jump target " + hex(target) + " at offset " + hex(static_cast<std::int64_t>(insn.offset)) +
          " does not point at an instruction boundary"
      );
    }
    return at->second;
  };

  auto decode = [&](Insn& insn, std::size_t i) {
    return Insn::decode(insn, code, offsets[i]);
  };

  // Entry points: start of the code and public functions
  std::vector<std::size_t> entrypoints;
  for (std::size_t entry : bc.entry_points()) {
    auto at = index_of.find(entry);
    if (at == index_of.end()) {
      throw BytecodeError(
          "entry point " + hex(static_cast<std::int64_t>(entry)) + " does not point at an instruction boundary"
      );
    }
    entrypoints.push_back(at->second);
  }

  // Block start labels:
  // - entry points
  // - jump targets
  // - the instruction after a call
  std::unordered_set<std::size_t> labels(entrypoints.begin(), entrypoints.end());
  Insn insn;
  for (std::size_t i = 0; i < offsets.size(); ++i) {
    decode(insn, i);
    if (has_internal_code_target(insn)) {
      labels.insert(resolve_target(insn));
    }
    if (insn.op == Op::Call) {
      assert(i + 1 < offsets.size());
      labels.insert(i + 1);
    }
  }

  // Determine reachable blocks by walking CFG
  // starting from bytecode entry points
  std::unordered_set<std::size_t> reachable_labels;
  std::vector<std::size_t> worklist = entrypoints;
  while (!worklist.empty()) {
    std::size_t label = worklist.back();
    worklist.pop_back();
    if (reachable_labels.contains(label)) {
      continue;
    }
    reachable_labels.insert(label);
    for (size_t i = label; i < offsets.size(); ++i) {
      if (i != label && labels.contains(i)) {
        // Fall-through block: mark the next one as reachable
        worklist.push_back(i);
      }
      decode(insn, i);
      if (has_internal_code_target(insn)) {
        worklist.push_back(resolve_target(insn));
      }
      if (is_terminator(insn)) {
        break;
      }
    }
  }

  // Count sequences in each block
  std::map<InstSeq, std::size_t> counts;
  std::deque<InstSeq> window;
  for (std::size_t start : reachable_labels) {
    window.clear();
    for (std::size_t i = start; i < offsets.size(); ++i) {
      decode(insn, i);
      std::size_t start_off = offsets[i];
      std::size_t end_off = start_off + insn.size;

      // Count sequences ending at this instruction: the current one alone,
      // and the current one preceded by up to max_length - 1 instructions
      // of the same block
      ++counts[InstSeq{&bc, start_off, end_off, 1}];
      std::size_t available = std::min(window.size(), max_length - 1);
      for (std::size_t k = 1; k <= available; ++k) {
        const InstSeq& prefix = window[window.size() - k];
        ++counts[InstSeq{&bc, prefix.start, end_off, k + 1}];
      }
      window.push_back(InstSeq{&bc, start_off, end_off, 1});
      if (window.size() == max_length) {
        window.pop_front();
      }
      if (is_terminator(insn) || labels.contains(i + 1)) {
        break;
      }
    }
  }

  std::vector<SequenceStats> result;
  result.reserve(counts.size());
  for (auto& [key, cnt] : counts) {
    result.push_back({key, cnt});
  }
  return result;
}

std::string InstSeq::serialize() const {
  std::string out;
  std::size_t offset = start;
  Insn insn;
  for (std::size_t n = 0; n < length; ++n) {
    Insn::decode(insn, bc->code(), offset);
    offset = insn.offset + insn.size;
    if (!out.empty()) {
      out += " ; ";
    }
    out += insn.serialize(*bc);
  }
  return out;
}

} // namespace lama
