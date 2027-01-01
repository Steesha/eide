#include "completion.hpp"
#include <QCoreApplication>
#include <cstdio>

using namespace e;
using namespace e::ide;

namespace {
const Str file = "界面.ecc";
Suggestions query(const CompletionIndex &index, int line, const Str &input) {
    return index.lookup(file, line, input, input.size(), true);
}

QStringList names(const Suggestions &matches) {
    QStringList result;
    for (const auto &entry : matches.entries)
        result.append(entry.name);
    return result;
}

void localScopes() {
    CompletionIndex index;
    index.update("类型.ecc", ".数据类型 文档, 公开\n.成员 标题, 文本型\n.成员 标记, 整数型\n"
                             ".数据类型 数据页, 公开\n.成员 记录, 文档");
    index.update(file, ".程序集 主界面\n.子程序 读取\n.参数 当前, 文档\n.局部变量 编号, 整数型\n\n"
                       ".子程序 保存\n.局部变量 当前, 数据页\n\n");
    index.update("其他.ecc", ".程序集 主界面\n.子程序 读取\n.局部变量 私有数据, 数据页");
    require(names(query(index, 5, "dq.")) == QStringList{"标题", "标记"} &&
                names(query(index, 5, "dq.bt")) == QStringList{"标题"},
            "拼音缩写的接收者和成员保留声明顺序");
    require(names(query(index, 8, "当前.")) == QStringList{"记录"} &&
                names(query(index, 8, "当前.记录.bt")) == QStringList{"标题"},
            "跨越子程序边界后同名变量使用新的类型");
    require(!names(query(index, 8, "")).contains("编号") &&
                !names(query(index, 5, "")).contains("私有数据"),
            "其他子程序和文件的局部变量不可见");
    const auto snapshot = index;
    index.update("类型.ecc", ".数据类型 文档, 公开\n.成员 内容, 文本型");
    require(names(query(index, 5, "当前.")) == QStringList{"内容"} &&
                names(query(snapshot, 5, "当前.")) == QStringList{"标题", "标记"},
            "更新类型时替换相关成员索引，已有快照保留原符号");
    index.update(file, ".程序集 主界面\n.子程序 读取");
    require(query(index, 5, "当前.").entries.isEmpty(), "移除变量后不保留旧接收者");
}

void inheritance() {
    CompletionIndex index;
    index.update("基类.ecc", ".类 父类, , 公开\n.子程序 读取, 文本型, 公开\n.子程序 刷新, , 公开");
    index.update("子类.ecc", ".类 子类, 父类, 公开\n.子程序 读取, 文本型, 公开 重写\n"
                             ".子程序 内部处理, 整数型");
    index.update(file, ".程序集 主界面\n.子程序 开始\n.局部变量 项目, 子类\n\n");
    const auto members = query(index, 4, "项目.");
    const auto entries = names(members);
    require(entries.size() == 2 && entries.contains("刷新") && entries.contains("读取"),
            "保留继承方法，隐藏非公开成员并剔除被重写的方法");
    require(members.entries.at(entries.indexOf("读取")).file == "子类.ecc",
            "重写方法跳到最接近接收者的实现");
    index.update("子类.ecc", ".类 子类, , 公开\n.子程序 保存, , 公开");
    require(names(query(index, 4, "项目.")) == QStringList{"保存"}, "修改基类后清除旧的继承关系");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        localScopes();
        inheritance();
    } catch (const Error &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
