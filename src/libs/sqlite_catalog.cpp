#include "catalog.hpp"

namespace e::catalog {
Library sqliteLibrary(bool modern) {
    // The two SDKs use the same type and command ordinals, including the gaps.
    Catalog c=modern?
        Catalog("sqlite3","{E5D631FE-E3C9-4eb3-A687-C89598FE6691}","Sqlite3数据库支持库",2,1,230):
        Catalog("SqliteDB","{295DD8F2-3584-4780-818D-9569AC5BC9D8}","Sqlite数据库支持库",2,0,230);
    constexpr Id db=1,table=2,dataset=3,fieldInfo=10;
    constexpr Id any=0x80000000,byteType=0x80000101,shortType=0x80000201,longType=0x80000401;
    constexpr Id floatType=0x80000501,doubleType=0x80000601;
    c.types<<"Sqlite数据库"<<"Sqlite表"<<"Sqlite记录集";
    while (c.types.size()<9) c.types<<Str{};
    c.types<<"Sqlite字段信息";
    c.typeEnglish={{0,"SqliteDB"},{1,"SqliteTable"},{2,"SqliteDataset"},{9,"SqliteFieldInfo"}};
    c.nativeTypes={{db,"e_sqlite_db_new"},{table,"e_sqlite_table_new"},{dataset,"e_sqlite_dataset_new"}};
    c.nativeRecords.insert(fieldInfo);
    c.props[fieldInfo]<<"名称"<<"类型"<<"最大文本长度";
    c.propTypes[fieldInfo]<<"文本型"<<"整数型"<<"整数型";
    c.memberEnglish[fieldInfo]={{"名称","Name"},{"类型","Datatype"},{"最大文本长度","MaxTextLength"}};

    auto method=[&](int id,const char *name,const char *alias,const char *symbol,Id result=boolean,
                    std::initializer_list<Parameter> params={},bool array=false,const char *help="") {
        c.method(id<100?db:id<180?table:dataset,id,name,symbol,result,params,array,help);
        c.signatures[id].english=alias;
    };
    Parameter field{"字段名称或位置",any,tagged},out{"字段值",any,ref|tagged};
    Parameter success{"执行结果",boolean,optional|ref},head{"是否包含表头",boolean,1,0};
    Parameter transaction{"事务名称",string,optional},name{"表名称",string},sql{"SQL语句",string};
    Parameter database{"Sqlite数据库",db};

    method(29,"是否已打开","IsOpen","e_sqlite_db_opened");
    method(30,"打开","Open","e_sqlite_db_open",boolean,
           {{"数据库文件",string,optional},{"是否允许创建",boolean,optional}},false,
           "默认只打开已有文件。允许创建且文件名为空时，数据库保存在内存中。");
    method(31,"关闭","Close","e_sqlite_db_close");
    method(32,"执行SQL语句","ExecuteSQL","e_sqlite_exec",boolean,{{"欲执行的SQL语句",string}},false,
           "执行一条或多条由分号分隔的 SQL 语句。含参数的语句请使用记录集。");
    method(33,"取记录集","GetDataset","e_sqlite_query",dataset,{sql},false,
           "准备 SQL 语句。允许先绑定参数，调用记录集的打开方法时执行。");
    method(36,"置最大等待时间","SetBusyTimeout","e_sqlite_timeout",boolean,{{"最大等待时间(单位: 秒)",integer}});
    method(37,"取错误码","GetLastErrorCode","e_sqlite_error_code",integer);
    method(38,"取错误文本","GetLastErrorText","e_sqlite_error_text",string);
    method(39,"取最新插入ID","GetLastInsertRowId","e_sqlite_last_id",longType);
    method(44,"开始事务","BeginTransaction","e_sqlite_begin",boolean,{transaction});
    method(45,"提交事务","CommitTransaction","e_sqlite_commit",boolean,{transaction});
    method(46,"回滚事务","RollbackTransaction","e_sqlite_rollback",boolean,{transaction});
    method(47,"结束事务","EndTransaction","e_sqlite_commit",boolean,{transaction});
    c.group[47]=0; // Hidden alias in both SDKs.
    method(50,"表是否存在","IsTableExist","e_sqlite_exists",boolean,{{"表名",string}});
    method(51,"取所有表","GetTables","e_sqlite_tables",string,{{"是否包含表",boolean,1,1},
           {"是否包含视图",boolean,1,0},{"是否包含临时表或视图",boolean,1,0}},true);
    method(52,"取表内容","GetTableContent","e_sqlite_contents",string,{name,head},true);
    method(53,"取表定义","GetTableSql","e_sqlite_schema",string,{name});
    method(54,"读字段值","GetFieldValue","e_sqlite_db_read",boolean,{name,field,{"查询条件",string,optional},out},
           false,"读取符合查询条件的第一条记录。字段位置从 1 开始。");
    method(61,"创建表","CreateTable","e_sqlite_create",boolean,{name,{"字段信息",fieldInfo,64}},false,
           "按一个或一组 Sqlite字段信息 创建表。类型为 -1 时创建自增整数主键，0 时不指定类型。");
    method(63,"删除表","DropTable","e_sqlite_drop",boolean,{{"要删除的表名",string}});
    method(64,"清空表","ClearTable","e_sqlite_clear",boolean,{{"要清空的表名",string}});
    method(80,"收缩数据库","ShrinkDB","e_sqlite_vacuum");

    method(104,"是否已打开","IsOpen","e_sqlite_opened");
    method(105,"打开","Open","e_sqlite_table_open",boolean,{name,database});
    method(106,"关闭","Close","e_sqlite_table_close");
    method(107,"到首记录","First","e_sqlite_first");
    method(108,"到尾记录","Last","e_sqlite_last");
    method(109,"到下一记录","Next","e_sqlite_next");
    method(110,"到上一记录","Prior","e_sqlite_previous");
    method(111,"跳过","Skip","e_sqlite_skip",boolean,{{"欲跳过的记录数",integer,optional,1}});
    method(112,"跳到","Goto","e_sqlite_goto",boolean,{{"欲跳到的记录号",integer}});
    method(113,"首记录前","Bof","e_sqlite_bof");
    method(114,"尾记录后","eof","e_sqlite_eof");
    method(120,"编辑","Edit","e_sqlite_edit");
    method(121,"插入","Insert","e_sqlite_insert");
    method(122,"删除","Delete","e_sqlite_delete");
    method(123,"提交","Post","e_sqlite_post");
    method(124,"取消","Cancel","e_sqlite_cancel");
    method(125,"刷新","Refresh","e_sqlite_refresh");
    method(126,"查找","Locate","e_sqlite_locate",boolean,{{"查找条件",string}},false,
           "从当前记录起按 SQL 条件查找。未找到时保留当前位置。");
    method(135,"读字段值","GetFieldValue","e_sqlite_read",boolean,{field,out});
    method(136,"写字段值","SetFieldValue","e_sqlite_write",boolean,{field,{"字段值",any,tagged}},false,
           "在插入或编辑状态下设置字段值。调用提交后写入数据库。");
    method(148,"取表名","GetTableName","e_sqlite_name",string);
    method(149,"取记录号","GetRecordNO","e_sqlite_position",integer);
    method(150,"取记录个数","GetRecordCount","e_sqlite_count",integer);
    method(151,"取所有记录","GetContent","e_sqlite_table_contents",string,{head},true);
    method(152,"取字段个数","GetFieldCount","e_sqlite_field_count",integer);
    method(153,"取所有字段","GetFields","e_sqlite_fields",string,{},true);

    method(184,"置SQL语句","SetSQL","e_sqlite_set_sql",boolean,{sql,database});
    method(185,"取参数个数","GetParameterCount","e_sqlite_parameter_count",integer);
    method(186,"取所有参数","GetParameters","e_sqlite_parameters",string,{},true);
    method(187,"绑定参数","BindParameter","e_sqlite_bind",boolean,
           {{"参数名称或索引",any,tagged},{"要绑定的值",any,optional|tagged}},false,
           "参数索引从 1 开始。按名称绑定时需包含前缀，如 $name、:id。省略值时绑定 NULL。");
    method(189,"是否已打开","IsOpen","e_sqlite_opened");
    method(190,"打开","Open","e_sqlite_dataset_open",boolean,{},false,
           "每次调用均执行一次 SQL 语句。查询结果的记录指针位于首记录之前。");
    method(191,"关闭","Close","e_sqlite_dataset_close");
    method(192,"读字段值","GetFieldValue","e_sqlite_read",boolean,{field,out});
    method(198,"到下一记录","Next","e_sqlite_next");
    method(200,"首记录前","Bof","e_sqlite_bof");
    method(201,"尾记录后","Eof","e_sqlite_eof");
    method(208,"取记录个数","GetRecordCount","e_sqlite_count",integer);
    method(209,"取所有记录","GetContent","e_sqlite_dataset_contents",string,{head},true,
           "返回二维文本数组并将记录指针移回首记录之前。没有记录时返回空数组。");
    method(210,"取字段个数","GetFieldCount","e_sqlite_field_count",integer);
    method(211,"取所有字段","GetFields","e_sqlite_fields",string,{},true);
    for (int start:{137,215}) {
        method(start,"读字段文本值","GetFieldTextValue","e_sqlite_text",string,{field,success});
        method(start+1,"读字段整数值","GetFieldIntValue","e_sqlite_int",integer,{field,success});
        method(start+2,"读字段小数值","GetFieldFloatValue","e_sqlite_float",floatType,{field,success});
        method(start+3,"读字段双精度小数值","GetFieldDoubleValue","e_sqlite_double",doubleType,{field,success});
        method(start+4,"读字段字节集值","GetFieldBinValue","e_sqlite_binary",binary,{field,success});
        method(start+5,"读字段逻辑值","GetFieldBoolValue","e_sqlite_bool",boolean,{field,success});
        method(start+6,"读字段日期时间值","GetFieldDatetimeValue","e_sqlite_date",date,{field,success});
        method(start+7,"读字段长整数值","GetFieldInt64Value","e_sqlite_long",longType,{field,success});
        method(start+8,"读字段短整数值","GetFieldShortValue","e_sqlite_short",shortType,{field,success});
        method(start+9,"读字段字节值","GetFieldByteValue","e_sqlite_byte",byteType,{field,success});
    }
    for (int id:{int(table),int(dataset)})
        std::sort(c.members[id].begin(),c.members[id].end());
    return c;
}
} // namespace e::catalog
