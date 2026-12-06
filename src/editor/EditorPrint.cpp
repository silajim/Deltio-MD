#include "MarkdownEditor.h"

#include "MarkdownParser.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QQuickWindow>
#include <QSaveFile>

namespace {

class PrintDocument : public QTextDocument {
public:
    PrintDocument(QStringView source, const QUrl& base, const QString& title)
    {
        setBaseUrl(base);
        auto html = mdedit::MarkdownParser::renderHtml(source);
        // Qt's rich text engine uses these list item classes for checkboxes.
        html.replace(QStringLiteral("<li><input type=\"checkbox\" checked=\"\" disabled=\"\" /> "),
            QStringLiteral("<li class=\"checked\">"));
        html.replace(QStringLiteral("<li><input type=\"checkbox\" disabled=\"\" /> "),
            QStringLiteral("<li class=\"unchecked\">"));
        setDefaultStyleSheet(
            QStringLiteral("table { border: 1px solid #bbb; } th, td { padding: 5px; } "
                           "pre { background-color: #f2f2f2; }"));
        setHtml(html);
        setMetaInformation(QTextDocument::DocumentTitle, title);
    }

protected:
    QVariant loadResource(int type, const QUrl& name) override
    {
        const auto url = baseUrl().resolved(name);
        if (type != QTextDocument::ImageResource || !url.isLocalFile()) {
            return { };
        }
        QImageReader reader(url.toLocalFile());
        reader.setAutoTransform(true);
        const QSize maximumSize(480, 640);
        const auto size = reader.size();
        if (size.width() > maximumSize.width() || size.height() > maximumSize.height()) {
            reader.setScaledSize(size.scaled(maximumSize, Qt::KeepAspectRatio));
        }
        return reader.read();
    }
};

} // namespace

QString MarkdownEditor::printFile()
{
    finishComposition();
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dialog(&printer);
    if (auto* parent = window()) {
        (void)dialog.winId();
        dialog.windowHandle()->setTransientParent(parent);
    }
    if (dialog.exec() != QDialog::Accepted) {
        return { };
    }
    PrintDocument(documentText(), fileUrl(), fileName()).print(&printer);
    return printer.printerState() == QPrinter::Error ? tr("The document could not be printed.")
                                                     : QString();
}

QString MarkdownEditor::exportPdf(const QUrl& url)
{
    if (!url.isLocalFile()) {
        return tr("Choose a local PDF destination.");
    }
    if (m_file && QFileInfo(url.toLocalFile()) == QFileInfo(m_fileUrl.toLocalFile())) {
        return tr("Choose a destination other than the open Markdown file.");
    }
    finishComposition();
    QSaveFile file(url.toLocalFile());
    if (!file.open(QIODevice::WriteOnly)) {
        return file.errorString();
    }
    {
        QPdfWriter writer(&file);
        writer.setTitle(fileName());
        writer.setCreator(QGuiApplication::applicationDisplayName());
        writer.setResolution(96);
        PrintDocument(documentText(), fileUrl(), fileName()).print(&writer);
    }
    if (file.size() == 0) {
        return tr("The PDF could not be generated.");
    }
    return file.commit() ? QString() : file.errorString();
}
