/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#include "common/lang/string.h"
#include "common/log/log.h"
#include "common/type/data_type.h"
#include "common/value.h"

/**
 * @brief 向量类型
 * @ingroup DataType
 * @details 向量由若干个 4 字节单精度浮点数组成。VECTOR 之间只支持相等比较，
 * 不支持大小比较；也不能与其他类型比较。
 */
class VectorType : public DataType
{
public:
  /// 向量最大维度，与 MySQL VECTOR 类型保持一致
  static constexpr int MAX_VECTOR_DIM = 16383;
  /// 声明 `VECTOR`（不带括号）时的默认维度
  static constexpr int DEFAULT_VECTOR_DIM = 2048;

public:
  VectorType() : DataType(AttrType::VECTORS) {}
  virtual ~VectorType() {}

  int compare(const Value &left, const Value &right) const override
  {
    if (left.attr_type() != AttrType::VECTORS || right.attr_type() != AttrType::VECTORS) {
      return INT32_MAX;
    }

    const int dim = left.get_vector_dim();
    if (dim != right.get_vector_dim()) {
      return INT32_MAX;
    }

    const float *left_data  = left.get_vector();
    const float *right_data = right.get_vector();
    if (left_data == nullptr || right_data == nullptr) {
      return (left_data == right_data) ? 0 : INT32_MAX;
    }

    for (int i = 0; i < dim; i++) {
      if (left_data[i] != right_data[i]) {
        // 向量不支持大小比较，返回 INT32_MAX 表示无法比较
        return INT32_MAX;
      }
    }
    return 0;
  }

  RC cast_to(const Value &val, AttrType type, Value &result) const override
  {
    if (type == AttrType::VECTORS) {
      result = val;
      return RC::SUCCESS;
    }
    LOG_WARN("unsupported vector cast target type: %s", attr_type_to_string(type));
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }

  int cast_cost(AttrType type) override { return type == AttrType::VECTORS ? 0 : INT32_MAX; }

  /**
   * @brief 计算两个向量之间的距离
   * @param distance_type COSINE / EUCLIDEAN / DOT
   */
  static RC distance(const Value &left, const Value &right, const string &distance_type, Value &result)
  {
    if (left.attr_type() != AttrType::VECTORS || right.attr_type() != AttrType::VECTORS) {
      LOG_WARN("DISTANCE requires two vectors");
      return RC::INVALID_ARGUMENT;
    }

    const int dim = left.get_vector_dim();
    if (dim <= 0 || dim != right.get_vector_dim()) {
      LOG_WARN("vector dimensions are not equal. left=%d, right=%d", dim, right.get_vector_dim());
      return RC::INVALID_ARGUMENT;
    }

    const float *left_data  = left.get_vector();
    const float *right_data = right.get_vector();
    if (left_data == nullptr || right_data == nullptr) {
      return RC::INVALID_ARGUMENT;
    }

    double dot         = 0.0;
    double left_norm   = 0.0;
    double right_norm  = 0.0;
    double square_diff = 0.0;
    for (int i = 0; i < dim; i++) {
      const double left_value  = left_data[i];
      const double right_value = right_data[i];
      dot += left_value * right_value;
      left_norm += left_value * left_value;
      right_norm += right_value * right_value;
      const double diff = left_value - right_value;
      square_diff += diff * diff;
    }

    if (distance_type == "EUCLIDEAN") {
      result.set_float(static_cast<float>(std::sqrt(square_diff)));
    } else if (distance_type == "COSINE") {
      const double norm = std::sqrt(left_norm) * std::sqrt(right_norm);
      // 零向量的余弦距离没有定义，这里约定为 0，避免除零
      result.set_float(norm == 0.0 ? 0.0f : static_cast<float>(1.0 - dot / norm));
    } else if (distance_type == "DOT") {
      result.set_float(static_cast<float>(dot));
    } else {
      LOG_WARN("unsupported distance type: %s", distance_type.c_str());
      return RC::INVALID_ARGUMENT;
    }

    return RC::SUCCESS;
  }

  /**
   * @brief 解析形如 `[1, 2, 3]` 的字符串为向量
   * @details 支持十进制和科学计数法，允许数字前后、方括号内外存在空白字符。
   */
  RC set_value_from_str(Value &val, const string &data) const override
  {
    const string text = trim(data);
    if (text.size() < 2 || text.front() != '[' || text.back() != ']') {
      LOG_WARN("invalid vector format: %s", data.c_str());
      return RC::INVALID_ARGUMENT;
    }

    const string body = text.substr(1, text.size() - 2);
    vector<float> values;
    size_t        begin = 0;
    while (true) {
      const size_t comma = body.find(',', begin);
      const string token =
          trim(comma == string::npos ? body.substr(begin) : body.substr(begin, comma - begin));
      if (token.empty()) {
        LOG_WARN("invalid vector format, empty element: %s", data.c_str());
        return RC::INVALID_ARGUMENT;
      }

      char       *end   = nullptr;
      const float value = std::strtof(token.c_str(), &end);
      if (end == token.c_str() || *end != '\0' || !std::isfinite(value)) {
        LOG_WARN("invalid vector element: %s", token.c_str());
        return RC::INVALID_ARGUMENT;
      }
      values.push_back(value);

      if (static_cast<int>(values.size()) > MAX_VECTOR_DIM) {
        LOG_WARN("vector dimension exceeds the maximum: %d", MAX_VECTOR_DIM);
        return RC::INVALID_ARGUMENT;
      }

      if (comma == string::npos) {
        break;
      }
      begin = comma + 1;
    }

    if (values.empty()) {
      LOG_WARN("vector cannot be empty: %s", data.c_str());
      return RC::INVALID_ARGUMENT;
    }

    val.set_vector(values.data(), static_cast<int>(values.size()));
    return RC::SUCCESS;
  }

  /**
   * @brief 输出形如 `[3.07000e+00,-1.24000e+00]` 的字符串
   */
  RC to_string(const Value &val, string &result) const override
  {
    if (val.attr_type() != AttrType::VECTORS) {
      LOG_WARN("value type is not VECTORS. type=%s", attr_type_to_string(val.attr_type()));
      return RC::SCHEMA_FIELD_TYPE_MISMATCH;
    }

    const float *data = val.get_vector();
    const int    dim  = val.get_vector_dim();
    if (data == nullptr || dim <= 0) {
      result = "[]";
      return RC::SUCCESS;
    }

    string text = "[";
    for (int i = 0; i < dim; i++) {
      char buffer[32];
      std::snprintf(buffer, sizeof(buffer), "%.5e", data[i]);
      if (i != 0) {
        text.push_back(',');
      }
      text.append(buffer);
    }
    text.push_back(']');

    result = std::move(text);
    return RC::SUCCESS;
  }

private:
  static string trim(const string &text)
  {
    const size_t begin = text.find_first_not_of(" \t\n\r\f\v");
    if (begin == string::npos) {
      return "";
    }
    const size_t end = text.find_last_not_of(" \t\n\r\f\v");
    return text.substr(begin, end - begin + 1);
  }
};
