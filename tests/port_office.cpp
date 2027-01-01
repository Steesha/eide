#include "port_test.hpp"

namespace e::test {
void officeTests() {
    for (auto name : {"eExcel2000", "eWord2000", "ePPT2000"}) {
        auto api = nativeLibrary(name);
        auto path = Str("installed/e/lib/") + name + ".fne";
        if (!QFileInfo::exists(path))
            continue;
        auto sdk = Library::fromFile(path);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.types == sdk.types,
                "办公库 SDK 类型 " + Str(name));
        for (int i = 0; i < sdk.commands.size(); ++i) {
            require(sdk.commands[i] == api.commands.value(i) &&
                        (api.implementations.contains(i) != api.unavailableCommands.contains(i)),
                    Str(name) + " 命令编号、源码和不可用诊断 " + Str::number(i) + " " + sdk.commands[i]);
        }
    }
    expectRun("eExcel2000", R"ecc(.局部变量 应用, Excel程序
.局部变量 表册, Excel工作簿
.局部变量 统计图, Excel图表
调试输出 (应用.创建 (), 应用.是否已创建, 表册.置程序 (应用))
表册.表格名 ＝ “月报”
表册.首单元格 ＝ “A1”
表册.内容 ＝ “编号,甲&乙”
表册.字体加粗 ＝ 真
表册.字体大小 ＝ 16
表册.首单元格 ＝ “A2”
表册.内容 ＝ “00123”
表册.首单元格 ＝ “B1”
表册.尾单元格 ＝ “B3”
表册.内容 ＝ “123”
表册.列宽 ＝ 18
表册.置单元格边框 (1, 2, 255)
统计图.置表格 (表册)
统计图.标题 ＝ “月报图”
统计图.Y轴首 ＝ “B1”
统计图.Y轴尾 ＝ “B3”
调试输出 (统计图.设置系列 (1, “销售”, 1), 统计图.添加 ())
表册.首单元格 ＝ “C5”
表册.尾单元格 ＝ “D5”
表册.内容 ＝ “合并”
表册.合并 ()
表册.新增表格 ()
表册.表格名 ＝ “空表”
表册.表格序号 ＝ 1
表册.保存 (“月报.xlsx”)
表册.关闭 ()
调试输出 (表册.打开 (“月报.xlsx”), 表册.表格数量, 表册.表格名, 表册.内容, 表册.字体加粗, 表册.字体大小)
表册.首单元格 ＝ “B3”
调试输出 (表册.内容, 表册.列宽)
表册.保存 (“月报.csv”)
调试输出 (表册.打开 (“月报.csv”), 表册.内容)
表册.首单元格 ＝ “A2”
调试输出 (表册.内容, 表册.打开 (“月报.xls”), 表册.表格数量)
应用.退出 ()
返回 (0))ecc",
              "真 真 真\n真 真\n真 2 月报 编号,甲&乙 真 16\n123 18\n真 编号,甲&乙\n00123 假 1\n");

    expectRun("eWord2000", R"ecc(.局部变量 应用, Word程序
.局部变量 文档, Word文档集
.局部变量 配图, Word图形
调试输出 (应用.创建 (), 文档.置程序 (应用, 真), 文档.文档数量)
文档.输入文本 (0, “甲乙丙”)
文档.左移 (1, 1, 1)
调试输出 (文档.首选定, 文档.尾选定, 文档.内容, 文档.内容总长度)
文档.字体大小 ＝ 20
文档.内容 ＝ “丁”
调试输出 (文档.内容, 文档.字体大小)
文档.右移 (1, 1, 0)
文档.输入文本 (0, “末尾”)
文档.输入文本 (2, )
文档.全选 ()
调试输出 (文档.内容, 文档.内容总长度)
调试输出 (配图.置文档 (文档), 配图.添加文本框 (“小标题”, 1, 10, 20, 200, 30))
文档.保存 (“正文.docx”)
调试输出 (文档.关闭 (), 文档.打开 (“正文.docx”), 文档.文档索引)
文档.全选 ()
调试输出 (文档.内容, 文档.内容总长度)
文档.保存 (“正文.txt”)
调试输出 (文档.打开 (“正文.txt”), 文档.文档数量)
文档.首选定 ＝ 1
文档.尾选定 ＝ 3
调试输出 (文档.内容)
应用.退出 ()
返回 (0))ecc",
              "真 真 1\n2 3 丙 1\n丁 20\n甲乙丁末 4\n真 真\n真 真 1\n甲乙丁末 4\n真 2\n乙丁\n");

    expectRun("ePPT2000", R"ecc(.局部变量 应用, PPT程序
.局部变量 文稿, PPT文稿
.局部变量 放映器, PPT播放
调试输出 (应用.创建 (), 文稿.置程序 (应用, 真), 文稿.插入幻灯片 ())
调试输出 (文稿.添加文本框 (“演示”, 1, 10, 10, 220, 90, 真, 0, 0, 0, 0, 真, 2, 3))
文稿.字体大小 ＝ 28
文稿.字体加粗 ＝ 真
调试输出 (文稿.添加双色背景 (1, 255, 16777215, 1), 文稿.插入幻灯片 ())
文稿.隐藏幻灯片 ＝ 真
调试输出 (文稿.插入幻灯片 (), 文稿.添加图形 (9, 20, 20, 120, 120), 文稿.幻灯片数量)
调试输出 (文稿.保存 (“演示.pptx”), 文稿.关闭 (), 文稿.打开 (“演示.pptx”, 真, 假, 假))
文稿.图形索引 ＝ 1
调试输出 (文稿.幻灯片数量, 文稿.字体大小, 文稿.字体加粗, 文稿.保存 (“演示.pptx”))
调试输出 (放映器.置文稿 (文稿), 放映器.放映 (), 放映器.下一张 (), 文稿.幻灯片索引)
调试输出 (放映器.画线 (0, 1, 20, 25, 3), 放映器.擦除笔迹 (), 放映器.上一张 (), 文稿.幻灯片索引)
放映器.结束 ()
调试输出 (文稿.删除幻灯片 (2), 文稿.幻灯片数量, 文稿.删除全部幻灯片 (), 文稿.幻灯片数量)
应用.退出 ()
返回 (0))ecc",
              "真 真 真\n真\n真 真\n真 真 3\n真 真 真\n3 28 真 假\n真 真 真 3\n真 真 真 1\n真 2 真 0\n");

    // Replace individual parts of a valid local package. A rejected load must
    // leave the active document and its selection intact.
    auto p = Project::create("办公文档边界", false);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 eWord2000
.支持库 eCompress
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 应用, Word程序
.局部变量 文档, Word文档集
.局部变量 文件包, ZIP压缩
.局部变量 原正文, 字节集
应用.创建 ()
文档.置程序 (应用)
文档.输入文本 (0, “保留内容”)
文档.全选 ()
文档.保存 (“原件.docx”)
文件包.解压 (“原件.docx”, “部件”)
原正文 ＝ 读入文件 (“部件/word/document.xml”)
文件包.压缩 (“部件”, “完整.docx”)
调试输出 (文档.打开 (“完整.docx”), 文档.关闭 (), 文档.内容)
写到文件 (“部件/word/document.xml”, 到字节集 (“<!DOCTYPE document><w:document xmlns:w='http://schemas.openxmlformats.org/wordprocessingml/2006/main'><w:body/></w:document>”))
文件包.压缩 (“部件”, “文档类型.docx”)
调试输出 (文档.打开 (“文档类型.docx”), 文档.取错误信息 () ≠ “”)
写到文件 (“部件/word/document.xml”, 原正文)
写到文件 (“部件/word/vbaProject.bin”, {0})
文件包.压缩 (“部件”, “宏部件.docx”)
调试输出 (文档.打开 (“宏部件.docx”), 文档.取错误信息 () ≠ “”)
删除文件 (“部件/word/vbaProject.bin”)
创建目录 (“部件/word/_rels”)
写到文件 (“部件/word/_rels/document.xml.rels”, 到字节集 (“<Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'><Relationship Id='rId1' Target='other.docx' TargetMode='External' Type='http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink'/></Relationships>”))
文件包.压缩 (“部件”, “外部关系.docx”)
调试输出 (文档.打开 (“外部关系.docx”), 文档.文档数量, 文档.内容)
应用.退出 ()
返回 (0)
)ecc";
    expectNative(p, "真 真 保留内容\n假 真\n假 真\n假 1 保留内容\n");
    source.replace("应用.退出 ()", "应用.取程序对象 ()");
    try {
        compile(p, Output::Check);
    } catch (const Error &e) {
        require(e.message.contains("COM"), "Word 程序对象应有明确的 COM 诊断 " + e.message);
        return;
    }
    fail("不应将 Word COM 对象当成本地文档接口");
}
} // namespace e::test
