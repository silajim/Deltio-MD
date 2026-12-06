#include "MarkdownEditor.h"

#include <QApplication>
#include <QFileInfo>
#include <QMessageBox>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdlib>
#include <optional>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    // Keep the Qt settings identity so existing preferences and recent files still load.
    app.setApplicationName(QStringLiteral("mdedit"));
    app.setOrganizationName(QStringLiteral("mdedit"));
    app.setApplicationDisplayName(QStringLiteral("Deltio MD"));
    app.setDesktopFileName(QStringLiteral("org.mdedit.mdedit"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    const auto args = app.arguments();
    const auto smokeIndex = args.indexOf(QStringLiteral("--smoke-test"));
    std::optional<QTemporaryDir> smokeSettings;
    if (smokeIndex >= 0) {
        smokeSettings.emplace();
        if (!smokeSettings->isValid()) {
            return EXIT_FAILURE;
        }
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, smokeSettings->path());
    }

    QQmlApplicationEngine engine;
    engine.loadFromModule("MdEdit", "Main");
    if (engine.rootObjects().isEmpty()) {
        return EXIT_FAILURE;
    }

    if (smokeIndex >= 0) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
        if (!window) {
            return EXIT_FAILURE;
        }
        if (smokeIndex + 1 < args.size()) {
            auto* editor = window->findChild<MarkdownEditor*>();
            const auto path = QFileInfo(args[smokeIndex + 1]).absoluteFilePath();
            if (!editor || !editor->openFile(QUrl::fromLocalFile(path)).isEmpty()) {
                return EXIT_FAILURE;
            }
        }
        QObject::connect(window, &QQuickWindow::frameSwapped, &app, &QCoreApplication::quit,
            Qt::QueuedConnection);
        window->update();
    } else if (args.size() == 2 && !args[1].startsWith(u'-')) {
        const auto path = QFileInfo(args[1]).absoluteFilePath();
        if (auto* editor = engine.rootObjects().constFirst()->findChild<MarkdownEditor*>()) {
            const auto error = editor->openFile(QUrl::fromLocalFile(path));
            if (!error.isEmpty()) {
                QMessageBox::warning(nullptr, MarkdownEditor::tr("File error"), error);
            }
        }
    }

    return app.exec();
}
