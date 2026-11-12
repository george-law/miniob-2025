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

static const char *TEST_DB_DIR = "join_test_dir";
static const char *TEST_TABLE1 = "t_join_1";
static const char *TEST_TABLE2 = "t_join_2";
static const char *TEST_TABLE3 = "t_join_3";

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

class JoinTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    error_code ec;
    filesystem::remove_all(TEST_DB_DIR, ec);
    ASSERT_TRUE(filesystem::create_directories(TEST_DB_DIR, ec));

    ASSERT_EQ(RC::SUCCESS, db.init("join_test_db", TEST_DB_DIR, "vacuous", "vacuous", "heap"));

    vector<AttrInfoSqlNode> attributes;
    AttrInfoSqlNode        id_attr;
    id_attr.name   = "id";
    id_attr.type   = AttrType::INTS;
    id_attr.length = 4;
    attributes.push_back(id_attr);

    AttrInfoSqlNode name_attr;
    name_attr.name   = "name";
    name_attr.type   = AttrType::CHARS;
    name_attr.length = 4;
    attributes.push_back(name_attr);

    AttrInfoSqlNode num_attr;
    num_attr.name   = "num";
    num_attr.type   = AttrType::INTS;
    num_attr.length = 4;
    attributes.push_back(num_attr);

    ASSERT_EQ(RC::SUCCESS, db.create_table(TEST_TABLE1, attributes, {}));
    ASSERT_EQ(RC::SUCCESS, db.create_table(TEST_TABLE2, attributes, {}));
    ASSERT_EQ(RC::SUCCESS, db.create_table(TEST_TABLE3, attributes, {}));

    trx = db.trx_kit().create_trx(db.log_handler());
    ASSERT_NE(nullptr, trx);

    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_1 values(1, 'a', 10);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_1 values(2, 'b', 20);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_1 values(3, 'c', 30);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_2 values(1, 'x', 100);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_2 values(2, 'y', 200);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_2 values(4, 'w', 400);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_3 values(2, 'p', 1000);"));
    ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "insert into t_join_3 values(3, 'q', 2000);"));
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

TEST_F(JoinTest, inner_join_two_tables)
{
  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_join_1 inner join t_join_2 on t_join_1.id = t_join_2.id;", &rows));
  ASSERT_EQ(2, rows.size());
  // 多表查询时，select * 展开的列名会带上表名
  EXPECT_EQ("1, a, 10, 1, x, 100", rows[0]);
  EXPECT_EQ("2, b, 20, 2, y, 200", rows[1]);
}

TEST_F(JoinTest, join_without_inner_keyword)
{
  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select t_join_1.name, t_join_2.num from t_join_1 join t_join_2 on t_join_1.id = t_join_2.id;", &rows));
  ASSERT_EQ(2, rows.size());
  EXPECT_EQ("a, 100", rows[0]);
  EXPECT_EQ("b, 200", rows[1]);
}

TEST_F(JoinTest, inner_join_three_tables)
{
  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx,
                    "select * from t_join_1 inner join t_join_2 on t_join_1.id = t_join_2.id "
                    "inner join t_join_3 on t_join_1.id = t_join_3.id;",
                    &rows));
  ASSERT_EQ(1, rows.size());
  EXPECT_EQ("2, b, 20, 2, y, 200, 2, p, 1000", rows[0]);
}

TEST_F(JoinTest, join_with_multiple_conditions)
{
  // on 后面可以跟多个用 and 连接的条件
  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx,
                    "select * from t_join_1 inner join t_join_2 on t_join_1.id = t_join_2.id and t_join_2.num > 150;", &rows));
  ASSERT_EQ(1, rows.size());
  EXPECT_EQ("2, b, 20, 2, y, 200", rows[0]);
}

TEST_F(JoinTest, join_with_where_condition)
{
  // where 中的条件与 join 条件同时存在
  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx,
                    "select * from t_join_1 inner join t_join_2 on t_join_1.id = t_join_2.id where t_join_1.num > 15;", &rows));
  ASSERT_EQ(1, rows.size());
  EXPECT_EQ("2, b, 20, 2, y, 200", rows[0]);
}

TEST_F(JoinTest, join_with_empty_result)
{
  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx,
                    "select * from t_join_1 inner join t_join_2 on t_join_1.id = t_join_2.id and t_join_2.num > 1000;", &rows));
  EXPECT_EQ(0, rows.size());
}

TEST_F(JoinTest, comma_join_still_works)
{
  // 逗号连接的多表查询不受影响
  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_join_1, t_join_2 where t_join_1.id = t_join_2.id;", &rows));
  ASSERT_EQ(2, rows.size());
  EXPECT_EQ("1, a, 10, 1, x, 100", rows[0]);
  EXPECT_EQ("2, b, 20, 2, y, 200", rows[1]);
}

TEST_F(JoinTest, join_then_update)
{
  // join 之后更新数据，join 的结果也要跟着变化
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "update t_join_1 set num = 99 where id = 1;"));

  vector<string> rows;
  ASSERT_EQ(RC::SUCCESS, run_sql(db, trx, "select * from t_join_1 inner join t_join_2 on t_join_1.id = t_join_2.id;", &rows));
  ASSERT_EQ(2, rows.size());
  EXPECT_EQ("1, a, 99, 1, x, 100", rows[0]);
  EXPECT_EQ("2, b, 20, 2, y, 200", rows[1]);
}

TEST_F(JoinTest, invalid_join_statement)
{
  // 表不存在
  EXPECT_EQ(RC::SCHEMA_TABLE_NOT_EXIST,
      run_sql(db, trx, "select * from t_not_exist inner join t_join_2 on t_not_exist.id = t_join_2.id;"));
  // 条件中的字段不存在
  EXPECT_EQ(RC::SCHEMA_FIELD_NOT_EXIST,
      run_sql(db, trx, "select * from t_join_1 inner join t_join_2 on t_join_1.id_false = t_join_2.id;"));
}

int main(int argc, char **argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}