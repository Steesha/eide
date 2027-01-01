#include "base.hpp"
#include "rt_array.hpp"
#include <limits>
#include <memory>

using namespace e::rt;
using e::require;

// Exercise the ABI seen by generated code, without starting a GUI or LLVM.
extern "C" {
i64 e_parse_long(Object *);
i64 e_divide(i64, i64, i32);
i32 e_len(Object *, i32);
i32 e_find(Object *, Object *, i32, i32, i32);
Object *e_slice(Object *, i32, i32, i32);
Object *e_array(i32, i32, i32 *, Object *(*)());
void *e_slot(Object *, i32, i32 *);
Object *e_copy(Object *);
void e_release(Object *);
}

namespace {
using Value = std::unique_ptr<Object, decltype(&e_release)>;

void textOffsets() {
    Text input("甲A"), suffix("a");
    require(e_len(&input, 0) == 3 && e_len(&input, 1) == 4, "文本和字节集的长度单位不同");
    require(e_find(&input, &suffix, 1, 0, 1) == 3, "文本位置从 1 开始，按编码字节计数");
    Value partial(e_slice(&input, 1, 1, 0), e_release);
    Value copy(e_copy(partial.get()), e_release);
    partial.reset();
    require(ansiBytes(copy.get()) == ansiBytes(&input).left(1), "复制截断的汉字时保留原始字节");
}

void completeCharacters() {
    auto *codec = QTextCodec::codecForName("GB18030");
    const auto first = QByteArray::fromHex("95328236");
    const auto second = QByteArray::fromHex("95308532");
    for (int n = 1; n < second.size(); ++n) {
        const auto incomplete = first + second.left(n);
        QTextCodec::ConverterState state;
        e::gb18030::decode(codec, incomplete, &state);
        require(state.remainingChars == n, "严格转换报告未完成的四字节字符");
        Value partial(fromAnsi(incomplete), e_release);
        require(str(partial.get()).startsWith("𠀀") && ansiBytes(partial.get()) == incomplete,
                "读取片段时保留已解码的前缀和全部原始字节");
    }
    for (auto hex : {"817f", "81304130", "81308141", "fe39fe39"}) {
        QTextCodec::ConverterState state;
        e::gb18030::decode(codec, QByteArray::fromHex(hex), &state);
        require(state.invalidChars, "严格转换拒绝无效的双字节或四字节字符");
    }
}

void arithmetic() {
    Text number("  －１２3元");
    require(e_parse_long(&number) == -123, "全角符号和数字前缀");
    require(e_divide(-7, 3, 0) == -2 && e_divide(-7, 3, 1) == -1, "负数整除与余数");
    const auto minimum = std::numeric_limits<i64>::min();
    require(e_divide(minimum, -1, 0) == minimum && e_divide(minimum, -1, 1) == 0, "长整数边界");
}

void managedArrays() {
    i32 dimensions[]{2, 3};
    Value original(e_array(1, 2, dimensions, nullptr), e_release);
    i32 indices[]{2, 1}, offset = 4;
    auto member = static_cast<Array::Slot *>(e_slot(original.get(), 2, indices));
    require(member == e_slot(original.get(), 1, &offset), "多维下标与顺序下标一致");
    member->object = text("乙");
    Value copy(e_copy(original.get()), e_release);
    auto duplicate = static_cast<Array::Slot *>(e_slot(copy.get(), 2, indices));
    require(duplicate->object != member->object, "数组中的文本独立复制");
    original.reset();
    require(str(duplicate->object) == "乙", "释放原数组后副本仍有效");
}
} // namespace

int main() {
    try {
        textOffsets();
        completeCharacters();
        arithmetic();
        managedArrays();
    } catch (const e::Error &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
