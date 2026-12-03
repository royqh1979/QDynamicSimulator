#pragma once

#include <io/ExternalData.h>

#include <QTextCodec>

#include <optional>

namespace qds::io::detail {

inline bool cancellationRequested(const ExternalDataLoadContext &context)
{
    return context.cancelled && context.cancelled();
}

inline std::optional<QString> decodeUtf8(const QByteArray &bytes)
{
    const unsigned char *raw = reinterpret_cast<const unsigned char *>(bytes.constData());
    const int bom = bytes.size() >= 3 && raw[0] == 0xef && raw[1] == 0xbb && raw[2] == 0xbf ? 3 : 0;
    QTextDecoder decoder(QTextCodec::codecForName("UTF-8"));
    const QString text = decoder.toUnicode(bytes.constData() + bom, bytes.size() - bom);
    return decoder.hasFailure() ? std::nullopt : std::optional<QString>(text);
}

} // namespace qds::io::detail
