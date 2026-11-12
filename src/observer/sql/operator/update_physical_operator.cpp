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

#include "sql/operator/update_physical_operator.h"

#include "common/log/log.h"
#include "sql/expr/tuple.h"
#include "storage/record/record.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"

#include <algorithm>
#include <cstring>

UpdatePhysicalOperator::UpdatePhysicalOperator(Table *table, const Field &field, const Value &value)
    : table_(table), field_(field), value_(value)
{}

RC UpdatePhysicalOperator::open(Trx *trx)
{
  trx_ = trx;

  if (children_.empty()) {
    return RC::SUCCESS;
  }

  unique_ptr<PhysicalOperator> &child = children_[0];

  RC rc = child->open(trx);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to open child operator: %s", strrc(rc));
    return rc;
  }

  // 先收集所有满足条件的记录，扫描结束之后再更新
  while (OB_SUCC(rc = child->next())) {
    Tuple *tuple = child->current_tuple();
    if (nullptr == tuple) {
      LOG_WARN("failed to get current record: %s", strrc(rc));
      return rc;
    }

    RowTuple *row_tuple = static_cast<RowTuple *>(tuple);
    Record   &record    = row_tuple->record();

    // 这里需要把记录的数据复制出来，因为扫描结束之后，记录所在的页面可能会被回收
    Record copied_record;
    rc = copied_record.copy_data(record.data(), record.len());
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to copy record: %s", strrc(rc));
      return rc;
    }
    copied_record.set_rid(record.rid());
    records_.emplace_back(std::move(copied_record));
  }

  child->close();

  // 更新记录
  for (Record &record : records_) {
    Record new_record;
    rc = make_new_record(record, new_record);
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to make new record: %s", strrc(rc));
      return rc;
    }

    rc = trx_->update_record(table_, record, new_record);
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to update record: %s", strrc(rc));
      return rc;
    }
  }

  return RC::SUCCESS;
}

RC UpdatePhysicalOperator::make_new_record(const Record &old_record, Record &new_record)
{
  const TableMeta &table_meta  = table_->table_meta();
  const FieldMeta *field_meta  = field_.meta();
  const int        record_size = table_meta.record_size();

  RC rc = new_record.new_record(record_size);
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to create new record: %s", strrc(rc));
    return rc;
  }
  memset(new_record.data(), 0, record_size);

  // 除了要更新的字段，其它字段的值都保持不变
  const int copy_len = std::min(old_record.len(), record_size);
  memcpy(new_record.data(), old_record.data(), copy_len);
  new_record.set_rid(old_record.rid());

  // 设置要更新的字段的值
  memset(new_record.data() + field_meta->offset(), 0, field_meta->len());
  rc = table_->set_value_to_record(new_record.data(), value_, field_meta);
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to set value to record: %s", strrc(rc));
    return rc;
  }

  return RC::SUCCESS;
}

RC UpdatePhysicalOperator::next() { return RC::RECORD_EOF; }

RC UpdatePhysicalOperator::close() { return RC::SUCCESS; }