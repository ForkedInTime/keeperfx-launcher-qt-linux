#pragma once

// keeperfx.cfg's display settings as the engine reads them, from the 2026-12-28 sync on
// (new_display_mode): DISPLAY_MODE and RESOLUTION, and INGAME_RES, which they replace and which the
// engines before them read. The engine's side is src/kfx/display/DisplaySettings.cpp and
// config_keeperfx.c in the game repository (bflib_video.c for the engines before).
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

    // DISPLAY_MODE and RESOLUTION as the defaults have them: the release's own copy of keeperfx.cfg
    // (_keeperfx.cfg) where there is one, otherwise what the engine uses without either line
    struct Defaults {
        QString displayMode = QStringLiteral("BORDERLESS");
        QString resolution = QStringLiteral("DESKTOP");
    };

    // Whether the DISPLAY_MODE and RESOLUTION beside an INGAME_RES are both there exactly as the
    // defaults have them. A launcher from before these keys copies every key the player's keeperfx.cfg
    // lacks out of the new release's copy right after it updates to it, both of these at once, so the
    // player's INGAME_RES ends up beside the defaults' DISPLAY_MODE and RESOLUTION before this
    // launcher ever runs. Only one of them, or another value, was set by hand.
    inline bool holdsCopiedDefaults(const QSettings &cfg, const Defaults &defaults)
    {
        return cfg.contains("DISPLAY_MODE") && cfg.contains("RESOLUTION")
            && cfg.value("DISPLAY_MODE").toString().trimmed() == defaults.displayMode.trimmed()
            && cfg.value("RESOLUTION").toString().trimmed() == defaults.resolution.trimmed();
    }

    // What migrate() and restoreLegacy() did to keeperfx.cfg, for the launcher's log
    enum class Change {
        None,                   // nothing to do
        Translated,             // INGAME_RES, which the engine would read, written as DISPLAY_MODE and RESOLUTION
        ReplacedCopiedDefaults, // the same, over the defaults' values copied in beside it
        KeptChosen,             // DISPLAY_MODE or RESOLUTION set apart from the defaults: they stay, INGAME_RES goes
        NothingUnderstood,      // INGAME_RES has no entry the engine understands: it goes, the rest stays
        Restored,               // DISPLAY_MODE and RESOLUTION written back as INGAME_RES, for an older engine
    };

    // keeperfx.cfg for an engine with DISPLAY_MODE and RESOLUTION, before the release's defaults are
    // copied in. The defaults have both keys, and either one makes the engine ignore INGAME_RES, so
    // the player's own INGAME_RES would silently give way to the defaults. It is written into the new
    // keys as the engine would read it, also over the defaults' values when an older launcher has
    // already copied them in beside it. New keys set to anything else were chosen, and stay, as the
    // engine has them. INGAME_RES and FRONTEND_RES go either way: the engine no longer uses them.
    inline Change migrate(QSettings &cfg, const Defaults &defaults)
    {
        if (!cfg.contains("INGAME_RES") && !cfg.contains("FRONTEND_RES")) {
            return Change::None;
        }
        Change change = Change::KeptChosen;
        const bool engineReadsIt = readsLegacyResolutions(cfg);
        if (engineReadsIt || holdsCopiedDefaults(cfg, defaults)) {
            QString mode, sizes;
            if (translateLegacyResolutions(cfg.value("INGAME_RES").toString(), &mode, &sizes)) {
                cfg.setValue("DISPLAY_MODE", mode);
                cfg.setValue("RESOLUTION", sizes);
                change = engineReadsIt ? Change::Translated : Change::ReplacedCopiedDefaults;
            } else {
                change = Change::NothingUnderstood;
            }
        }
        cfg.remove("INGAME_RES");
        cfg.remove("FRONTEND_RES");
        return change;
    }

    // DISPLAY_MODE and RESOLUTION as the INGAME_RES an engine from before them reads the same way
    // (LbRegisterVideoModeString in its bflib_video.c), and that the engine with them translates back
    // to the same settings (legacyWord). One entry per size, as the launcher wrote INGAME_RES for
    // those engines: WxHw32 windowed, WxHx32 fullscreen, the desktop's size DESKTOP_FULL in
    // fullscreen and DESKTOP otherwise. Borderless and one window across every monitor open at the
    // same size whatever RESOLUTION says (Display.cpp), so they are the one entry DESKTOP or ALL.
    // Only a window at the desktop's size has no INGAME_RES of its own: the older engines cannot
    // open a sized window at 0x0, so it becomes DESKTOP, the borderless window at that size, which
    // the engine with DISPLAY_MODE reads back as BORDERLESS when it is the first entry.
    inline QString legacyResolutions(const QString &displayMode, const QString &resolution)
    {
        QString mode = modeWord(displayMode);
        if (mode.isEmpty()) {
            mode = QStringLiteral("BORDERLESS");
        }
        if (mode == "SPAN_ALL") {
            return QStringLiteral("ALL");
        }
        if (mode == "BORDERLESS") {
            return QStringLiteral("DESKTOP");
        }
        const bool fullscreen = mode == "FULLSCREEN";
        QStringList entries;
        for (const QString &size : resolutionList(resolution)) {
            if (size == "DESKTOP") {
                entries += fullscreen ? QStringLiteral("DESKTOP_FULL") : QStringLiteral("DESKTOP");
            } else {
                entries += size + (fullscreen ? QStringLiteral("x32") : QStringLiteral("w32"));
            }
        }
        return entries.join(QLatin1Char(' '));
    }

    // keeperfx.cfg for an engine from before DISPLAY_MODE and RESOLUTION (going back to the stable
    // release from an alpha that has them): those engines read only INGAME_RES, and without one
    // fall back to their own defaults (copied in from the release's copy) instead of what the player
    // chose. So with no INGAME_RES, the new keys are written back as INGAME_RES, and FRONTEND_RES (if
    // there is none) gets the menus and movies the same entry, as the engine with the new keys shows
    // them in the game's window; then the new keys go.
    inline Change restoreLegacy(QSettings &cfg)
    {
        if (cfg.contains("INGAME_RES") || (!cfg.contains("DISPLAY_MODE") && !cfg.contains("RESOLUTION"))) {
            return Change::None;
        }
        const QString ingameRes = legacyResolutions(cfg.value("DISPLAY_MODE").toString(), cfg.value("RESOLUTION").toString());
        cfg.setValue("INGAME_RES", ingameRes);
        if (!cfg.contains("FRONTEND_RES")) {
            const QString first = words(ingameRes).first();
            cfg.setValue("FRONTEND_RES", QString("640x480w32 %1 %1").arg(first));
        }
        cfg.remove("DISPLAY_MODE");
        cfg.remove("RESOLUTION");
        return Change::Restored;
    }

}
