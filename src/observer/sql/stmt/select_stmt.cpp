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
// Created by Wangyunlai on 2022/6/6.
//

#include "sql/stmt/select_stmt.h"
#include "common/lang/string.h"
#include "common/log/log.h"
#include "sql/stmt/filter_stmt.h"
#include "storage/db/db.h"
#include "storage/table/table.h"
#include "sql/parser/expression_binder.h"

using namespace std;
using namespace common;

SelectStmt::~SelectStmt()
{
  if (nullptr != filter_stmt_) {
    delete filter_stmt_;
    filter_stmt_ = nullptr;
  }

  for (FilterStmt *join_filter : join_filter_stmts_) {
    delete join_filter;
  }
  join_filter_stmts_.clear();

  for (FilterStmt *table_filter : table_filter_stmts_) {
    delete table_filter;
  }
  table_filter_stmts_.clear();
}

RC SelectStmt::create(Db *db, SelectSqlNode &select_sql, Stmt *&stmt)
{
  if (nullptr == db) {
    LOG_WARN("invalid argument. db is null");
    return RC::INVALID_ARGUMENT;
  }

  BinderContext binder_context;

  // collect tables in `from` statement
  vector<Table *>                tables;
  unordered_map<string, Table *> table_map;
  for (size_t i = 0; i < select_sql.relations.size(); i++) {
    const string &table_name = select_sql.relations[i].relation_name;
    if (table_name.empty()) {
      LOG_WARN("invalid argument. relation name is empty. index=%d", i);
      return RC::INVALID_ARGUMENT;
    }

    Table *table = db->find_table(table_name.c_str());
    if (nullptr == table) {
      LOG_WARN("no such table. db=%s, table_name=%s", db->name(), table_name.c_str());
      return RC::SCHEMA_TABLE_NOT_EXIST;
    }

    binder_context.add_table(table);
    tables.push_back(table);
    table_map.insert({table_name, table});
  }

  // 为每个 join 的右表建立独立的 ON 过滤条件。
  // relations[0] 是第一个表，没有 ON；relations[i] 对应第 i 层 join。
  vector<FilterStmt *> join_filter_stmts(select_sql.relations.size(), nullptr);
  vector<FilterStmt *> table_filter_stmts(tables.size(), nullptr);
  auto cleanup_filters = [&]() {
    for (FilterStmt *filter : join_filter_stmts) {
      delete filter;
    }
    join_filter_stmts.clear();
    for (FilterStmt *filter : table_filter_stmts) {
      delete filter;
    }
    table_filter_stmts.clear();
  };

  // 把 WHERE 中只引用一张表的条件下推到对应 TableGet，避免大 join 时最后才过滤。
  vector<ConditionSqlNode>         where_conditions;
  vector<vector<ConditionSqlNode>> table_conditions(tables.size());
  for (const ConditionSqlNode &condition : select_sql.conditions) {
    Table *condition_table  = nullptr;
    bool   multiple_tables  = false;

    auto consider_attr = [&](int is_attr, const RelAttrSqlNode &attr) {
      if (!is_attr) {
        return;
      }

      Table *table = nullptr;
      if (common::is_blank(attr.relation_name.c_str())) {
        if (tables.size() == 1) {
          table = tables[0];
        } else {
          multiple_tables = true;
          return;
        }
      } else {
        auto iter = table_map.find(attr.relation_name);
        if (iter == table_map.end()) {
          multiple_tables = true;
          return;
        }
        table = iter->second;
      }

      if (condition_table != nullptr && condition_table != table) {
        multiple_tables = true;
      } else {
        condition_table = table;
      }
    };

    consider_attr(condition.left_is_attr, condition.left_attr);
    consider_attr(condition.right_is_attr, condition.right_attr);

    if (!multiple_tables && condition_table != nullptr) {
      size_t index = 0;
      for (; index < tables.size(); index++) {
        if (tables[index] == condition_table) {
          break;
        }
      }
      if (index < tables.size()) {
        table_conditions[index].push_back(condition);
      } else {
        where_conditions.push_back(condition);
      }
    } else {
      where_conditions.push_back(condition);
    }
  }

  for (size_t i = 0; i < tables.size(); i++) {
    if (table_conditions[i].empty()) {
      continue;
    }

    FilterStmt *table_filter = nullptr;
    RC          rc           = FilterStmt::create(db,
        tables[i],
        &table_map,
        table_conditions[i].data(),
        static_cast<int>(table_conditions[i].size()),
        table_filter);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create table filter statement. index=%d, rc=%s", static_cast<int>(i), strrc(rc));
      cleanup_filters();
      return rc;
    }
    table_filter_stmts[i] = table_filter;
  }

  // 为每个 join 的右表建立独立的 ON 过滤条件。
  // relations[0] 是第一个表，没有 ON；relations[i] 对应第 i 层 join。
  for (size_t i = 1; i < select_sql.relations.size(); i++) {
    const vector<ConditionSqlNode> &join_conditions = select_sql.relations[i].conditions;
    if (join_conditions.empty()) {
      continue;
    }

    FilterStmt *join_filter = nullptr;
    RC          rc          = FilterStmt::create(db,
        nullptr, /* default_table：多表 ON 条件必须写表名 */
        &table_map,
        join_conditions.data(),
        static_cast<int>(join_conditions.size()),
        join_filter);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create join filter statement. index=%d, rc=%s", static_cast<int>(i), strrc(rc));
      cleanup_filters();
      return rc;
    }
    join_filter_stmts[i] = join_filter;
  }

  // collect query fields in `select` statement
  vector<unique_ptr<Expression>> bound_expressions;
  ExpressionBinder expression_binder(binder_context);
  
  for (unique_ptr<Expression> &expression : select_sql.expressions) {
    RC rc = expression_binder.bind_expression(expression, bound_expressions);
    if (OB_FAIL(rc)) {
      LOG_INFO("bind expression failed. rc=%s", strrc(rc));
      cleanup_filters();
      return rc;
    }
  }

  vector<unique_ptr<Expression>> group_by_expressions;
  for (unique_ptr<Expression> &expression : select_sql.group_by) {
    RC rc = expression_binder.bind_expression(expression, group_by_expressions);
    if (OB_FAIL(rc)) {
      LOG_INFO("bind expression failed. rc=%s", strrc(rc));
      cleanup_filters();
      return rc;
    }
  }

  Table *default_table = nullptr;
  if (tables.size() == 1) {
    default_table = tables[0];
  }

  // create filter statement in `where` statement
  FilterStmt *filter_stmt = nullptr;
  RC          rc          = FilterStmt::create(db,
      default_table,
      &table_map,
      where_conditions.data(),
      static_cast<int>(where_conditions.size()),
      filter_stmt);
  if (rc != RC::SUCCESS) {
    LOG_WARN("cannot construct filter stmt");
    cleanup_filters();
    return rc;
  }

  // everything alright
  SelectStmt *select_stmt = new SelectStmt();

  select_stmt->tables_.swap(tables);
  select_stmt->query_expressions_.swap(bound_expressions);
  select_stmt->filter_stmt_ = filter_stmt;
  select_stmt->join_filter_stmts_.swap(join_filter_stmts);
  select_stmt->table_filter_stmts_.swap(table_filter_stmts);
  select_stmt->group_by_.swap(group_by_expressions);
  stmt                      = select_stmt;
  return RC::SUCCESS;
}
