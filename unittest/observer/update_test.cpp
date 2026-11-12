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
// Created by dracoluo on 2026/11/12.
//

#include <memory>
#include <string>
#include <vector>

#include "common/lang/filesystem.h"
#include "common/lang/string.h"
#include "session/session.h"
#include "sql/operator/physical_operator.h"
#include "sql/optimizer/logical_plan_generator.h"
#include "sql/optimizer/physical_plan_generator.h"
#include "sql/parser/parse.h"
#include "sql/stmt/stmt.h"
#include "storage/db/db.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"
#include "gtest/gtest.h"

using namespace std;
using namespace common;

static const char *TEST_DB_DIR = "update_test_dir";
static const char *TEST_TABLE  = "t_update";

/**
 * @brief 执行一条sql语句，如果rows不为空，则把查询的结果记录下来
 */
static RC run_sql(Db &db, Trx *trx, const char *sql, vector<string> *rows = nullptr)
{
  ParsedSqlResult result;
  RC              rc = parse(sql, &result);
  if (rc != RC::SUCCESS) {
    return rc;
  }
  if (result.sql_nodes().size() != 1) {
    return RC::INTERNAL;
  }

  Stmt *stmt = nullptr;
  rc         = Stmt::create_stmt(&db, *result.sql_nodes().front(), stmt);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  unique_ptr<LogicalOperator> logical_oper;
  LogicalPlanGenerator       logical_generator;
  rc = logical_generator.create(stmt, logical_oper);
  delete stmt;
  if (rc != RC::SUCCESS) {
    return rc;
  }

  unique_ptr<PhysicalOperator> physical_oper;
  PhysicalPlanGenerator        physical_generator;
  rc = physical_generator.create(*logical_oper, physical_oper, &Session::default_session());
  if (rc != RC::SUCCESS) {
    return rc;
  }

  rc = physical_oper->open(trx);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  while (OB_SUCC(rc = physical_oper->next())) {
    Tuple *tuple = physical_oper->current_tuple();
    if (nullptr != tuple && nullptr != rows) {
      rows->push_back(tuple->to_string());
    }
  }
  if (RC::RECORD_EOF == rc) {
    rc = RC::SUCCESS;
  }

  physical_oper->close();
  return rc;
}

class UpdateTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    error_code ec;
    filesystem::remove_all(TEST_DB_DIR, ec);
    ASSERT_TRUE(filesystem::create_directories(TEST_DB_DIR, ec));

    ASSERT_EQ(RC::SUCCESS, db.init("update_test_db", TEST_DB_DIR, "vacuous", "vacuous", "heap"));

    vector<AttrInfoSqlNode> attributes;
    AttrInfoSqlNode        id_attr;
    id_attr.name   = "id";
    id_attr.type   = AttrType::INTS;
    id_attr.length = 4;
    attributes.push_back(id_attr);

    AttrInfoSqlNode name_attr;
    name_attr.name   = "t_name";
    name_attr.type   = AttrType::CHARS;
    name_attr.length = 4;
    attributes.push_back(name_attr);

    AttrInfoSqlNode col1_attr;
    col1_attr.name   = "col1";
    col1_attr.type   = AttrType::INTS;
    col1_attr.length = 4;
    attributes.push_back(col1_attr);

    AttrInfoSqlNode col2_attr;
    col2_attr.name   = "col2";
    col2_attr.type   = AttrType::INTS;
    col2_attr.length = 4;
    attributes.push_back(col2_attr);

    ASSERT_EQ(RC::SUCCESS, db.create_table(TEST_TABLE, attributes, {}));

    Table            *table     = db.find_table(TEST_TABLE);
    ASSERT_NE(nullptr, table);
    const FieldMeta *field_meta = table->table_meta().field("id");
    ASSERT_NE(nullptr, field_meta);

    trx = db.trx_kit().create_trx(db.log_handler());
    ASSERT_NE(nullptr, trx);
    ASSERT_EQ(RC::SUCCESS, table->create_index(trx, field_meta, "idx_id"));

    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_update values(1, 'N1', 1, 1);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_update values(2, 'N2', 1, 1);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_update values(3, 'N3', 2, 1);"));
  }

  void TearDown() override
  {
    if (nullptr != trx) {
      db.trx_kit().destroy_trx(trx);
      trx = nullptr;
    }
    error_code ec;
    filesystem::remove_all(TEST_DB_DIR, ec);
  }

  Db   db;
  Trx *trx = nullptr;
};

TEST_F(UpdateTest, update_one_row)
{
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "update t_update set t_name='N01' where id=1;"));

  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_update where id=1;", &rows));
  ASSERT_EQ(1, rows.size());
  EXPECT_EQ("1, N01, 1, 1", rows[0]);
}

TEST_F(UpdateTest, update_rows)
{
  // 更新多行
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "update t_update set col2=0 where col1=1;"));

  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_update;", &rows));
  ASSERT_EQ(3, rows.size());
  EXPECT_EQ("1, N1, 1, 0", rows[0]);
  EXPECT_EQ("2, N2, 1, 0", rows[1]);
  EXPECT_EQ("3, N3, 2, 1", rows[2]);
}

TEST_F(UpdateTest, update_without_condition)
{
  // 没有条件，更新所有的行
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "update t_update set col1=0;"));

  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_update;", &rows));
  ASSERT_EQ(3, rows.size());
  EXPECT_EQ("1, N1, 0, 1", rows[0]);
  EXPECT_EQ("2, N2, 0, 1", rows[1]);
  EXPECT_EQ("3, N3, 0, 1", rows[2]);
}

TEST_F(UpdateTest, update_with_conditions)
{
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "update t_update set t_name='N02' where col1=1 and col2=1;"));

  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_update;", &rows));
  ASSERT_EQ(3, rows.size());
  EXPECT_EQ("1, N02, 1, 1", rows[0]);
  EXPECT_EQ("2, N02, 1, 1", rows[1]);
  EXPECT_EQ("3, N3, 2, 1", rows[2]);
}

TEST_F(UpdateTest, update_index_column)
{
  // 更新索引字段，索引也需要同步更新
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "update t_update set id=4 where t_name='N3';"));

  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_update where id=4;", &rows));
  ASSERT_EQ(1, rows.size());
  EXPECT_EQ("4, N3, 2, 1", rows[0]);

  // 老的索引项应该已经被删除
  rows.clear();
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_update where id=3;", &rows));
  EXPECT_EQ(0, rows.size());
}

TEST_F(UpdateTest, update_in_vain)
{
  // 没有匹配的数据，更新不会失败，但是也不会修改任何数据
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "update t_update set t_name='N01' where id=100;"));

  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_update;", &rows));
  ASSERT_EQ(3, rows.size());
  EXPECT_EQ("1, N1, 1, 1", rows[0]);
  EXPECT_EQ("2, N2, 1, 1", rows[1]);
  EXPECT_EQ("3, N3, 2, 1", rows[2]);
}

TEST_F(UpdateTest, update_invalid_statements)
{
  // 表不存在
  EXPECT_EQ(RC::SCHEMA_TABLE_NOT_EXIST, run_sql(db, trx, "update t_not_exist set t_name='N01' where id=1;"));

  // 字段不存在
  EXPECT_EQ(RC::SCHEMA_FIELD_NOT_EXIST, run_sql(db, trx, "update t_update set t_name_false='N01' where id=1;"));

  // 条件中的字段不存在
  EXPECT_EQ(RC::SCHEMA_FIELD_NOT_EXIST, run_sql(db, trx, "update t_update set t_name='N01' where id_false=1;"));

  // 值的类型与字段的类型不匹配
  EXPECT_EQ(RC::SCHEMA_FIELD_TYPE_MISMATCH, run_sql(db, trx, "update t_update set col1='N01' where id=1;"));
}

int main(int argc, char **argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}