/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by WangYunlai on 2022/12/08.
//

#pragma once

#include "sql/expr/expression.h"
#include "sql/operator/logical_operator.h"
#include "storage/field/field.h"

/**
 * @brief project 表示投影运算
 * @ingroup LogicalOperator
 * @details 从表中获取数据后，可能需要过滤，投影，连接等等。
 */
class ProjectLogicalOperator : public LogicalOperator
{
public:
  ProjectLogicalOperator(vector<unique_ptr<Expression>> &&expressions);
  virtual ~ProjectLogicalOperator() = default;

  LogicalOperatorType         type() const override { return LogicalOperatorType::PROJECTION; }
  OpType                      get_op_type() const override { return OpType::LOGICALPROJECTION; }
  unique_ptr<LogicalProperty> find_log_prop(const vector<LogicalProperty *> &log_props) override;

  vector<unique_ptr<Expression>>       &expressions() { return expressions_; }
  const vector<unique_ptr<Expression>> &expressions() const { return expressions_; }

  /**
   * @brief 是否是常量查询
   * @details 常量查询指的是没有 FROM 子句的查询，例如 select 1。
   * 这种查询本来就没有数据源，需要输出一行。
   * 而下面这种查询虽然最终也没有数据源，但它的结果应该是 0 行：
   *   select * from t where 1 > 1.5
   * 这里 where 条件恒为假，优化器会把数据源整个去掉。
   * 两种情况在物理算子看来都是"没有孩子"，必须用这个标记区分开，
   * 否则会输出一行取不到字段值的垃圾数据，导致执行报错。
   */
  bool is_constant_select() const { return constant_select_; }
  void set_constant_select(bool flag) { constant_select_ = flag; }

private:
  bool constant_select_ = false;
};
