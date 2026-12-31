#include "base/result.h"

#include <memory>
#include <string>
#include <type_traits>
#include <utility>

#include <gtest/gtest.h>

namespace {

using mkgl::pkqgo::base::ErrorCode;
using mkgl::pkqgo::base::Result;
using mkgl::pkqgo::base::Status;

static_assert(
    std::is_nothrow_move_constructible_v<Result<std::unique_ptr<int>>>
);
static_assert(
    std::is_nothrow_move_constructible_v<Status>
);

TEST(StatusTest, DefaultsToOk) {
  const Status status;
  EXPECT_TRUE(status.ok());
  EXPECT_EQ(status.code(), ErrorCode::kOk);
  EXPECT_TRUE(status.message().empty());
}

TEST(StatusTest, CarriesError) {
  const Status status(ErrorCode::kNotFound, "missing role");
  EXPECT_FALSE(status.ok());
  EXPECT_EQ(status.code(), ErrorCode::kNotFound);
  EXPECT_EQ(status.message(), "missing role");
}

TEST(StatusTest, OwnsErrorMessage) {
  const Status status(ErrorCode::kNotFound, std::string("temporary"));
  EXPECT_EQ(status.message(), "temporary");
}

TEST(ResultTest, HoldsValue) {
  Result<int> result(42);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(*result, 42);
}

TEST(ResultTest, SupportsMoveOnlyValues) {
  Result<std::unique_ptr<int>> result(std::make_unique<int>(7));
  ASSERT_TRUE(result.ok());
  std::unique_ptr<int> value = std::move(*result);
  ASSERT_NE(value, nullptr);
  EXPECT_EQ(*value, 7);
}

TEST(ResultTest, MovesFromTemporaryResult) {
  auto make_result = [] {
    return Result<std::unique_ptr<int>>(std::make_unique<int>(9));
  };
  std::unique_ptr<int> value = *make_result();
  ASSERT_NE(value, nullptr);
  EXPECT_EQ(*value, 9);
}

TEST(ResultTest, CarriesErrorCodeAndMessage) {
  Result<std::string> result(
      Status(ErrorCode::kUnavailable, "service unavailable")
  );
  ASSERT_FALSE(result.ok());
  EXPECT_FALSE(result.error().ok());
  EXPECT_EQ(result.error().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(result.error().message(), "service unavailable");
}

TEST(ResultTest, OwnsErrorMessage) {
  Result<int> result(Status(ErrorCode::kInternal, std::string("owned")));
  EXPECT_EQ(result.error().message(), "owned");
}

}  // namespace
