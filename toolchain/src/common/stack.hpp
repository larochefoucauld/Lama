#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace lama {

constexpr std::size_t StackBytes = std::size_t{64} << 20;

// The stack shared between interpreter and verifier
alignas(std::int64_t) inline std::uint8_t Stack[StackBytes];

template <typename T, std::size_t from, std::size_t size>
std::span<T> stack_view() {
  static_assert(
      alignof(T) <= alignof(std::int64_t) && from % alignof(T) == 0 && size % sizeof(T) == 0 && from + size <= StackBytes
  );
  return {reinterpret_cast<T*>(Stack + from), size / sizeof(T)};
}

template <typename T>
class StackView {
public:
  StackView() = default;

  explicit StackView(std::span<T> region)
      : region_(region) {}

  StackView(const StackView&) = delete;
  StackView& operator=(const StackView&) = delete;

  ~StackView() {
    if (touched_ != 0) {
      // Clear touched memory for reuse
      std::memset(region_.data(), 0, touched_ * sizeof(T));
    }
  }

  std::size_t size() const {
    return size_;
  }

  bool empty() const {
    return size_ == 0;
  }

  bool full() const {
    return size_ == region_.size();
  }

  void clear() {
    size_ = 0;
  }

  bool try_push(const T& value) {
    if (full()) {
      return false;
    }
    region_[size_++] = value;
    if (size_ > touched_) {
      touched_ = size_;
    }
    return true;
  }

  void pop() {
    assert(!empty());
    --size_;
  }

  T& peek() {
    return region_[size_ - 1];
  }

  const T& peek() const {
    return region_[size_ - 1];
  }

private:
  std::span<T> region_;
  std::size_t size_ = 0;
  std::size_t touched_ = 0;
};

} // namespace lama
