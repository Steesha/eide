#include "catalog.hpp"

namespace e::catalog {
Library mysqlLibrary() {
    Catalog c("mysql","7F54B9CE8887428dBA9CEEB94CEF4C72","MySQL支持库",3,0,53);
    constexpr Id fieldInfo=1,alterInfo=2,longType=0x80000401,any=0x80000000;
    c.types<<"字段信息类型"<<"表更改信息类型";
    c.typeEnglish={{0,"field_info"},{1,"table_alter"}};
    c.nativeRecords={fieldInfo,alterInfo};
    c.props[fieldInfo]=Str("类型 字段名 字段类型 列内容为空 列数据默认值 自增量标记 附加类型信息 附加内容 主键 索引").split(' ');
    c.propTypes[fieldInfo]=Str("整数型 文本型 整数型 逻辑型 文本型 逻辑型 整数型 文本型 文本型 文本型").split(' ');
    c.memberEnglish[fieldInfo]={{"类型","type"},{"字段名","field_name"},{"字段类型","field_type"},
        {"列内容为空","not_null"},{"列数据默认值","field_default"},{"自增量标记","increment"},
        {"附加类型信息","type_append"},{"附加内容","content_append"},{"主键","primary_key"},{"索引","index"}};
    c.props[alterInfo]=Str("字段名 字段信息 索引名 主键名").split(' ');
    c.propTypes[alterInfo]=Str("文本型 文本型 文本型 文本型").split(' ');
    c.memberEnglish[alterInfo]={{"字段名","field_name"},{"字段信息","field_info"},{"索引名","index"},{"主键名","primary"}};

    struct Constant {const char *name;int value;const char *alias=nullptr;};
    constexpr Constant constants[]{
        {"字段基本类型",1},{"字段附加类型",2},{"增加字段",1},{"修改字段",2},{"删除字段",3},{"增加索引",4},
        {"删除索引",5},{"增加主键",6},{"删除主键",7},{"最大长度",1},{"无符号",2},{"以0填充",4},{"二进制",8},
        {"MYSQL未压缩浮点数型",0,"decimal"},{"MYSQL字节型",101,"tinyint"},{"MYSQL逻辑型",102,"bool"},
        {"MYSQL短整型",2,"smallint"},{"MYSQL整型",3,"int"},{"MYSQL浮点型",4,"float"},
        {"MYSQL双精度浮点型",5,"double"},{"MYSQL时间戳记型",7,"timestamp"},{"MYSQL长整型",8,"bigint"},
        {"MYSQL24位整型",9,"mediumint"},{"MYSQL日期型",10,"date"},{"MYSQL时间型",11,"time"},
        {"MYSQL日期与时间型",12,"datetime"},{"MYSQL年份型",13,"year"},{"MYSQL短字节集",25201,"tinyblob"},
        {"MYSQL短备注型",25202,"tinytext"},{"MYSQL备注型",25203,"text"},{"MYSQL字节集型",25204,"blob"},
        {"MYSQL长字节集型",25205,"mediumblob"},{"MYSQL长备注型",25206,"mediumtext"},
        {"MYSQL巨字节集型",25207,"longblob"},{"MYSQL巨备注型",25208,"longtext"},
        {"MYSQL变长文本型",253,"varchar"},{"MYSQL枚举型",25401,"enum"},{"MYSQL集合型",25402,"set"},
        {"MYSQL文本型",25403,"char"},{"字节与逻辑型",1,"TINYINT"},{"备注与字节集型",252,"TINYINT"},
        {"枚举与集合型",254,"TINYINT"},{"无任何权限",0},{"查询权限",1},{"增加权限",2},{"更改权限",4},
        {"删除权限",8},{"索引权限",16},{"改变表权限",32},{"创建表或库或索引权限",64},{"删除表或库权限",128},
        {"备注表或库权限",256},{"重新装载服务器权限",512},{"关闭服务器权限",1024},
        {"服务器进程管理权限",2048},{"服务器文件存取权限",4096},{"所有权限",8192}
    };
    for(const auto &item:constants) {
        if(item.alias) c.constantEnglish[c.constants.size()]=item.alias;
        c.constants<<item.name;
        c.constantValues[item.name]=item.value;
    }

    auto command=[&](int index,const char *name,const char *alias,const char *symbol,Id result,
                     std::initializer_list<Parameter> args,const char *help="") {
        c.command(index,name,symbol,result,args,help);
        c.signatures[index].english=alias;
    };
    Parameter db{"MySql句柄",integer},rows{"记录集句柄",integer},field{"字段",any,tagged};
    Parameter table{"表名",string},database{"库名",string},column{"字段名",string},where{"条件",string};
    Parameter index{"索引名",string},values{"赋值语句",string},output{"结果变量",string,ref};
    Parameter user{"用户名",string},host{"主机",string},rights{"权限",integer};
    command(0,"设置MySql目录","path",nullptr,boolean,{{"MySql的安装目录",string}});
    command(1,"连接MySql","mysql_connect","e_mysql_connect",integer,{{"MySql服务器地址",string,optional},
        {"用户名",string,optional},{"密码",string,optional},{"数据库名",string,optional},{"端口",integer,optional}},
        "使用 Qt QMYSQL 驱动连接数据库，成功返回整数句柄。失败返回 0，可用 取错误文本 (0, 错误信息) 查看原因。");
    command(2,"断开MySql","mysql_close","e_mysql_close",0,{db});
    command(3,"执行SQL语句","mysql_query","e_mysql_query",boolean,{db,{"Sql语句",string}});
    command(4,"取记录集","store_result","e_mysql_store",integer,{db},"取得上次查询的记录集句柄，使用后调用释放记录集。");
    command(5,"释放记录集","free_result","e_mysql_free",0,{rows});
    command(6,"读字段值","fetch_text","e_mysql_read",boolean,{rows,field,{"结果变量",any,ref|tagged}},
            "按名称或从 0 起算的字段序号读取当前行。空字段返回相应类型的零值。");
    command(7,"取记录集行数","num_rows","e_mysql_count",longType,{rows});
    command(8,"当前行号","row_tell",nullptr,longType,{rows});
    command(9,"到上一行","row_up",nullptr,longType,{rows});
    command(10,"到下一行","row_next","e_mysql_next",boolean,{rows});
    command(11,"到指定行","row_seek","e_mysql_seek",boolean,{rows,{"记录位置",longType}},"第一行的序号是 0。");
    command(12,"到首行","row_head","e_mysql_first",boolean,{rows});
    command(13,"到尾行","row_cauda","e_mysql_last",boolean,{rows});
    command(14,"取字段总数","num_fields","e_mysql_columns",integer,{rows});
    command(15,"序号到字段名","field_name","e_mysql_field_name",boolean,{rows,{"序号",integer},output});
    command(16,"字段名到序号","field_index","e_mysql_field_index",boolean,{rows,column,{"结果变量",integer,ref}});
    command(17,"查找记录","mysql_select","e_mysql_select",integer,
            {db,table,column,{"查找条件",string},{"排序条件",string}},"直接返回记录集句柄，无需再调用取记录集。");
    command(18,"增加记录","insert","e_mysql_insert",boolean,{db,table,values});
    command(19,"更新记录","update","e_mysql_update",boolean,{db,table,values,where},"条件为空时更新全部记录。");
    command(20,"删除记录","delete","e_mysql_delete",boolean,{db,table,where},"条件为空时删除全部记录。");
    command(21,"取字段宽度","field_len","e_mysql_width",integer,{rows,{"字段序号",integer}});
    command(22,"取字段属性","field_type","e_mysql_type",integer,{rows,{"字段名或字段序号",any,tagged}});
    command(23,"取服务器版本","server_info","e_mysql_server",boolean,{db,output});
    command(24,"取客户端版本","client_info","e_mysql_client",boolean,{output});
    command(25,"创建库","create_db","e_mysql_create_database",boolean,{db,database});
    command(26,"删除库","delete_db","e_mysql_drop_database",boolean,{db,database});
    command(27,"查找库","search_db","e_mysql_find_database",boolean,{db,database});
    command(28,"取库名列表","show_databases","e_mysql_databases",boolean,{db});
    command(29,"创建表","create_table","e_mysql_create_table",boolean,{db,table,{"字段信息表",fieldInfo,32}});
    command(30,"修改表","change_table","e_mysql_alter_table",boolean,
            {db,table,{"更改信息表",alterInfo},{"字段信息",fieldInfo},{"修改类型",integer}});
    command(31,"删除表","drop_table","e_mysql_drop_table",boolean,{db,table});
    command(32,"查找表","search_table","e_mysql_find_table",boolean,{db,table});
    command(33,"取表名列表","show_table","e_mysql_tables",boolean,{db});
    command(34,"创建用户","create_user",nullptr,boolean,{db,host,user,{"密码",string},database,table,rights});
    command(35,"删除用户","delete_user",nullptr,boolean,{db,user,host});
    command(36,"查找用户","search_user",nullptr,boolean,{db,user,host});
    command(37,"取用户列表","show_user",nullptr,boolean,{db});
    command(38,"修改用户","change_user",nullptr,boolean,{db,user,{"主机名",string},database,table,rights});
    command(39,"建立索引","create_index","e_mysql_create_index",boolean,{db,table,{"列名",string},index});
    command(40,"删除索引","drop_index","e_mysql_drop_index",boolean,{db,table,index});
    command(41,"取错误文本","error_info","e_mysql_error",boolean,{db,{"错误信息",string,ref}});
    command(42,"开始事务","begin_trans","e_mysql_begin",boolean,{db});
    command(43,"保存事务","commit_trans","e_mysql_commit",boolean,{db});
    command(44,"回滚事务","rollback_trans","e_mysql_rollback",boolean,{db});
    command(45,"到MYSQL文本","mysql_type","e_mysql_text",string,{{"易语言类型数据",any,tagged},{"时间类型",integer,1,12}});
    command(46,"写字节集字段","write_bin","e_mysql_write_binary",boolean,
            {db,table,column,{"条件",string,optional},{"字节集",binary,optional|presence}},
            "省略条件时插入新记录。省略字节集写入 NULL，显式传入空字节集则写入零长度数据。");
    command(47,"字段是否为空","field_is_null","e_mysql_null",boolean,{rows,field});
    command(48,"选择库","select_database","e_mysql_use",boolean,{db,database});
    command(49,"关闭MySql","shupdown_mysql",nullptr,boolean,{db});
    command(50,"返回服务器状态","mysql_status",nullptr,boolean,{db,{"状态信息",string,ref}});
    command(51,"取影响行数","affected_rows","e_mysql_affected",longType,{db});
    command(52,"输出SQL","",nullptr,boolean,{{"SQL语句序号",integer},{"返回SQL语句",string,ref}});
    for(int i:{0,8,9,50,52}) c.group[i]=0;
    return c;
}
} // namespace e::catalog
