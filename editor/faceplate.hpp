// SPDX-License-Identifier: GPL-3.0-only
// One immutable, self-contained GLB with the original 1440 × 624 art.
// The editor needs the texture, not a general scene loader or external URIs.
#pragma once
#include <QBuffer>
#include <QCryptographicHash>
#include <QImageReader>
#include <cstdint>

namespace chipui {
inline QImage faceplate(const uint8_t* bytes,uint32_t count){
    // Hash the entire resource before interpreting the single embedded PNG
    // bufferView, even if a different companion host has already checked it.
    constexpr auto expected="384f36ba4dbe7ab5d46c9acdb42beb1179be255cb42a448cdec93add01d2ff43";
    constexpr uint32_t offset=928,length=533436;
    if(!bytes || count!=offset+length)return {};
    const auto* raw=reinterpret_cast<const char*>(bytes);
    if(QCryptographicHash::hash(QByteArrayView(raw,count),QCryptographicHash::Sha256).toHex()!=expected)return {};
    auto png=QByteArray::fromRawData(raw+offset,length);
    QBuffer input(&png);
    if(!input.open(QIODevice::ReadOnly))return {};
    QImageReader reader(&input,"PNG");reader.setAutoDetectImageFormat(false);
    if(reader.size()!=QSize(1440,624))return {};
    auto image=reader.read();
    return image.size()==QSize(1440,624)?image:QImage{};
}
} // namespace chipui
