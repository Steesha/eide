#pragma once
#include "drawing.hpp"
#include <memory>
#include <optional>

namespace e::rt {
QPageSize printerPageSize(const QVariantList &args, const QPageSize &fallback,
                          const QList<QPageSize> &named = {});
class Printer final : public QWidget {
public:
    Printer(const QJsonObject &props, QWidget *parent, const QStringList &options);
    ~Printer() override;
    std::optional<QString> read(const QString &key);
    bool write(const QString &key, const QString &value);
    QVariant invoke(int op, QVariantList args);

private:
    struct Job;
    std::unique_ptr<Job> job;
    Drawing sheet;
    QString title, pdfPath;
    bool testing = false, aborted = false, collate = false, starting = false;
    int unit = 1, copies = 1, minimum = -1, maximum = -1, first = 1, last = -1, selection = -1;
    int left = 0, top = 0, right = 0, bottom = 0, page = 1, copy = 1;
    int *field(const QString &name);
    int convert(int value, int direction) const;
    int firstPage() const;
    bool begin(const QVariantList &args);
    void finish(bool commit);
    bool next(bool nextCopy);
    bool ready();
    QRect area() const;
};
} // namespace e::rt
