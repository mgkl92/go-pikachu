#ifndef PKQGO_SERVER_SRC_BASE_RESULT_H_
#define PKQGO_SERVER_SRC_BASE_RESULT_H_

#include <cstddef>
#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace mkgl::pkqgo::base {

enum class ErrorCode {
  kOk = 0,
  kInvalidArgument,
  kNotFound,
  kAlreadyExists,
  kPermissionDenied,
  kUnavailable,
  kInternal,
};

class Status {
public:
  Status() = default;

  explicit Status(
      ErrorCode code,
      std::string message = {}
  ) : code_(code), message_(std::move(message)) {}

  bool ok() const noexcept {
    return code_ == ErrorCode::kOk;
  }
  ErrorCode code() const noexcept {
    return code_;
  }
  std::string_view message() const noexcept {
    return message_;
  }

private:
  ErrorCode code_ = ErrorCode::kOk;
  std::string message_;
};

template <typename T>
class Result {
public:
  explicit Result(
      T value
  )
    requires(!std::is_same_v<T, Status>)
      : storage_(std::in_place_index<kValueIndex>, std::move(value)) {}

  explicit Result(
      Status error
  ) : storage_(std::in_place_index<kErrorIndex>, std::move(error)) {
    if (Access<kErrorIndex, Status>(storage_).ok()) {
      std::abort();
    }
  }

  bool ok() const noexcept {
    return storage_.index() == kValueIndex;
  }

  T& operator*() & noexcept {
    return Access<kValueIndex, T>(storage_);
  }
  const T& operator*() const& noexcept {
    return Access<kValueIndex, T>(storage_);
  }
  T&& operator*() && noexcept {
    return std::move(Access<kValueIndex, T>(storage_));
  }

  const Status& error() const noexcept {
    return Access<kErrorIndex, Status>(storage_);
  }

private:
  static constexpr std::size_t kValueIndex = 0;
  static constexpr std::size_t kErrorIndex = 1;

  // Precondition: storage holds Alternative; misuse is an internal bug.
  template <std::size_t Index, typename Alternative>
  static Alternative& Access(
      std::variant<T, Status>& storage
  ) noexcept {
    Alternative* value = std::get_if<Index>(&storage);
    if (value == nullptr) {
      std::abort();
    }
    return *value;
  }

  template <std::size_t Index, typename Alternative>
  static const Alternative& Access(
      const std::variant<T, Status>& storage
  ) noexcept {
    const Alternative* value = std::get_if<Index>(&storage);
    if (value == nullptr) {
      std::abort();
    }
    return *value;
  }

  std::variant<T, Status> storage_;
};

}  // namespace mkgl::pkqgo::base

#endif  // PKQGO_SERVER_SRC_BASE_RESULT_H_
