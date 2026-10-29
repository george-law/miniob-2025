/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE IMPLIED WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
See the Mulan PSL v2 for more details. */

//
// Created by dracoluo on 2026/10/29.
//

#include <string>
#include <vector>

#include "common/lang/filesystem.h"
#include "common/lang/string.h"
#include "storage/common/meta_util.h"
#include "storage/db/db.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"
#include "gtest/gtest.h"

using namespace std;
using namespace common;

static const char *TEST_DB_DIR = "drop_table_test_dir";
static const char *TEST_TABLE  = "t_drop_table";

static void build_table_attributes(vector<AttrInfoSqlNode> &attributes)
{
  AttrInfoSqlNode id_attr;
  id_attr.name   = "id";
  id_attr.type   = AttrType::INTS;
  id_attr.length = 4;
  attributes.push_back(id_attr);

  AttrInfoSqlNode name_attr;
  name_attr.name   = "t_name";
  name_attr.type   = AttrType::CHARS;
  name_attr.length = 4;
  attributes.push_back(name_attr);
}

TEST(DropTableTest, drop_table)
{
  error_code ec;
  filesystem::remove_all(TEST_DB_DIR, ec);
  ASSERT_TRUE(filesystem::create_directories(TEST_DB_DIR, ec));

  Db db;
  ASSERT_EQ(RC::SUCCESS, db.init("drop_table_test_db", TEST_DB_DIR, "vacuous", "vacuous", "heap"));

  vector<AttrInfoSqlNode> attributes;
  build_table_attributes(attributes);
  ASSERT_EQ(RC::SUCCESS, db.create_table(TEST_TABLE, attributes, {}));
  ASSERT_NE(nullptr, db.find_table(TEST_TABLE));

  // 创建一个索引，验证索引相关的资源也会被清理
  Table            *table     = db.find_table(TEST_TABLE);
  const FieldMeta *field_meta = table->table_meta().field("id");
  ASSERT_NE(nullptr, field_meta);

  Trx *trx = db.trx_kit().create_trx(db.log_handler());
  ASSERT_EQ(RC::SUCCESS, table->create_index(trx, field_meta, "idx_id"));
  db.trx_kit().destroy_trx(trx);

  // 删除之前，表相关的文件都应该存在
  const string meta_file  = table_meta_file(TEST_DB_DIR, TEST_TABLE);
  const string data_file  = table_data_file(TEST_DB_DIR, TEST_TABLE);
  const string index_file = table_index_file(TEST_DB_DIR, TEST_TABLE, "idx_id");
  ASSERT_TRUE(filesystem::exists(meta_file));
  ASSERT_TRUE(filesystem::exists(data_file));
  ASSERT_TRUE(filesystem::exists(index_file));

  // 删除表
  ASSERT_EQ(RC::SUCCESS, db.drop_table(TEST_TABLE));
  ASSERT_EQ(nullptr, db.find_table(TEST_TABLE));

  // 删除之后，表相关的文件都应该被删除
  ASSERT_FALSE(filesystem::exists(meta_file));
  ASSERT_FALSE(filesystem::exists(data_file));
  ASSERT_FALSE(filesystem::exists(index_file));

  // 删除不存在的表，返回错误
  ASSERT_EQ(RC::SCHEMA_TABLE_NOT_EXIST, db.drop_table(TEST_TABLE));
  ASSERT_EQ(RC::SCHEMA_TABLE_NOT_EXIST, db.drop_table("t_not_exist"));

  // 删除之后，可以重新创建同名表
  ASSERT_EQ(RC::SUCCESS, db.create_table(TEST_TABLE, attributes, {}));
  ASSERT_NE(nullptr, db.find_table(TEST_TABLE));

  filesystem::remove_all(TEST_DB_DIR, ec);
}

int main(int argc, char **argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
