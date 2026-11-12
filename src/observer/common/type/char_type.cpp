/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "common/lang/comparator.h"
#include "common/log/log.h"
#include "common/type/char_type.h"
#include "common/type/date_type.h"
#include "common/value.h"

int CharType::compare(const Value &left, const Value &right) const
{
  ASSERT(left.attr_type() == AttrType::CHARS && right.attr_type() == AttrType::CHARS, "invalid type");
  return common::compare_string(
      (void *)left.value_.pointer_value_, left.length_, (void *)right.value_.pointer_value_, right.length_);
}

RC CharType::set_value_from_str(Value &val, const string &data) const
{
  val.set_string(data.c_str());
  return RC::SUCCESS;
}

// 在 parsing 阶段，date 类型数据会被认作是 Value(char) 型，因此需要在 resolving 阶段转换为 date
RC CharType::cast_to(const Value &val, AttrType type, Value &result) const
{
  switch (type) {
    case AttrType::DATES: {  // add for date
      if (val.value_.pointer_value_ == nullptr) {
        return RC::INVALID_ARGUMENT;
      }
      const string date_string(val.value_.pointer_value_, val.length_);
      return DateType::set_value_from_string(result, date_string);  // 交给 datetype 处理
    }
    case AttrType::INTS: {
      // 与 MySQL 行为一致：'16a' 按 16 参与数值比较，'abc' 按 0 处理
      result.set_int(val.get_int());
      return RC::SUCCESS;
    }
    case AttrType::FLOATS: {
      result.set_float(val.get_float());
      return RC::SUCCESS;
    }
    default: return RC::UNIMPLEMENTED;
  }
  return RC::SUCCESS;
}

int CharType::cast_cost(AttrType type)
{
  if (type == AttrType::CHARS) {
    return 0;
  }
  if (type == AttrType::DATES) {  // 字符串转日期是可以转的，成本低
    return 1;
  }
  if (type == AttrType::INTS || type == AttrType::FLOATS) {
    // 字符串和数字比较时，按 MySQL 的规则把字符串转成数字
    return 1;
  }
  return INT32_MAX;
}

RC CharType::to_string(const Value &val, string &result) const
{
  stringstream ss;
  ss << val.value_.pointer_value_;
  result = ss.str();
  return RC::SUCCESS;
}
