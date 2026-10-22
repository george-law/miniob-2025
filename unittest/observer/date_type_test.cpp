/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "common/value.h"
#include "gtest/gtest.h"

namespace {

RC parse_date(const char *text, Value &value)
{
  Value string_value(text);
  return Value::cast_to(string_value, AttrType::DATES, value);
}

}  // namespace

TEST(DateTypeTest, ParsesValidDates)
{
  const char *valid_dates[] = {"2020-01-21", "2020-1-01", "2020-01-1", "2016-2-29", "2000-02-29", "1970-1-1",
      "1969-12-31", "2038-1-19", "2040-12-31", "9999-12-31", "1000-01-01"};

  for (const char *text : valid_dates) {
    Value value;
    ASSERT_EQ(RC::SUCCESS, parse_date(text, value)) << text;
    EXPECT_EQ(AttrType::DATES, value.attr_type()) << text;
  }
}

TEST(DateTypeTest, FormatsDatesCanonically)
{
  Value value;
  ASSERT_EQ(RC::SUCCESS, parse_date("2020-1-1", value));
  EXPECT_EQ("2020-01-01", value.to_string());

  ASSERT_EQ(RC::SUCCESS, parse_date("2040-12-31", value));
  EXPECT_EQ("2040-12-31", value.to_string());
}

TEST(DateTypeTest, RejectsInvalidDates)
{
  const char *invalid_dates[] = {"2017-2-29", "1900-2-29", "2100-2-29", "2017-21-29", "2017-12-32",
      "2017-11-31", "2017-13-01", "2017-0-01", "2017-01-0", "999-01-01", "10000-01-01", "2020-01",
      "2020-01-01-01", "2020-001-01", "2020-01-001", "2020--01", "2020-01-", "abc", ""};

  for (const char *text : invalid_dates) {
    Value value;
    EXPECT_NE(RC::SUCCESS, parse_date(text, value)) << text;
  }
}

TEST(DateTypeTest, ComparesChronologically)
{
  Value early;
  Value late;
  ASSERT_EQ(RC::SUCCESS, parse_date("1969-12-31", early));
  ASSERT_EQ(RC::SUCCESS, parse_date("2040-01-01", late));

  EXPECT_LT(early.compare(late), 0);
  EXPECT_GT(late.compare(early), 0);
  EXPECT_EQ(0, early.compare(early));
}

TEST(DateTypeTest, SupportsCopyAndRawData)
{
  Value original;
  ASSERT_EQ(RC::SUCCESS, parse_date("2040-02-29", original));

  Value copied(original);
  EXPECT_EQ(AttrType::DATES, copied.attr_type());
  EXPECT_EQ(original.get_date(), copied.get_date());
  EXPECT_EQ(std::string(original.data(), original.length()), std::string(copied.data(), copied.length()));
}
