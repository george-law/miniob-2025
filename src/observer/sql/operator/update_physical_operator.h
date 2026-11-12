/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of the Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by Wangyunlai on 2021/6/9.
//

#pragma once

#include "sql/operator/physical_operator.h"

class Trx;

/**
 * @brief 物理算子，更新
 * @ingroup PhysicalOperator
 * @details 更新算子会先扫描出所有满足条件的记录，扫描结束之后再逐条更新这些记录。
 * 之所以不在扫描的过程中更新，是因为扫描的时候页面上的记录正在被使用，
 * 直接修改可能会导致扫描出现异常。
 */
class UpdatePhysicalOperator : public PhysicalOperator
{
public:
  UpdatePhysicalOperator(Table *table, const Field &field, const Value &value);

  virtual ~UpdatePhysicalOperator() = default;

  PhysicalOperatorType type() const override { return PhysicalOperatorType::UPDATE; }

  OpType get_op_type() const override { return OpType::UPDATE; }

  RC open(Trx *trx) override;
  RC next() override;
  RC close() override;

  Tuple *current_tuple() override { return nullptr; }

private:
  /**
   * @brief 根据旧记录和要更新的字段，生成一条新的记录
   */
  RC make_new_record(const Record &old_record, Record &new_record);

private:
  Table         *table_ = nullptr;
  Field          field_;
  Value          value_;
  Trx           *trx_   = nullptr;
  vector<Record> records_;
};