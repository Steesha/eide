#include "catalog.hpp"

namespace e::catalog {
Library zipLibrary() {
    Catalog c("eCompress","7B68736E818E41c5A28B0AE4D43C128C","压缩解压支持库",2,1,5);
    c.types<<"ZIP压缩";
    c.typeEnglish[0]="ZIP";
    c.nativeTypes[1]="e_zip_new";
    c.events[1]<<"压缩进度"<<"解压缩进度";
    for(const auto &name:c.events[1])
        c.eventSignatures[1][name]={"逻辑型",{"已完成百分比, 整数型"}};

    Parameter file{"ZIP文件名",string};
    c.method(1,0,"压缩","e_zip_compress",integer,{{"源文件夹或文件名",string},file},false,
             "将指定文件或文件夹压缩为 ZIP。成功返回 1，失败返回 0，参数错误返回 -1。");
    c.method(1,1,"字节集压缩","e_zip_binary",integer,{{"字节集",binary},file,{"压缩包内文件名",string}},false,
             "按压缩包内相对路径写入字节集。成功返回 1，失败返回 0，参数错误返回 -1。");
    c.method(1,2,"解压","e_zip_extract",integer,{file,{"文件夹名",string}},false,
             "解压单卷、未加密的 ZIP 文件。成功返回 1，失败返回 0，参数错误返回 -1。");
    c.method(1,3,"取进度提示","e_zip_message",string,{},false,
             "在压缩进度或解压缩进度事件中读取当前提示。事件返回假可取消操作。");
    c.command(4,"置压缩解压UTF8字符集","e_zip_encoding",0,{{"是否采用UTF8格式",boolean}},
              "指定后续 ZIP 文件名的字符集。默认使用 GB18030，带 UTF-8 标志的文件名始终按 UTF-8 读取。");
    c.signatures[0].english="FolderToZip";
    c.signatures[1].english="BinToZip";
    c.signatures[2].english="ZipToFolder";
    c.signatures[3].english="GetZipText";
    c.signatures[4].english="SetUTF8Zip";
    return c;
}
} // namespace e::catalog
