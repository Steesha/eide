#include "../libs/catalog.hpp"

namespace e::catalog {
void addMailPlatform(Catalog &c) {
    c.types << "平台MIME邮件";
    auto message = Id(c.types.size());
    c.nativeTypes[message] = "e_mail_new";
    c.types << "平台MIME附件";
    auto attachment = Id(c.types.size());
    c.nativeTypes[attachment] = "e_mail_part_new";
    // The legacy SDK reserves hidden data members. Keep their ordinals
    // without exposing mutable fields or encoding any address in the object.
    auto reserve = [&](Id id, int count) {
        for (int i = 0; i < count; ++i) {
            c.props[id] << Str{};
            c.propTypes[id] << Str{};
        }
    };
    reserve(message, 11);
    reserve(attachment, 7);
    Parameter item{"邮件", message}, part{"附件", attachment}, field{"字段", integer},
        index{"编号", integer};
    c.command(580, "平台载入邮件", "e_mail_load", message,
              {{"文件名", string}, {"数据", binary}, {"读取文件", boolean}, {"追加", boolean}});
    c.command(581, "平台清空邮件", "e_mail_clear", 0);
    c.command(582, "平台邮件统计", "e_mail_info", boolean,
              {{"数量", integer, ref}, {"字节数", integer, ref}});
    c.command(583, "平台邮件读取", "e_mail_get", message, {index, {"正文行数", integer}});
    c.command(584, "平台邮件大小表", "e_mail_sizes", boolean,
              {index, {"数量", integer}, {"大小", integer, ref | 32}});
    c.command(585, "平台邮件标识表", "e_mail_ids", boolean, {index, {"序号", string, ref | 32}});
    c.command(586, "平台邮件诊断", "e_mail_error", string);
    c.command(587, "平台邮件文本", "e_mail_field", string, {item, field});
    c.command(588, "平台邮件日期", "e_mail_date", date, {item});
    c.command(589, "平台邮件计数", "e_mail_number", integer, {item, field});
    c.command(590, "平台邮件附件", "e_mail_parts", attachment, {item});
    c.signatures[590].abi->flags |= 64;
    c.signatures[590].result += "[]";
    c.command(591, "平台附件文本", "e_mail_part_field", string, {part, field});
    c.command(592, "平台附件内容", "e_mail_part_data", binary, {part});
    c.command(593, "平台附件大小", "e_mail_part_size", integer, {part});
    c.command(594, "平台附件是否嵌入", "e_mail_part_inline", boolean, {part});
}
} // namespace e::catalog
