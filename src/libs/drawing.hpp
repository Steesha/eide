#pragma once
#include <QtWidgets>

namespace e::rt {
constexpr int defaultColor = -16777216;
QPainter::CompositionMode copyOperation(int code);
QColor rgbOf(int value);
int colorOf(QColor c);
int drawingUnits(int value, int direction, int unit, const QPaintDevice &device);
QImage loadedImage(int handle);
void blitImage(QPainter &p, QRect area, QImage image, int mode);
QFont logFont(const QByteArray &definition, QFont fallback);
QImage checkedImage(QSize size, QImage::Format format = QImage::Format_RGB32);
QImage decodeImage(const QByteArray &data);
QByteArray bitmap(const QImage &image, int depth = 32);

struct Drawing {
    int border = 0, bg = defaultColor, mode = 0;
    int style = 1, raster = 12, penWidth = 0, pen = 0, brushStyle = 1, brush = 0xffffff, fg = 0,
        textBg = defaultColor;
    QByteArray fontData, background;
    QImage picture, pixels;
    QPoint cursor;
    QString transcript;
    QFont font;
    QColor paper = Qt::white;
    int *attribute(const QString &name);
    void setup(const QJsonObject &props, QWidget *widget);
    void prepare(QSize target);
    void reset(QRect rect);
    QVariant draw(int op, const QVariantList &args);
    QVariant paint(QPainter &p, int op, const QVariantList &args);
};
} // namespace e::rt
