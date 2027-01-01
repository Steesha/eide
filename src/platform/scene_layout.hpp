#pragma once
#include <QtGlobal>
#include <array>

namespace e::scene {
// D3D flexible vertex formats use a fixed field order. Keep a single layout
// decoder for drawing, cloning, ray tests and vertex declaration conversion.
struct VertexLayout {
    int bytes = 0, point = -1, normal = -1, diffuse = -1, specular = -1, tex = -1, dimensions = 0;
    int count = 0;
    std::array<int, 8> offsets{}, components{};
    bool transformed = false;
    explicit VertexLayout(int fvf) {
        int kind = fvf & 0x400e;
        transformed = kind == 4;
        if ((kind != 2 && !transformed) || (fvf & 0xb001) || (transformed && (fvf & 16)))
            return;
        bytes = transformed ? 16 : 12;
        if (fvf & 16) {
            normal = bytes;
            bytes += 12;
        }
        if (fvf & 32) {
            point = bytes;
            bytes += 4;
        }
        if (fvf & 64) {
            diffuse = bytes;
            bytes += 4;
        }
        if (fvf & 128) {
            specular = bytes;
            bytes += 4;
        }
        count = (fvf >> 8) & 15;
        if (count > 8 || (count < 8 && (quint32(fvf) >> (16 + 2 * count)))) {
            bytes = 0;
            return;
        }
        for (int i = 0; i < count; ++i) {
            constexpr int dims[] = {2, 3, 4, 1};
            int size = dims[(quint32(fvf) >> (16 + 2 * i)) & 3];
            offsets[size_t(i)] = bytes;
            components[size_t(i)] = size;
            if (!i) {
                tex = bytes;
                dimensions = size;
            }
            bytes += 4 * size;
        }
    }
};
} // namespace e::scene
