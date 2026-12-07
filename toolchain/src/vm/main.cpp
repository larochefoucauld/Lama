// lamai: iterative interpreter for Lama bytecode.

#include "bytecode.hpp"
#include "verifier.hpp"
#include "vm.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

void usage(std::FILE* out) {
  std::fprintf(
      out,
      "Usage: lamai [options] <file.bc>\n"
      "Options:\n"
      "  -h, --help         Show this help message\n"
      "  -t, --trace        Enable execution tracing\n"
#ifdef LAMAI_VERIFY
      "  --verify-only      Verify the bytecode and exit without running it\n"
#ifndef NDEBUG
      "  --frames           Print the frame size of every verified function to stdout\n"
#endif
#endif  // LAMAI_VERIFY
      "  --time             Print the time spent on verification and execution to stderr\n"
  );
}

} // namespace

int main(int argc, char** argv) {
  lama::VM::Options options;
  bool time = false;
#ifdef LAMAI_VERIFY
  bool verify_only = false;
#ifndef NDEBUG
  bool frames = false;
#endif
#endif  // LAMAI_VERIFY
  int i = 1;
  for (; i < argc && argv[i][0] == '-'; ++i) {
    if (!std::strcmp(argv[i], "-h") || !std::strcmp(argv[i], "--help")) {
      usage(stdout);
      return 0;
    } else if (!std::strcmp(argv[i], "-t") || !std::strcmp(argv[i], "--trace")) {
      options.trace = true;
#ifdef LAMAI_VERIFY
    } else if (!std::strcmp(argv[i], "--verify-only")) {
      verify_only = true;
#ifndef NDEBUG
    } else if (!std::strcmp(argv[i], "--frames")) {
      frames = true;
#endif
#endif  // LAMAI_VERIFY
    } else if (!std::strcmp(argv[i], "--time")) {
      time = true;
    } else {
      std::fprintf(stderr, "lamai: unknown option '%s'\n", argv[i]);
      usage(stderr);
      return 1;
    }
  }
  if (i >= argc) {
    std::fprintf(stderr, "lamai: no bytecode file specified\n");
    usage(stderr);
    return 1;
  }

  try {
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point from, Clock::time_point to) {
      return std::chrono::duration<double, std::milli>(to - from).count();
    };

    lama::Bytecode bc = lama::Bytecode::load(argv[i]);
#ifdef LAMAI_VERIFY
    const auto verify_start = Clock::now();
#ifndef NDEBUG
    const auto infos = lama::verify(bc);
#else
    lama::verify(bc);
#endif
    const auto verify_end = Clock::now();
    if (time) {
      std::fprintf(stderr, "lamai: verification: %.3f ms\n", ms(verify_start, verify_end));
    }
#ifndef NDEBUG
    if (frames) {
      for (const lama::FrameInfo& f : infos) {
        std::printf("function 0x%.8x n_locals=%u max_stack=%u\n", f.entry, f.n_locals, f.max_stack);
      }
      std::fflush(stdout);
    }
#endif
    if (verify_only) {
      return 0;
    }
#endif  // LAMAI_VERIFY
    lama::VM vm(bc, options);
    const auto run_start = Clock::now();
    vm.run();
    const auto run_end = Clock::now();
    if (time) {
      std::fflush(stdout);
      std::fprintf(stderr, "lamai: execution: %.3f ms\n", ms(run_start, run_end));
    }
    return 0;
  } catch (const lama::BytecodeError& e) {
    std::fflush(stdout);
    std::fprintf(stderr, "lamai: error: %s\n", e.what());
    return 1;
  }
}
