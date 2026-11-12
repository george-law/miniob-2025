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
// Created by Wangyunlai on 2022/5/22.
//

#include "sql/stmt/update_stmt.h"

#include "common/log/log.h"
#include "sql/stmt/filter_stmt.h"
#include "storage/db/db.h"
#include "storage/table/table.h"

UpdateStmt::UpdateStmt(Table *table, const Field &field, const Value &value, FilterStmt *filter_stmt)
    : table_(table), field_(field), value_(value), filter_stmt_(filter_stmt)
{}

UpdateStmt::~UpdateStmt()
{
  if (nullptr != filter_stmt_) {
    delete filter_stmt_;
    filter_stmt_ = nullptr;
  }
}

RC UpdateStmt::create(Db *db, const UpdateSqlNode &update_sql, Stmt *&stmt)
{
  stmt = nullptr;

  const char *table_name = update_sql.relation_name.c_str();
  if (nullptr == db || nullptr == table_name) {
    LOG_WARN("invalid argument. db=%p, table_name=%p", db, table_name);
    return RC::INVALID_ARGUMENT;
  }

  // check whether the table exists
  Table *table = db->find_table(table_name);
  if (nullptr == table) {
    LOG_WARN("no such table. db=%s, table_name=%s", db->name(), table_name);
    return RC::SCHEMA_TABLE_NOT_EXIST;
  }

  // find the field which will be updated
  const TableMeta &table_meta = table->table_meta();
  const FieldMeta *field_meta = table_meta.field(update_sql.attribute_name.c_str());
  if (nullptr == field_meta) {
    LOG_WARN("no such field. table=%s, field_name=%s", table_name, update_sql.attribute_name.c_str());
    return RC::SCHEMA_FIELD_NOT_EXIST;
  }

  // the fields used by transaction are invisible, they can not be updated
  if (field_meta->field_id() < 0) {
    LOG_WARN("cannot update the system field. table=%s, field_name=%s", table_name, update_sql.attribute_name.c_str());
    return RC::SCHEMA_FIELD_NOT_EXIST;
  }

  // The type check of the assignment is stricter than the one of the comparison:
  // a string can not be assigned to a numeric field.
  // When comparing, the string is converted to a number following the rule of MySQL,
  // but when assigning, it is an error. (see CharType::cast_to)
  if (update_sql.value.attr_type() == AttrType::CHARS &&
      (field_meta->type() == AttrType::INTS || field_meta->type() == AttrType::FLOATS)) {
    LOG_WARN("cannot assign a string to a numeric field. table=%s, field=%s, value=%s",
        table_name,
        update_sql.attribute_name.c_str(),
        update_sql.value.to_string().c_str());
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }

  // check whether the value can be converted to the type of the field
  Value value;
  if (field_meta->type() != update_sql.value.attr_type()) {
    RC rc = Value::cast_to(update_sql.value, field_meta->type(), value);
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to cast value. table=%s, field=%s, value=%s, rc=%s",
          table_name,
          update_sql.attribute_name.c_str(),
          update_sql.value.to_string().c_str(),
          strrc(rc));
      return RC::SCHEMA_FIELD_TYPE_MISMATCH;
    }
  } else {
    value = update_sql.value;
  }

  // create the filter statement which is used to filter the records to be updated
  unordered_map<string, Table *> table_map;
  table_map.insert(pair<string, Table *>(string(table_name), table));

  FilterStmt *filter_stmt = nullptr;
  RC          rc          = FilterStmt::create(
      db, table, &table_map, update_sql.conditions.data(), static_cast<int>(update_sql.conditions.size()), filter_stmt);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to create filter statement. rc=%d:%s", rc, strrc(rc));
    return rc;
  }

  // everything alright
  stmt = new UpdateStmt(table, Field(table, field_meta), value, filter_stmt);
  return RC::SUCCESS;
}