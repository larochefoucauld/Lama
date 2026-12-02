#include "sequences.hpp"

#include "decoder.hpp"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <string>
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

bool InstSeq::Cmp::operator()(const InstSeq& a, const InstSeq& b) const {
  return std::lexicographical_compare(
      code_.begin() + a.start,
      code_.begin() + a.end,
      code_.begin() + b.start,
      code_.begin() + b.end
  );
}

std::vector<SeqStats> count_sequences(const Bytecode& bc, unsigned max_length) {
  if (max_length == 0) {
    return {};
  }
  const std::span<const std::uint8_t> code = bc.code();
  if (code.empty()) {
    throw BytecodeError("empty code section");
  }

  Insn insn;
  auto decode = [&](Offset offset) {
    Insn::decode(insn, code, offset);
    return insn;
  };
  // Offset of the instruction following `insn`
  auto next_offset = [&](const Insn& i) {
    return i.offset + static_cast<Offset>(i.size);
  };

  // Entry points: start of the code and public functions
  std::vector<Offset> entrypoints;
  std::unordered_set<Offset> labels;
  for (std::size_t entry : bc.entry_points()) {
    if (entry >= code.size()) {
      throw BytecodeError("entry point " + hex(static_cast<std::int64_t>(entry)) + " is outside the code section");
    }
    entrypoints.push_back(static_cast<Offset>(entry));
    labels.insert(static_cast<Offset>(entry));
  }

  // Block start labels:
  // - entry points (added above)
  // - jump targets
  // - the instruction after a call
  bool ends_with_eof = false;
  for (Offset offset = 0; offset < code.size();) {
    Insn current = decode(offset);
    if (has_internal_code_target(current)) {
      labels.insert(static_cast<Offset>(current.args.front()));
    }
    Offset next = next_offset(current);
    if (current.op == Op::Call && next < code.size()) {
      labels.insert(next);
    }
    if (current.op == Op::Eof) {
      ends_with_eof = true;
      break;
    }
    offset = next;
  }
  if (!ends_with_eof) {
    throw BytecodeError("code does not end with EOF");
  }

  // Determine reachable blocks by walking the CFG from the entry points
  std::unordered_set<Offset> reachable_labels;
  std::vector<Offset> worklist = entrypoints;
  while (!worklist.empty()) {
    Offset label = worklist.back();
    worklist.pop_back();
    if (reachable_labels.contains(label)) {
      continue;
    }
    reachable_labels.insert(label);
    for (Offset offset = label; offset < code.size();) {
      if (offset != label && labels.contains(offset)) {
        // Fall-through block: mark the next one as reachable
        worklist.push_back(offset);
      }
      Insn current = decode(offset);
      if (has_internal_code_target(current)) {
        worklist.push_back(static_cast<Offset>(current.args.front()));
      }
      if (is_terminator(current)) {
        break;
      }
      offset = next_offset(current);
    }
  }

  // Count sequences in each block
  std::map<InstSeq, Count, InstSeq::Cmp> counts{InstSeq::Cmp(code)};
  std::deque<InstSeq> window;
  for (Offset start : reachable_labels) {
    window.clear();
    for (Offset offset = start; offset < code.size();) {
      Insn current = decode(offset);
      Offset end_off = next_offset(current);

      // Count sequences ending at this instruction: the current one alone,
      // and the current one preceded by up to max_length - 1 instructions
      // of the same block
      ++counts[InstSeq{offset, end_off}];
      std::size_t available = std::min(window.size(), static_cast<std::size_t>(max_length) - 1);
      for (std::size_t k = 1; k <= available; ++k) {
        const InstSeq& prefix = window[window.size() - k];
        ++counts[InstSeq{prefix.start, end_off}];
      }
      window.push_back(InstSeq{offset, end_off});
      if (window.size() == max_length) {
        window.pop_front();
      }
      if (is_terminator(current) || labels.contains(end_off)) {
        break;
      }
      offset = end_off;
    }
  }

  std::vector<SeqStats> result;
  result.reserve(counts.size());
  for (auto& [key, cnt] : counts) {
    result.push_back({key, cnt});
  }
  return result;
}

void InstSeq::print(std::FILE* out, const Bytecode& bc) const {
  const std::span<const std::uint8_t> code = bc.code();
  Insn insn;
  bool first = true;
  for (Offset offset = start; offset < end;) {
    Insn::decode(insn, code, offset);
    offset = insn.offset + static_cast<Offset>(insn.size);
    if (!first) {
      std::fputs(" ; ", out);
    }
    first = false;
    insn.print(out, bc);
  }
}

} // namespace lama
