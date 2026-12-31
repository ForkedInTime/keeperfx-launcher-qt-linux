// Tests for the Installed tab's scan (installedscan.h).
//
// The bugs these exist for:
// - A campaign's "<name>_*" folders (necro_lnd/, necro_cfgs/...) were not part of
//   its entry, so Uninstall left them behind and the install record listed them
//   as a stray "Map" of their own.
// - A Workshop copy of a campaign the game ships records every file it found
//   identical inside that campaign's folder; listed as an item of its own, its
//   Uninstall emptied the campaign the game ships.
// And what must not change: a folder another campaign uses (a dozen campaigns use
// keeporig_lnd/) stays when the campaign it is named for is uninstalled, and a
// Workshop map added to the Standard pack is still an item of its own.
//
// Build and run:
//   tests/run.sh
#include "../src/installedscan.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

static int g_failures = 0;

static void expect(bool ok, const char *what)
{
	std::printf(ok ? "  ok   %s\n" : "  FAIL %s\n", what);
	if (!ok) ++g_failures;
}

static void touch(const QString &path, const QByteArray &content = "x")
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	if (f.open(QIODevice::WriteOnly)) { f.write(content); f.close(); }
}

static const InstalledEntry *find(const QVector<InstalledEntry> &all, const QString &kind, const QString &name)
{
	for (const InstalledEntry &e : all) {
		if (e.kind == kind && e.name == name) return &e;
	}
	return nullptr;
}

// Entries of any kind with this name: a record's stray entry may be listed as a
// Campaign or as a Map, depending on where its files are.
static int count_named(const QVector<InstalledEntry> &all, const QString &name)
{
	int n = 0;
	for (const InstalledEntry &e : all) {
		if (e.name == name) ++n;
	}
	return n;
}

static int count_kind(const QVector<InstalledEntry> &all, const QString &kind)
{
	int n = 0;
	for (const InstalledEntry &e : all) {
		if (e.kind == kind) ++n;
	}
	return n;
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir tmp;
	if (!tmp.isValid()) { std::printf("  FAIL no temp dir\n"); return 1; }
	const QString game = tmp.path();

	// The original campaign, as the game ships it.
	touch(game + "/campgns/keeporig.cfg", "NAME = Dungeon Keeper\nLEVELS_LOCATION = campgns/keeporig\n"
	                                      "LAND_LOCATION = campgns/keeporig_lnd\nENG = campgns/keeporig_eng/dkmap.dat\n");
	touch(game + "/campgns/keeporig/map00001.dat");
	touch(game + "/campgns/keeporig_lnd/rgmap01.raw");
	touch(game + "/campgns/keeporig_eng/dkmap.dat");
	touch(game + "/campgns/keeporig_ger/dkmap.dat"); // used by no other campaign here

	// A Workshop campaign that uses keeporig's land view and English text.
	touch(game + "/campgns/blue.cfg", "NAME = The Blue Campaign\nLEVELS_LOCATION = campgns/blue\n"
	                                  "LAND_LOCATION = campgns/keeporig_lnd\nENG = campgns\\keeporig_eng\\dkmap.dat\n");
	touch(game + "/campgns/blue/map00001.dat");

	// The Necromancer: its own folders, all named for it.
	touch(game + "/campgns/necro.cfg", "NAME = The Necromancer\nLEVELS_LOCATION = campgns/necro\n"
	                                   "LAND_LOCATION = campgns/necro_lnd\nCONFIGS_LOCATION = campgns/necro_cfgs\n");
	touch(game + "/campgns/necro/map00001.dat");
	touch(game + "/campgns/necro_lnd/rgmap01.raw");
	touch(game + "/campgns/necro_cfgs/rules.cfg");

	// Two campaigns whose names share a prefix.
	touch(game + "/campgns/sapphire.cfg", "NAME = Sapphire\n");
	touch(game + "/campgns/sapphire/map00001.dat");
	touch(game + "/campgns/sapphire_eng/text.dat");
	touch(game + "/campgns/sapphire_realms.cfg", "NAME = Sapphire Realms\n");
	touch(game + "/campgns/sapphire_realms/map00001.dat");
	touch(game + "/campgns/sapphire_realms_cfg/rules.cfg");

	// A campaign the game ships, and the Standard pack.
	touch(game + "/campgns/ancntkpr.cfg", "NAME = Ancient Keeper\n");
	touch(game + "/campgns/ancntkpr/map00001.dat");
	touch(game + "/levels/standard.cfg", "NAME = Standard\nLEVELS_LOCATION = levels/standard\n");
	touch(game + "/levels/standard/map00001.dat");

	{
		const QVector<InstalledEntry> all = scanInstalled(game);
		const InstalledEntry *necro = find(all, "Campaign", "The Necromancer");
		expect(necro && !necro->stock, "The Necromancer is listed, as the player's");
		expect(necro && necro->relPaths.contains("campgns/necro_lnd") && necro->relPaths.contains("campgns/necro_cfgs"),
			"a campaign's own <name>_* folders are part of it");

		const InstalledEntry *orig = find(all, "Campaign", "Dungeon Keeper");
		expect(orig && orig->stock, "the original campaign is stock");
		expect(orig && !orig->relPaths.contains("campgns/keeporig_lnd") && !orig->relPaths.contains("campgns/keeporig_eng"),
			"a folder another campaign uses stays when the one it is named for is uninstalled");
		expect(orig && orig->relPaths.contains("campgns/keeporig_ger"),
			"a folder named for it that nothing else uses is part of it");

		const InstalledEntry *blue = find(all, "Campaign", "The Blue Campaign");
		expect(blue && !blue->relPaths.contains("campgns/keeporig_lnd"),
			"a campaign does not own the folders it borrows");

		const InstalledEntry *sapphire = find(all, "Campaign", "Sapphire");
		const InstalledEntry *realms = find(all, "Campaign", "Sapphire Realms");
		expect(sapphire && sapphire->relPaths.contains("campgns/sapphire_eng")
			&& !sapphire->relPaths.contains("campgns/sapphire_realms")
			&& !sapphire->relPaths.contains("campgns/sapphire_realms_cfg"),
			"a longer-named campaign's folders are not the shorter one's");
		expect(realms && realms->relPaths.contains("campgns/sapphire_realms_cfg"),
			"the longer-named campaign keeps its own");

		expect(count_kind(all, "Map") == 0, "no install records: no stray Map entries");
	}

	{
		// The stock list is the 14 campaigns the game ships.
		touch(game + "/campgns/hjourney.cfg", "NAME = Heroes' Journey\n");
		touch(game + "/campgns/tempkpr.cfg", "NAME = Tempest Keeper\n");
		const QVector<InstalledEntry> all = scanInstalled(game);
		const InstalledEntry *hj = find(all, "Campaign", "Heroes' Journey");
		const InstalledEntry *tk = find(all, "Campaign", "Tempest Keeper");
		expect(hj && hj->stock, "Heroes' Journey, bundled since 6328, is stock");
		expect(tk && !tk->stock, "Tempest Keeper, a Workshop campaign, is the player's");
		QFile::remove(game + "/campgns/hjourney.cfg");
		QFile::remove(game + "/campgns/tempkpr.cfg");
	}

	// Install records.
	InstallRecord necroRec;
	necroRec.id = "691";
	necroRec.name = "The Necromancer";
	necroRec.files = {"campgns/necro.cfg", "campgns/necro/map00001.dat", "campgns/necro_lnd/rgmap01.raw",
	                  "campgns/necro_cfgs/rules.cfg"};
	expect(save_install_record(game, necroRec), "record: The Necromancer");

	InstallRecord copyRec; // a Workshop copy of a campaign the game ships: all kept-identical files
	copyRec.id = "363";
	copyRec.name = "Ancient Keeper";
	copyRec.files = {"campgns/ancntkpr.cfg", "campgns/ancntkpr/map00001.dat"};
	expect(save_install_record(game, copyRec), "record: a Workshop copy of a shipped campaign");

	InstallRecord blueRec; // ships identical copies of the keeporig folders it uses
	blueRec.id = "490";
	blueRec.name = "The Blue Campaign";
	blueRec.files = {"campgns/blue.cfg", "campgns/blue/map00001.dat", "campgns/keeporig_lnd/rgmap01.raw"};
	expect(save_install_record(game, blueRec), "record: a campaign carrying keeporig's land view");

	InstallRecord mapRec; // a Workshop map added to the Standard pack
	touch(game + "/levels/standard/map27194.dat");
	mapRec.id = "870";
	mapRec.name = "6th Haven Siege";
	mapRec.files = {"levels/standard/map27194.dat"};
	expect(save_install_record(game, mapRec), "record: a map added to the Standard pack");

	{
		const QVector<InstalledEntry> all = scanInstalled(game);
		expect(count_named(all, "The Necromancer") == 1, "a campaign's <name>_* folders are no stray item of their own");
		expect(count_named(all, "Ancient Keeper") == 1,
			"a Workshop copy of a shipped campaign is no item whose Uninstall would empty it");
		expect(count_named(all, "The Blue Campaign") == 1, "keeporig's folders carried by another campaign are no stray item");
		const InstalledEntry *map = find(all, "Map", "6th Haven Siege");
		expect(map && map->relPaths == QStringList{"levels/standard/map27194.dat"},
			"a Workshop map added to the Standard pack is still an item of its own");
		expect(count_kind(all, "Map") == 1, "and it is the only Map entry");
	}

	// Folders other add-ons use, however they point at them.
	QTemporaryDir tmp2;
	const QString g2 = tmp2.path();
	touch(g2 + "/campgns/lender.cfg", "NAME = Lender\nLEVELS_LOCATION = campgns/lender\n");
	touch(g2 + "/campgns/lender/map00001.dat");
	touch(g2 + "/campgns/lender/text_eng.dat");
	touch(g2 + "/campgns/lender_lnd/rgmap01.raw");
	touch(g2 + "/campgns/lender_media/intro.smk");
	touch(g2 + "/campgns/lender_cfgs/rules.cfg");
	// Post Ancient Keeper reads its text from ancntkpr/; this one does the same, and
	// names its land view the other way the game accepts, without "=".
	touch(g2 + "/campgns/borrower.cfg", "NAME = Borrower\nENG = campgns/lender/text_eng.dat\n"
	                                    "LAND_LOCATION\tcampgns/lender_lnd\n");
	touch(g2 + "/levels/pack.cfg", "NAME = Pack\nMEDIA_LOCATION = campgns/lender_media\n");
	// A .cfg named in another case than its folder.
	touch(g2 + "/campgns/Tyraels_realms.cfg", "NAME = Tyraels Realms\n");
	touch(g2 + "/campgns/tyraels_realms/map00001.dat");
	touch(g2 + "/campgns/tyraels_realms_lnd/rgmap01.raw");
	touch(g2 + "/campgns/ancntkpr.cfg", "NAME = Ancient Keeper\n");
	touch(g2 + "/campgns/ancntkpr/map00001.dat");
	touch(g2 + "/campgns/ancntkpr_eng/speech01.wav");
	{
		const QVector<InstalledEntry> all = scanInstalled(g2);
		const InstalledEntry *lender = find(all, "Campaign", "Lender");
		expect(lender && !lender->relPaths.contains("campgns/lender"),
			"a campaign's own folder another campaign reads from stays");
		expect(lender && !lender->relPaths.contains("campgns/lender_lnd"),
			"a folder another .cfg names as \"KEY value\", without \"=\", stays");
		expect(lender && !lender->relPaths.contains("campgns/lender_media"), "a folder a map pack uses stays");
		expect(lender && lender->relPaths.contains("campgns/lender_cfgs"), "and the one nothing else uses goes with it");
		const InstalledEntry *tyr = find(all, "Campaign", "Tyraels Realms");
		expect(tyr && tyr->relPaths.contains("campgns/tyraels_realms") && tyr->relPaths.contains("campgns/tyraels_realms_lnd"),
			"a campaign's folder is found whatever the case of its .cfg's name");
	}
	{
		// A record from this launcher names only what its install created inside a
		// shipped campaign: that is the item's, and Uninstall takes just that.
		InstallRecord added;
		added.id = "363";
		added.name = "Ancient Keeper (Workshop)";
		added.files = {"campgns/ancntkpr_eng/speech01.wav"};
		added.stockListVersion = kStockCampaignsVersion;
		expect(save_install_record(g2, added), "record: a Workshop copy's additions to a shipped campaign");
		const QVector<InstalledEntry> all = scanInstalled(g2);
		const InstalledEntry *copy = find(all, "Campaign", "Ancient Keeper (Workshop)");
		expect(copy && copy->relPaths == QStringList{"campgns/ancntkpr_eng/speech01.wav"},
			"what a new install added inside a shipped campaign is listed, and only that");
		expect(copy && !copy->stock, "as a campaign from the Workshop, not as a map");
		expect(!find(all, "Map", "Ancient Keeper (Workshop)"), "and not also as a map");
		const InstalledEntry *stock = find(all, "Campaign", "Ancient Keeper");
		expect(stock && stock->stock, "and the shipped campaign is still listed as stock");
	}
	{
		// A record made against an older stock list may name files of a campaign
		// that joined the list since, as Heroes' Journey did: they stay the campaign's.
		InstallRecord older;
		older.id = "900";
		older.name = "Before the list grew";
		older.files = {"campgns/ancntkpr/map00001.dat"};
		older.stockListVersion = kStockCampaignsVersion + 1; // any other version
		expect(save_install_record(g2, older), "record: made against another stock list");
		expect(count_named(scanInstalled(g2), "Before the list grew") == 0,
			"a record made against another stock list names no shipped campaign's files as its own");
	}
	{
		expect(in_stock_campaign_tree("campgns/ancntkpr.cfg") && in_stock_campaign_tree("campgns/ancntkpr/map00001.dat")
			&& in_stock_campaign_tree("campgns/KEEPORIG_lnd/rgmap01.raw"),
			"in_stock_campaign_tree: a shipped campaign's .cfg, folder and named folders");
		expect(!in_stock_campaign_tree("campgns/necro/map00001.dat") && !in_stock_campaign_tree("campgns/ancntkpr2.cfg")
			&& !in_stock_campaign_tree("levels/standard/map00001.dat"),
			"in_stock_campaign_tree: nothing else");
	}

	if (g_failures > 0) {
		std::printf("\n%d installed-scan test(s) FAILED.\n", g_failures);
		return 1;
	}
	std::printf("\nAll installed-scan tests passed.\n");
	return 0;
}
