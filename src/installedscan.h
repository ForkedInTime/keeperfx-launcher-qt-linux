#pragma once
/******************************************************************************/
// What the Installed tab lists: the add-ons found in a game folder.
//
// Header-only and QtCore-only so tests/test_installedscan.cpp can exercise it
// without linking the launcher.
/******************************************************************************/
#include "installrecord.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QVector>
#include <utility> // std::as_const

// An add-on found in the install. relPaths are gameRoot-relative files/dirs that
// together make up the item (moved as a unit on uninstall). kind is a stable
// English key ("Campaign"/"Map pack"/"Map"/"Mod") used for filtering.
struct InstalledEntry {
    QString name;
    QString kind;
    bool stock = false;
    QStringList relPaths;
};

// Campaigns and map packs that ship WITH KeeperFX 1.4.x (stock). Removing these
// is allowed but clearly labelled + reversible; they must never be treated as
// user content that can be silently deleted. Basenames of the .cfg files.
//
// Exactly the campaigns the game's download ships: the engine repository's
// campgns/*.cfg, 14 of them since Heroes' Journey (hjourney) was bundled in
// 1.4.0.6328. Another Dungeon (anthrdunj) and Tempest Keeper (tempkpr) were
// listed here from the start but never shipped; both are Workshop campaigns, and
// a player who installs either must see it as theirs.
// Add 1 to kStockCampaignsVersion with every campaign added to the list: a record
// made before then may name that campaign's files (see InstallRecord::stockListVersion).
inline constexpr int kStockCampaignsVersion = 1;
inline const QStringList kStockCampaigns = {
    "ami2019", "ancntkpr", "burdnimp", "dzjr06lv", "hjourney", "jdkmaps8", "keeporig",
    "lqizgood", "origplus", "postanck", "pstunded", "revlord", "twinkprs", "undedkpr"};
inline const QStringList kStockLevelCfgs = {
    "classic", "deepdngn", "legacy", "lostlvls", "standard", "personal"};

// Read "KEY = value" from a KeeperFX .cfg/.lof (case-insensitive key, ';'/'#' comments).
inline QString cfgValue(const QString &path, const QString &key)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) {
            continue;
        }
        const int eq = line.indexOf('=');
        if (eq <= 0) {
            continue;
        }
        if (line.left(eq).trimmed().compare(key, Qt::CaseInsensitive) == 0) {
            return line.mid(eq + 1).trimmed();
        }
    }
    return QString();
}

// The campgns/ folders a campaign or map pack .cfg points at: the first path
// component after "campgns/" of every value that starts with it (LEVELS_LOCATION,
// LAND_LOCATION, CREATURES_LOCATION, CONFIGS_LOCATION, MEDIA_LOCATION, the language
// lines...). The game takes "KEY = value" and "KEY value" alike.
inline QSet<QString> campaign_referenced_dirs(const QString &cfgPath)
{
    QSet<QString> out;
    QFile file(cfgPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return out;
    }
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) {
            continue;
        }
        int keyEnd = 0;
        while (keyEnd < line.size() && (line[keyEnd].isLetterOrNumber() || line[keyEnd] == '_')) {
            ++keyEnd;
        }
        if (keyEnd == 0) {
            continue;
        }
        QString value = line.mid(keyEnd).trimmed();
        if (value.startsWith('=')) {
            value = value.mid(1).trimmed();
        }
        value.replace('\\', '/');
        if (!value.startsWith(QStringLiteral("campgns/"), Qt::CaseInsensitive)) {
            continue;
        }
        const QString top = value.mid(8).section('/', 0, 0).trimmed();
        if (!top.isEmpty()) {
            out.insert(top.toLower());
        }
    }
    return out;
}

// The "<base>_*" folders beside campgns/<base>/ that are named for campaign <base>
// (keeporig_lnd/, necro_cfgs/ and so on): not one that is, or is named for, a
// longer-named campaign -- sapphire_realms_cfg is sapphire_realms', not sapphire's.
inline QStringList campaign_named_dirs(const QString &campgnsDir, const QString &base,
                                       const QStringList &allBases)
{
    QStringList out;
    const QStringList sibs = QDir(campgnsDir).entryList(QStringList{base + "_*"},
                                                        QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &sib : sibs) {
        bool longer = false;
        for (const QString &b : allBases) {
            if (b.size() > base.size()
                && (sib.compare(b, Qt::CaseInsensitive) == 0
                    || sib.startsWith(b + "_", Qt::CaseInsensitive))) {
                longer = true;
                break;
            }
        }
        if (!longer) {
            out << sib;
        }
    }
    return out;
}

// Whether a game-relative path is part of a campaign the game ships, by name:
// campgns/<stock>.cfg, campgns/<stock>/... or campgns/<stock>_*/...
inline bool in_stock_campaign_tree(const QString &rel)
{
    if (!rel.startsWith(QStringLiteral("campgns/"), Qt::CaseInsensitive)) {
        return false;
    }
    const QString top = rel.mid(8).section('/', 0, 0);
    for (const QString &b : kStockCampaigns) {
        if (top.compare(b, Qt::CaseInsensitive) == 0 || top.compare(b + ".cfg", Qt::CaseInsensitive) == 0
            || top.startsWith(b + "_", Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

inline QVector<InstalledEntry> scanInstalled(const QString &gameRoot)
{
    QVector<InstalledEntry> out;
    // Files of an entry that recorded installs must not claim as an item of their
    // own; see the install-record step at the end.
    QStringList covered;    // non-stock entries' paths, and what lies under them
    QStringList stockTrees; // stock campaigns' folders, and what lies under them
    QStringList stockOwn;   // stock entries' own paths, matched exactly

    // Campaigns: campgns/<base>.cfg, campgns/<base>/ and the "<base>_*" folders
    // named for it. Many campaigns use another's folders -- a dozen use
    // keeporig_lnd/ and keeporig's language folders, and Post Ancient Keeper reads
    // its text from ancntkpr/ -- so a folder another campaign's or a map pack's .cfg
    // points at is not moved by an uninstall of the one it is named for. It is still
    // that campaign's for the install record.
    const QString campgnsDir = gameRoot + "/campgns";
    const QStringList campCfgs = QDir(campgnsDir).entryList(QStringList{"*.cfg"}, QDir::Files);
    const QStringList campDirs = QDir(campgnsDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QStringList bases;
    QVector<QSet<QString>> refs;
    for (const QString &cfg : campCfgs) {
        bases << QFileInfo(cfg).completeBaseName();
        refs << campaign_referenced_dirs(campgnsDir + "/" + cfg);
    }
    QSet<QString> packRefs;
    for (const QString &cfg : QDir(gameRoot + "/levels").entryList(QStringList{"*.cfg"}, QDir::Files)) {
        packRefs.unite(campaign_referenced_dirs(gameRoot + "/levels/" + cfg));
    }
    const auto usedByAnother = [&](int self, const QString &dir) {
        const QString key = dir.toLower();
        if (packRefs.contains(key)) {
            return true;
        }
        for (int j = 0; j < refs.size(); ++j) {
            if (j != self && refs[j].contains(key)) {
                return true;
            }
        }
        return false;
    };
    for (int i = 0; i < campCfgs.size(); ++i) {
        const QString &cfg = campCfgs[i];
        const QString &base = bases[i];
        InstalledEntry e;
        e.kind = "Campaign";
        e.stock = kStockCampaigns.contains(base, Qt::CaseInsensitive);
        e.name = cfgValue(campgnsDir + "/" + cfg, "NAME");
        if (e.name.isEmpty()) {
            e.name = base;
        }
        e.relPaths << "campgns/" + cfg;
        // The campaign's own folder: the same name as its .cfg, in any case
        // (Tyraels_realms.cfg beside tyraels_realms/); the exact name first.
        QStringList dirs;
        if (campDirs.contains(base)) {
            dirs << base;
        } else {
            for (const QString &d : campDirs) {
                if (d.compare(base, Qt::CaseInsensitive) == 0) {
                    dirs << d;
                    break;
                }
            }
        }
        dirs << campaign_named_dirs(campgnsDir, base, bases);
        QStringList trees;
        for (const QString &dir : std::as_const(dirs)) {
            trees << "campgns/" + dir;
            if (!usedByAnother(i, dir)) {
                e.relPaths << "campgns/" + dir;
            }
        }
        (e.stock ? stockTrees : covered) << trees;
        out << e;
    }
    // Map packs: levels/*.cfg (+ the folders it references)
    const QStringList packCfgs = QDir(gameRoot + "/levels").entryList(QStringList{"*.cfg"}, QDir::Files);
    for (const QString &cfg : packCfgs) {
        const QString base = QFileInfo(cfg).completeBaseName();
        InstalledEntry e;
        e.kind = "Map pack";
        e.stock = kStockLevelCfgs.contains(base, Qt::CaseInsensitive);
        const QString cfgPath = gameRoot + "/levels/" + cfg;
        e.name = cfgValue(cfgPath, "NAME");
        if (e.name.isEmpty()) {
            e.name = base;
        }
        e.relPaths << "levels/" + cfg;
        for (const char *key : {"LEVELS_LOCATION", "CREATURES_LOCATION",
                                   "CONFIGS_LOCATION", "MEDIA_LOCATION"}) {
            const QString loc = cfgValue(cfgPath, key);
            if (!loc.isEmpty() && QFileInfo(gameRoot + "/" + loc).isDir()) {
                e.relPaths << loc;
            }
        }
        out << e;
    }
    // Standalone maps: levels/personal/map*.lof (always user content)
    const QString personalDir = gameRoot + "/levels/personal";
    const QStringList lofs = QDir(personalDir).entryList(QStringList{"map*.lof"}, QDir::Files);
    for (const QString &lof : lofs) {
        const QString stem = QFileInfo(lof).completeBaseName(); // map00225
        InstalledEntry e;
        e.kind = "Map";
        e.stock = false;
        e.name = cfgValue(personalDir + "/" + lof, "NAME_TEXT");
        if (e.name.isEmpty()) {
            e.name = QObject::tr("Personal map %1").arg(stem);
        }
        const QStringList mapFiles = QDir(personalDir).entryList(QStringList{stem + ".*"}, QDir::Files);
        for (const QString &f : mapFiles) {
            e.relPaths << "levels/personal/" + f;
        }
        out << e;
    }
    // Mods: mods/*/ (always user content; the Mod Manager owns these too)
    const QStringList modDirs = QDir(gameRoot + "/mods").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &m : modDirs) {
        InstalledEntry e;
        e.kind = "Mod";
        e.stock = false;
        e.name = cfgValue(gameRoot + "/mods/" + m + "/mod.cfg", "Name");
        if (e.name.isEmpty()) {
            e.name = m;
        }
        e.relPaths << "mods/" + m;
        out << e;
    }
    // What the scans above cannot see: an add-on that added files to something else,
    // above all a Workshop map, which ships as levels/standard/mapNNNNN.* -- an
    // addition to the stock Standard pack, not a pack, campaign, personal map or mod
    // of its own. The install record names the files each install created; those no
    // add-on entry above already covers are the item, listed under its Workshop name.
    // Stock map packs do not count: the Standard pack's entry names all of
    // levels/standard, the very folder such a map was added to, so its paths are
    // matched exactly, never as folders.
    // A stock entry's own files are never the item's either: an archive that carries a
    // byte-identical copy of, say, levels/standard.cfg has it recorded as kept
    // (copytree.h), and Uninstall would take the Standard pack's cfg with the map.
    // Nor is anything inside a stock campaign's folders that a record names unless
    // it was made against this stock list: an earlier launcher recorded every file a
    // Workshop copy of a shipped campaign (Ancient Keeper, Heroes' Journey...) found
    // identical there, and as an item of its own its Uninstall would empty the
    // campaign the game ships. A record made against this list names only what its
    // install created there, so those files are its own: a copy of Ancient Keeper
    // adds some 30 speech files.
    for (const InstalledEntry &e : std::as_const(out)) {
        if (e.kind == "Campaign") {
            if (e.stock) {
                stockOwn << e.relPaths;
            } else {
                covered << e.relPaths;
            }
        } else {
            (e.stock ? stockOwn : covered) << e.relPaths;
        }
    }
    for (const InstallRecord &rec : load_install_records(gameRoot)) {
        QStringList own;
        for (const QString &rel : install_record_present(gameRoot, rec)) {
            if (!install_record_covered(rel, covered) && !stockOwn.contains(rel)
                && (rec.stockListVersion == kStockCampaignsVersion
                    || !install_record_covered(rel, stockTrees))) {
                own << rel;
            }
        }
        if (own.isEmpty()) {
            continue;
        }
        InstalledEntry e;
        // Files only inside campgns/ are a Workshop copy's additions to a campaign (a
        // copy of Ancient Keeper or Heroes' Journey): listed as the campaign it is.
        bool inCampaigns = true;
        for (const QString &rel : std::as_const(own)) {
            if (!rel.startsWith(QStringLiteral("campgns/"), Qt::CaseInsensitive)) {
                inCampaigns = false;
                break;
            }
        }
        e.kind = inCampaigns ? "Campaign" : "Map";
        e.stock = false;
        e.name = rec.name;
        e.relPaths = own;
        out << e;
    }
    return out;
}
