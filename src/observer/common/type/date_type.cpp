/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "common/type/date_type.h"

#include <stdio.h>

#include "common/log/log.h"
#include "common/value.h"
#include "storage/common/column.h"

namespace {

bool parse_number(const string &text, size_t begin, size_t end, int &value)
{
  if (begin >= end || end > text.size()) {
    return false;
  }

  value = 0;
  for (size_t i = begin; i < end; i++) {
    if (text[i] < '0' || text[i] > '9') {
      return false;
    }
    value = value * 10 + (text[i] - '0');
  }
  return true;
}

}  // namespace

bool DateType::is_leap_year(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

int DateType::days_in_month(int year, int month)
{
  static const int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) {
    return 0;
  }
  if (month == 2 && is_leap_year(year)) {
    return 29;
  }
  return days[month];
}

RC DateType::set_value_from_string(Value &val, const string &data)
{
  const size_t first_dash  = data.find('-');
  const size_t second_dash = first_dash == string::npos ? string::npos : data.find('-', first_dash + 1);
  if (first_dash != 4 || second_dash == string::npos || data.find('-', second_dash + 1) != string::npos) {
    LOG_WARN("invalid date format: %s", data.c_str());
    return RC::INVALID_ARGUMENT;
  }  // 有且仅有2个 '-' 且对年份必须是4位数同时做了限制（年校验）

  const size_t month_len = second_dash - first_dash - 1;
  const size_t day_len   = data.size() - second_dash - 1;
  if (month_len < 1 || month_len > 2 || day_len < 1 || day_len > 2) {
    LOG_WARN("invalid date format: %s", data.c_str());
    return RC::INVALID_ARGUMENT;
  }  // 月日校验，允许长度为1和2

  int year  = 0;
  int month = 0;
  int day   = 0;
  if (!parse_number(data, 0, first_dash, year) || !parse_number(data, first_dash + 1, second_dash, month) ||
      !parse_number(data, second_dash + 1, data.size(), day)) {
    LOG_WARN("invalid date format: %s", data.c_str());
    return RC::INVALID_ARGUMENT;
  }  // 年月日必须是数字

  if (year < 1000 || year > 9999 || month < 1 || month > 12 || day < 1 || day > days_in_month(year, month)) {
    LOG_WARN("invalid date value: %s", data.c_str());
    return RC::INVALID_ARGUMENT;
  }  // 业务规则

  val.set_date(year * 10000 + month * 100 + day);  // 调用 value 类方法 set_date()，直接写入 int_value_（复用整型代码）
  return RC::SUCCESS;
}

RC DateType::set_value_from_str(Value &val, const string &data) const { return set_value_from_string(val, data); }

int DateType::compare(const Value &left, const Value &right) const
{
  ASSERT(left.attr_type() == AttrType::DATES && right.attr_type() == AttrType::DATES,
      "date comparison requires two DATE values");
  if (left.value_.int_value_ < right.value_.int_value_) {
    return -1;
  }
  return left.value_.int_value_ > right.value_.int_value_ ? 1 : 0;
}

int DateType::compare(const Column &left, const Column &right, int left_idx, int right_idx) const
{
  ASSERT(left.attr_type() == AttrType::DATES && right.attr_type() == AttrType::DATES,
      "date column comparison requires two DATE columns");
  const int32_t left_date  = ((int32_t *)left.data())[left_idx];
  const int32_t right_date = ((int32_t *)right.data())[right_idx];
  if (left_date < right_date) {
    return -1;
  }
  return left_date > right_date ? 1 : 0;
}

RC DateType::cast_to(const Value &val, AttrType type, Value &result) const
{
  if (type == AttrType::DATES) {
    result = val;
    return RC::SUCCESS;
  }
  LOG_WARN("unsupported date cast target type: %s", attr_type_to_string(type));
  return RC::SCHEMA_FIELD_TYPE_MISMATCH;  // 目前 DATE 只能转 DATE，不支持转成别的基础类型
}

int DateType::cast_cost(AttrType type) { return type == AttrType::DATES ? 0 : INT32_MAX; }

// 格式化输出
RC DateType::to_string(const Value &val, string &result) const
{
  const int date  = val.value_.int_value_;
  const int year  = date / 10000;
  const int month = (date / 100) % 100;
  const int day   = date % 100;

  char      buffer[11];
  const int len = snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d", year, month, day);
  if (len < 0 || static_cast<size_t>(len) >= sizeof(buffer)) {
    return RC::INTERNAL;
  }
  result.assign(buffer, len);
  return RC::SUCCESS;
}
