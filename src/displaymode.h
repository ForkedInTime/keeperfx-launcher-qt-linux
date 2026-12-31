#pragma once

// keeperfx.cfg's display settings as the engine reads them, from the 2026-12-28 sync on
// (new_display_mode): DISPLAY_MODE and RESOLUTION, and INGAME_RES, which they replace. The engine's
// side is src/kfx/display/DisplaySettings.cpp and config_keeperfx.c in the game repository.
//
// Header-only so tests/test_displaymode.cpp can exercise it without linking the launcher. Each word
// is checked with the C library calls the engine checks it with (strcasecmp, strncasecmp, sscanf and
// the same formats), so the launcher takes exactly the words the engine takes.

#include <QByteArray>
#include <QRegularExpression>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <cstdio>
#include <strings.h>

namespace DisplayMode {

    // A value's words, split where the engine splits them: at spaces and tabs
    inline QStringList words(const QString &value)
    {
        static const QRegularExpression separator(QStringLiteral("[ \t]+"));
        return value.split(separator, Qt::SkipEmptyParts);
    }

    // DISPLAY_MODE in capitals, or empty if the engine does not know it (it reads the first word,
    // in any case)
    inline QString modeWord(const QString &value)
    {
        const QStringList list = words(value);
        if (list.isEmpty()) {
            return QString();
        }
        const QByteArray word = list.first().toUtf8();
        for (const char *name : {"WINDOWED", "BORDERLESS", "FULLSCREEN", "SPAN_ALL"}) {
            if (strcasecmp(word.constData(), name) == 0) {
                return QString::fromLatin1(name);
            }
        }
        return QString();
    }

    // One RESOLUTION word as the engine reads it (parse_size): DESKTOP in any case, or WxH, both above
    // 0, with nothing after. Sets `size` to "DESKTOP" or "<width>x<height>".
    inline bool resolutionWord(const QString &word, QString *size)
    {
        const QByteArray bytes = word.toUtf8();
        if (strcasecmp(bytes.constData(), "DESKTOP") == 0) {
            *size = QStringLiteral("DESKTOP");
            return true;
        }
        int width = 0, height = 0;
        char tail = 0;
        if (std::sscanf(bytes.constData(), " %d x %d%c", &width, &height, &tail) != 2 || width <= 0 || height <= 0) {
            return false;
        }
        *size = QString("%1x%2").arg(width).arg(height);
        return true;
    }

    // RESOLUTION's sizes, in order, as the engine takes them: the words it does not understand are
    // skipped, and with none left it uses the desktop's size
    inline QStringList resolutionList(const QString &value)
    {
        QStringList sizes;
        for (const QString &word : words(value)) {
            QString size;
            if (resolutionWord(word, &size)) {
                sizes.append(size);
            }
        }
        if (sizes.isEmpty()) {
            sizes.append(QStringLiteral("DESKTOP"));
        }
        return sizes;
    }

    // One INGAME_RES entry as the engine translates it (DisplaySettings_AddLegacyModeWord): a word
    // starting with ALL is one window across every monitor, one starting with DESKTOP_FULL real
    // fullscreen at the desktop's size, one starting with DESKTOP otherwise borderless, WxHxBPP is
    // fullscreen and WxHwBPP windowed. RESOLUTION has no word for the sizes the engine changes before
    // it opens the window (Display.cpp), so they are written as what it opens: a width or height of 0
    // is the desktop's size, and a negative one is raised to the smallest window, 320x200.
    inline bool legacyWord(const QString &word, QString *mode, QString *size)
    {
        const QByteArray bytes = word.toUtf8();
        const char *text = bytes.constData();
        int width = 0, height = 0, bpp = 0;
        if (strncasecmp(text, "ALL", 3) == 0) {
            *mode = QStringLiteral("SPAN_ALL");
            *size = QStringLiteral("DESKTOP");
            return true;
        }
        if (strncasecmp(text, "DESKTOP_FULL", 12) == 0) {
            *mode = QStringLiteral("FULLSCREEN");
            *size = QStringLiteral("DESKTOP");
            return true;
        }
        if (strncasecmp(text, "DESKTOP", 7) == 0) {
            *mode = QStringLiteral("BORDERLESS");
            *size = QStringLiteral("DESKTOP");
            return true;
        }
        if (std::sscanf(text, " %d x %d x %d", &width, &height, &bpp) == 3) {
            *mode = QStringLiteral("FULLSCREEN");
        } else if (std::sscanf(text, " %d x %d w %d", &width, &height, &bpp) == 3) {
            *mode = QStringLiteral("WINDOWED");
        } else {
            return false;
        }
        if (width == 0 || height == 0) {
            *size = QStringLiteral("DESKTOP");
        } else {
            *size = QString("%1x%2").arg(width < 0 ? 320 : width).arg(height < 0 ? 200 : height);
        }
        return true;
    }

    // INGAME_RES as the engine uses it while neither DISPLAY_MODE nor RESOLUTION is set: the first
    // entry it understands decides the display mode, and every entry it understands adds its size.
    // False, and nothing set, if it understands none.
    inline bool translateLegacyResolutions(const QString &ingameRes, QString *displayMode, QString *resolutions)
    {
        QString firstMode;
        QStringList sizes;
        for (const QString &word : words(ingameRes)) {
            QString mode, size;
            if (!legacyWord(word, &mode, &size)) {
                continue;
            }
            if (firstMode.isEmpty()) {
                firstMode = mode;
            }
            sizes.append(size);
        }
        if (sizes.isEmpty()) {
            return false;
        }
        *displayMode = firstMode;
        *resolutions = sizes.join(QLatin1Char(' '));
        return true;
    }

    // Whether the engine reads INGAME_RES at all: only while DISPLAY_MODE has no word it knows and
    // there is no RESOLUTION line (even an empty one counts)
    inline bool readsLegacyResolutions(const QSettings &cfg)
    {
        return modeWord(cfg.value("DISPLAY_MODE").toString()).isEmpty() && !cfg.contains("RESOLUTION");
    }

    // keeperfx.cfg for an engine with DISPLAY_MODE and RESOLUTION, before the release's defaults are
    // copied in. The defaults have both keys, and either one makes the engine ignore INGAME_RES, so
    // the player's own INGAME_RES would silently give way to the defaults. It is written into the new
    // keys as the engine would read it, and INGAME_RES and FRONTEND_RES go (the engine no longer uses
    // them, and with the new keys set says in its log that it ignores them). True if the file changed.
    inline bool migrate(QSettings &cfg)
    {
        if (!cfg.contains("INGAME_RES") && !cfg.contains("FRONTEND_RES")) {
            return false;
        }
        if (readsLegacyResolutions(cfg)) {
            QString mode, sizes;
            if (translateLegacyResolutions(cfg.value("INGAME_RES").toString(), &mode, &sizes)) {
                cfg.setValue("DISPLAY_MODE", mode);
                cfg.setValue("RESOLUTION", sizes);
            }
        }
        cfg.remove("INGAME_RES");
        cfg.remove("FRONTEND_RES");
        return true;
    }

}
