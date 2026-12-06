#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <optional>

namespace mdedit {

[[nodiscard]] QString normalizeLineEndings(QString text);

class MarkdownFile {
public:
    [[nodiscard]] static std::optional<MarkdownFile> open(const QUrl& url, QString& error);
    [[nodiscard]] bool saveCopy(const QUrl& url, QString& error) const;
    [[nodiscard]] bool saveCopy(const QUrl& url, QStringView editedText, QString& error) const;
    [[nodiscard]] std::optional<MarkdownFile> saveAs(
        const QUrl& url, std::optional<QStringView> editedText, QString& error) const;
    [[nodiscard]] bool matchesOnDisk(const QUrl& url) const;

    [[nodiscard]] const QString& source() const { return m_source; }
    [[nodiscard]] const QString& name() const { return m_name; }

private:
    [[nodiscard]] QByteArray encode(QStringView text) const;

    QString m_name;
    QString m_source;
    QByteArray m_originalBytes;
};

} // namespace mdedit
