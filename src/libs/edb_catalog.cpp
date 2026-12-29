#include "catalog.hpp"

namespace e::catalog {
Library edbLibrary() {
    Catalog c("eDB","46E94341933A462383A4DE26B146322C","数据库操作支持库",2,7,56);
    constexpr Id connection=1,records=2;
    constexpr Id int64Type=0x80000401,floatType=0x80000501,doubleType=0x80000601;
    c.types<<"数据库连接"<<"记录集";
    c.typeEnglish={{0,"DBConnection"},{1,"RecordSet"}};
    c.nativeTypes={{connection,"e_edb_connection"},{records,"e_edb_records"}};
    c.nativeComponents={connection,records};
    auto properties=[&](int owner,const Str &names,const Str &types,const Str &aliases) {
        auto props=Str("左边 顶边 宽度 高度 标记 可视 禁止 鼠标指针 "+names).split(' ');
        auto english=Str("left top width height tag visible disable MousePointer "+aliases).split(' ');
        c.props[owner]=props;
        c.propTypes[owner]=Str("整数型 整数型 整数型 整数型 文本型 逻辑型 逻辑型 字节集 "+types).split(' ');
        for(int i=0;i<props.size();++i) c.memberEnglish[owner][props.at(i)]=english.at(i);
    };
    properties(connection,"最后错误 是否已连接 对象提供者 引擎版本","文本型 逻辑型 文本型 文本型",
               "LastError IsConnect ProviderName Version");
    properties(records,"是否已打开 操作状态 记录数量 字段数量 首记录前 尾记录后 当前位置",
               "逻辑型 整数型 整数型 整数型 逻辑型 逻辑型 整数型","IsConnect Status RecordsCount FieldsCount BOF EOF Pos");
    c.writableProperties[records].insert("当前位置");

    struct Constant {const char *name,*alias;int value;};
    constexpr Constant constants[]{
        {"未知权限","ModeUnknown",0},{"只读权限","ModeRead",1},{"只写权限","ModeWrite",2},{"读写权限","ModeReadWrite",3},
        {"独占读权限","ModeShareDenyRead",4},{"独占写权限","ModeShareDenyWrite",8},
        {"独占权限","ModeShareExclusive",12},{"共享权限","ModeShareDenyNone",16},
        {"SQL语句","CmdSQL",1},{"数据表名","CmdTableName",2},{"删除当前记录","AffectCurrent",1},{"删除全部记录","AffectAll",3},
        {"字段被延迟","FldMayDefer",2},{"字段可写入","FldUpdatable",4},{"写入无法确定","FldUnknownUpdatable",8},
        {"定长数据","FldFixed",16},{"允许空值","FldIsNullable",32},{"可以读空值","FldMayBeNull",64},
        {"二进制类型","FldLong",128},{"持久标识符","FldRowID",256},{"包含标记","FldRowVersion",512},
        {"字段被缓存","FldCacheDeferred",4096},{"超长整数字段","BigInt",20},{"二进制字段","Binary",128},
        {"逻辑型字段","Boolean",11},{"宽文本字段1","BSTR",8},{"字符型字段","Char",129},{"货币型字段","Currency",6},
        {"日期型字段","Date",7},{"数据库日期型字段","DBDate",133},{"时间型字段","DBTime",134},
        {"时间戳字段","DBTimeStamp",135},{"数值型字段","Decimal",14},{"双精度字段","Double",5},{"空白型字段","Empty",0},
        {"错误码字段","Error",10},{"标识型字段","GUID",72},{"IDispatch字段","IDispatch",9},{"整数型字段","Integer",3},
        {"IUnknown字段","IUnknown",13},{"超变长二进制字段","LongVarBinary",205},{"超变长文本字段","LongVarChar",201},
        {"超变长宽文本字段","LongVarWChar",203},{"数字型字段","Numeric",131},{"单精度字段","Single",4},
        {"短整数字段","SmallInt",2},{"有符号字节字段","TinyInt",16},{"无符号超长整数字段","UnsignedBigInt",21},
        {"无符号整数字段","UnsignedInt",19},{"无符号短整数字段","UnsignedSmallInt",18},{"字节型字段","UnsignedTinyInt",17},
        {"自定义型字段","UserDefined",132},{"变长二进制字段","VarBinary",204},{"变长文本字段","VarChar",200},
        {"变体型字段","Variant",12},{"变长宽文本字段","VarWChar",202},{"宽文本字段2","WChar",130},
        {"正向搜索","SearchForward",1},{"反向搜索","SearchBackward",-1},{"无游标","SearchForward",1},
        {"服务器端游标","SearchBackward",2},{"客户端游标","SearchBackward",3},
        {"存储过程","CmdStoredProc",4},{"持久文件名","CmdPersistFile",256}
    };
    for(const auto &k:constants) {
        c.constantEnglish[c.constants.size()]=k.alias;
        c.constants<<k.name;
        c.constantValues[k.name]=k.value;
    }

    auto method=[&](int i,const char *name,const char *alias,const char *symbol,Id result=boolean,
                    std::initializer_list<Parameter> args={},const char *help="") {
        c.method(i<12 || i>=53?connection:records,i,name,symbol,result,args,false,help);
        c.signatures[i].english=alias;
    };
    Parameter timeout{"超时时间",integer},table{"表名",string},filter{"过滤条件",string};
    Parameter selector{"序号或字段名",0x80000000,tagged};
    constexpr auto fieldHelp="可用字段名或从 0 开始的数字序号指定字段。";
    method(0,"连接","Connect","e_edb_connect",boolean,{{"连接文本",string}},
           "用 :memory: 或 QSQLITE:文件名 连接 SQLite，需 Qt QSQLITE 插件。QODBC: 连接需 Qt QODBC 插件和相应的数据库驱动。这些前缀是原生扩展。");
    method(1,"连接Access","ConnectAccess","e_edb_access",boolean,{{"文件名",string},{"密码",string,1}},
           "需 Qt QODBC 插件和与程序位数匹配的 Access ODBC 驱动。");
    c.signatures[1].defaults[1]="";
    method(2,"连接SQLServer","ConnectSQLServer","e_edb_sqlserver",boolean,
           {{"服务器名",string},{"数据库名",string},{"用户名",string},{"密码",string}},
           "需 Qt QODBC 插件和 ODBC Driver 18 for SQL Server。");
    method(53,"连接持久文件","ConnectPersist","e_edb_persist",boolean,{},"离线打开本地 ADO XML 或 ADTG 行集，无需数据库驱动。单个文件最大 64 MiB，最多 4096 列、100 万行、200 万个单元格。");
    method(3,"关闭","Close","e_edb_close");
    method(4,"执行SQL","ExecuteSQL","e_edb_exec",boolean,{{"SQL语句",string},{"超时时间",integer,optional,-1}},
           "执行一条 SQL 命令。等待时间以秒表示，省略或填 -1 沿用原设置。");
    method(5,"取得权限","GetMode","e_edb_mode",integer);
    method(6,"设置权限","SetMode","e_edb_set_mode",boolean,{{"要设置的模式",integer}},"须在连接关闭时设置。");
    method(7,"置连接超时","SetConnectTimeout","e_edb_set_login_timeout",boolean,{timeout});
    method(8,"取连接超时","GetConnectTimeout","e_edb_login_timeout",integer);
    method(54,"置命令超时","SetCommandTimeout","e_edb_set_timeout",boolean,{timeout});
    method(55,"取命令超时","GetCommandTimeout","e_edb_timeout",integer);
    method(9,"开始事务","BeginTrans","e_edb_begin",integer,{},"成功时返回当前事务层数。");
    method(10,"保存事务","CommitTrans","e_edb_commit");
    method(11,"回滚事务","RollbackTrans","e_edb_rollback");

    method(12,"置连接","SetConnection","e_edb_attach",boolean,{{"连接",connection}});
    method(13,"取连接","GetConnection","e_edb_get_connection",connection);
    method(14,"打开","Open","e_edb_open",boolean,{{"命令文本",string},{"命令类型",integer},{"游标类型",integer,optional,3}},
           "通过 #SQL语句、#数据表名、#存储过程 或 #持久文件名 指定数据来源。记录号从 0 开始。SQLite 不支持存储过程，持久文件可用 ADO XML 或 ADTG。");
    method(15,"打开并排序","OpenAndSort","e_edb_sort",boolean,{table,{"排序条件",string}});
    method(48,"打开并过滤","OpenFilter","e_edb_open_filter",boolean,{table,filter});
    method(16,"关闭","Close","e_edb_records_close",0);
    method(17,"添加","AddNew","e_edb_add");
    method(18,"更新","Update","e_edb_update");
    method(19,"删除","Delete","e_edb_delete",boolean,{{"删除选项",integer}},
           "可用 #删除当前记录 或 #删除全部记录。后者仅适用于按表名打开的记录集。");
    method(20,"写文本","WriteString","e_edb_write_text",boolean,{selector,{"文本",string}},fieldHelp);
    method(21,"写双精度","WriteDouble","e_edb_write_double",boolean,{selector,{"双精度",doubleType}},fieldHelp);
    method(22,"写单精度","WriteFloat","e_edb_write_float",boolean,{selector,{"单精度",floatType}},fieldHelp);
    method(23,"写整数","WriteInt","e_edb_write_int",boolean,{selector,{"整数",integer}},fieldHelp);
    method(51,"写长整数","WriteInt64","e_edb_write_long",boolean,{selector,{"长整数值",int64Type}},fieldHelp);
    method(24,"写逻辑值","WriteBool","e_edb_write_bool",boolean,{selector,{"逻辑",boolean}},fieldHelp);
    method(25,"写日期时间","WriteDateTime","e_edb_write_date",boolean,
           {selector,{"日期时间",date},{"日期时间类型",integer,optional}},"日期时间类型为 0 时写入日期和时间，1 为仅日期，2 为仅时间。");
    method(49,"写字节集","WriteBin","e_edb_write_binary",boolean,{selector,{"数据",binary}},fieldHelp);
    method(26,"读文本","ReadString","e_edb_read_text",boolean,{selector,{"文本变量",string,ref}},fieldHelp);
    method(27,"读双精度","ReadDouble","e_edb_read_double",boolean,{selector,{"双精度变量",doubleType,ref}},fieldHelp);
    method(28,"读单精度","ReadFloat","e_edb_read_float",boolean,{selector,{"单精度变量",floatType,ref}},fieldHelp);
    method(29,"读整数","ReadInt","e_edb_read_int",boolean,{selector,{"整型变量",integer,ref}},fieldHelp);
    method(52,"读长整数","ReadInt64","e_edb_read_long",boolean,{selector,{"长整数变量",int64Type,ref}},fieldHelp);
    method(30,"读逻辑值","ReadBool","e_edb_read_bool",boolean,{selector,{"逻辑变量",boolean,ref}},fieldHelp);
    method(31,"读日期时间","ReadDateTime","e_edb_read_date",boolean,{selector,{"日期变量",date,ref}},fieldHelp);
    method(50,"读字节集","ReadBin","e_edb_read_binary",boolean,{selector,{"数据",binary,ref}},fieldHelp);
    method(32,"保存到XML","SaveToXML","e_edb_save_xml",boolean,{{"XML文件名",string}});
    method(33,"保存到ADTG","SaveToADTG","e_edb_save_adtg",boolean,{{"ADTG文件名",string}},"将已更新的当前视图保存为平面 ADO 二进制行集，不含变更历史。嵌套行集和 OLE 对象不能保存。");
    method(34,"到首记录","MoveFirst","e_edb_first");
    method(35,"到尾记录","MoveLast","e_edb_last");
    method(36,"到下一条","MoveNext","e_edb_next");
    method(37,"到前一条","MovePrevious","e_edb_prev");
    method(38,"移到","Move","e_edb_move",boolean,{{"目标记录号",integer}},"首记录号为 0。");
    method(39,"取字段名","GetFieldName","e_edb_field_name",string,{{"字段序号",integer}},fieldHelp);
    method(40,"取字段属性","GetFieldAttributes","e_edb_field_attrs",integer,{selector},fieldHelp);
    method(41,"取字段定义长度","GetFieldDefineSize","e_edb_field_length",integer,{selector},fieldHelp);
    method(42,"取字段实际长度","GetFieldActualSize","e_edb_field_size",integer,{selector},fieldHelp);
    method(43,"取字段类型","GetFieldType","e_edb_field_type",integer,{selector},fieldHelp);
    method(44,"字段是否为空","IsFieldNull","e_edb_is_null",boolean,{selector},fieldHelp);
    method(45,"查找","Find","e_edb_find",boolean,{{"查找条件",string},{"查找方向",integer}});
    method(46,"查找下一个","FindNext","e_edb_find_next");
    method(47,"过滤记录","SetFilter","e_edb_filter",boolean,{filter},"使用空文本取消过滤。");
    return c;
}
} // namespace e::catalog
