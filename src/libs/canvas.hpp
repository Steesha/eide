#pragma once
#include "drawing.hpp"
#include <optional>

namespace e::rt {
QByteArray sizedBitmap(const QImage &pixels, int width, int height);
class Canvas final : public QFrame {
public:
    explicit Canvas(const QJsonObject &props, QWidget *parent);
    Drawing sheet;
    std::optional<QString> read(const QString &name);
    bool write(const QString &name, const QString &value);
    void setPicture(const QByteArray &data);
    QVariant invoke(int op, QVariantList args);
    const QImage &image();

protected:
    void paintEvent(QPaintEvent *) override;

private:
    int unit = 0;
    void frame(int value);
    int convert(int value, int direction) const;
    void invalidate();
    void prepare();
    void gradient(const QVariantList &args);
    void copy(const QVariantList &args);
    void scroll(int rows);
};
} // namespace e::rt
