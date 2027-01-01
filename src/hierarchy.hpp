#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QPoint>
#include <QVector>
#include <algorithm>

namespace e {
// Coordinates in an E form are relative to the containing control, including
// its header. Tabs split an ordered list of child IDs with zero sentinels.
class Hierarchy {
public:
    struct Node {
        int parent = -1, page = 0, depth = 0;
        QPoint offset;
        bool active = true;
    };
    QVector<Node> nodes;
    QVector<int> order;
    bool valid = true;
    explicit Hierarchy(const QJsonArray &items) : nodes(items.size()) {
        QMap<qint64, int> byId;
        QMap<QString, int> byName;
        for (int i = 0; i < items.size(); ++i) {
            auto id = qint64(items.at(i).toObject()["编号"].toDouble());
            if (id)
                byId[id] = i;
            auto name = items.at(i).toObject()["名称"].toString();
            if (!name.isEmpty())
                byName[name.toCaseFolded()] = i;
            order.append(i);
        }
        for (int i = 0; i < items.size(); ++i) {
            auto c = items.at(i).toObject();
            nodes[i].parent = byId.value(qint64(c["父组件编号"].toDouble()), -1);
            if (!c["父组件"].toString().isEmpty()) {
                // New UTF-8 forms need no allocated legacy identifiers.
                nodes[i].parent = byName.value(c["父组件"].toString().toCaseFolded(), -1);
                if (nodes[i].parent < 0)
                    valid = false;
            }
            int page = 0;
            for (auto v : c["子组件编号"].toArray()) {
                auto n = qint64(v.toDouble());
                if (!n) {
                    ++page;
                    continue;
                }
                auto j = byId.value(n, -1);
                if (j >= 0)
                    nodes[j].page = page;
            }
        }
        for (int i = 0; i < items.size(); ++i) {
            if (items.at(i).toObject().contains("所属子夹"))
                nodes[i].page = items.at(i).toObject()["所属子夹"].toInt();
        }
        for (int i = 0; i < items.size(); ++i) {
            auto &node = nodes[i];
            for (int j = i; nodes[j].parent >= 0; j = nodes[j].parent) {
                if (++node.depth > qMin(128, items.size())) {
                    node.parent = -1;
                    valid = false;
                    break;
                }
                auto p = items.at(nodes[j].parent).toObject();
                node.offset += QPoint(qBound(-100000, p["左边"].toInt(), 100000),
                                      qBound(-100000, p["顶边"].toInt(), 100000));
                if (p.contains("页标题") && p["现行子夹"].toInt() != nodes[j].page)
                    node.active = false;
            }
        }
        std::reverse(order.begin(), order.end());
        std::stable_sort(order.begin(), order.end(),
                         [&](int a, int b) { return nodes[a].depth < nodes[b].depth; });
    }
};
} // namespace e
