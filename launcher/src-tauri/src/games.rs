//! The games the recompiler supports, and identifying a game folder: its executable
//! (`game.exe`, or `launcher.exe` on some Type X games) is matched by its PE header's
//! image size and entry point, as the Android app does (runtime/src/launcher.c).
use serde::Serialize;
use std::fs::File;
use std::io::Read;
use std::path::{Path, PathBuf};

/// A gamepad layout offered for a game: an `X2_PAD` line (empty = the game's default).
#[derive(Serialize, Clone, Copy)]
pub struct Layout {
    pub id: &'static str,
    pub label: &'static str,
    pub pad: &'static str,
}

#[derive(Serialize, Clone, Copy)]
pub struct Game {
    /// `games/<id>` in the repository; also the build folder's name.
    pub id: &'static str,
    pub title: &'static str,
    pub board: &'static str,
    pub year: u16,
    pub publisher: &'static str,
    /// PE SizeOfImage and AddressOfEntryPoint (RVA + image base, as x2recomp records it).
    #[serde(skip)]
    pub size: u32,
    #[serde(skip)]
    pub entry: u32,
    pub layouts: &'static [Layout],
    /// A game ported to Linux as its own program (not recompiled): the script in its folder that
    /// starts it. Such a game is always ready to play and has no build, export or online play.
    pub script: Option<&'static str>,
}

const DEFAULT: Layout = Layout { id: "default", label: "Game default", pad: "" };
const KOF: &[Layout] = &[
    DEFAULT,
    Layout { id: "stick-kof", label: "8-button stick (L1 / L2 rows): A C over B D", pad: "l1=a,west=c,north=cd,r1=bcd,l2=b,south=d,east=ab,r2=abc" },
];
const SF4: &[Layout] = &[
    DEFAULT,
    Layout { id: "stick-sf4", label: "8-button stick: L1 / L2 all punches / kicks", pad: "l1=123,west=1,north=2,r1=3,l2=456,south=4,east=5,r2=6" },
];
const BLAZBLUE: &[Layout] = &[
    DEFAULT,
    Layout { id: "stick-bb", label: "8-button stick, Type B panel", pad: "l1=1,west=2,north=3,r1=123,l2=4,south=23,east=12,r2=1234" },
];
const SSE: &[Layout] = &[
    DEFAULT,
    Layout { id: "stick-sse", label: "8-button stick: A B C over R", pad: "l1=1,west=2,north=3,r1=123,l2=4,south=23,east=12,r2=1234" },
];
const GOKETSUJI: &[Layout] = &[
    DEFAULT,
    Layout { id: "stick-gok", label: "8-button stick (L1 / L2 rows): punches over kicks", pad: "l1=1,west=2,north=25,r1=245,l2=4,south=5,east=14,r2=124" },
];

const CAPCOM: &[Layout] = &[
    Layout { id: "default", label: "Capcom: X Y RB punches, A B RT kicks", pad: "west=1,north=2,r1=3,south=4,east=5,r2=6,l1=-,l2=-,l3=-,r3=-" },
    Layout { id: "stick-sf4", label: "8-button stick: L1 / L2 all punches / kicks", pad: "l1=123,west=1,north=2,r1=3,l2=456,south=4,east=5,r2=6" },
];

const PLAIN: &[Layout] = &[DEFAULT];

pub const GAMES: &[Game] = &[
    Game { id: "kof12", title: "The King of Fighters XII", board: "Type X2", year: 2009, publisher: "SNK Playmore", size: 0x2ec000, entry: 0x5f120b, layouts: KOF, script: None },
    Game { id: "kof13", title: "The King of Fighters XIII", board: "Type X2", year: 2010, publisher: "SNK Playmore", size: 0x3a7000, entry: 0x549992, layouts: KOF, script: None },
    Game { id: "kof13cl", title: "The King of Fighters XIII Climax", board: "Type X2", year: 2012, publisher: "SNK Playmore", size: 0x2442000, entry: 0x521af3, layouts: KOF, script: None },
    Game { id: "ssf4ae", title: "Super Street Fighter IV Arcade Edition", board: "Type X2", year: 2010, publisher: "Capcom", size: 0x7f4000, entry: 0x5e2719, layouts: SF4, script: None },
    Game { id: "bbcs", title: "BlazBlue: Continuum Shift", board: "Type X2", year: 2009, publisher: "Arc System Works", size: 0xc22000, entry: 0x557219, layouts: BLAZBLUE, script: None },
    Game { id: "bbct", title: "BlazBlue: Calamity Trigger", board: "Type X2", year: 2008, publisher: "Arc System Works", size: 0x714000, entry: 0x4d703e, layouts: BLAZBLUE, script: None },
    Game { id: "kof98um", title: "The King of Fighters '98 Ultimate Match", board: "Type X", year: 2008, publisher: "SNK Playmore", size: 0x18e5000, entry: 0x5b5250, layouts: KOF, script: None },
    Game { id: "kofmira", title: "The King of Fighters: Maximum Impact Regulation A", board: "Type X2", year: 2007, publisher: "SNK Playmore", size: 0x1c3b000, entry: 0x79aba1, layouts: KOF, script: None },
    Game { id: "sse", title: "Samurai Shodown: Edge of Destiny", board: "Type X2", year: 2008, publisher: "SNK Playmore", size: 0x3344000, entry: 0x4d9fa0, layouts: SSE, script: None },
    Game { id: "goketsuji", title: "Gouketsuji Ichizoku Matsuri Senzo Kuyou", board: "Type X2", year: 2012, publisher: "Atlus", size: 0x106a6000, entry: 0x40390a, layouts: GOKETSUJI, script: None },
    Game { id: "kof2002um", title: "The King of Fighters 2002 Unlimited Match", board: "Type X2", year: 2011, publisher: "SNK Playmore", size: 0xbe3b000, entry: 0x776987, layouts: KOF, script: None },
    Game { id: "kof98umfe", title: "The King of Fighters '98 Ultimate Match Final Edition", board: "Type X2", year: 2011, publisher: "SNK Playmore", size: 0x1a0c000, entry: 0x41f546, layouts: KOF, script: None },
    Game { id: "hsf2", title: "Hyper Street Fighter II: The Anniversary Edition", board: "NESiCAxLive", year: 2014, publisher: "Capcom", size: 0x39f0000, entry: 0xada0a2, layouts: CAPCOM, script: None },
    Game { id: "aquapazza", title: "Aquapazza: Aquaplus Dream Match", board: "NESiCAxLive", year: 2011, publisher: "Aquaplus / Examu", size: 0x4f6000, entry: 0x54dc46, layouts: BLAZBLUE, script: None },
    Game { id: "ikaruga", title: "Ikaruga", board: "NESiCAxLive", year: 2013, publisher: "Treasure", size: 0x581000, entry: 0x4cd2f2, layouts: PLAIN, script: None },
    Game { id: "chaoscode", title: "Chaos Code", board: "NESiCAxLive", year: 2011, publisher: "FK Digital / Arc System Works", size: 0x38e000, entry: 0x4c793d, layouts: BLAZBLUE, script: None },
    Game { id: "vsav", title: "Vampire Savior: The Lord of Vampire", board: "NESiCAxLive", year: 2014, publisher: "Capcom", size: 0x37c0000, entry: 0xaeca42, layouts: CAPCOM, script: None },
    Game { id: "sfiii3", title: "Street Fighter III 3rd Strike: Fight for the Future", board: "NESiCAxLive", year: 2014, publisher: "Capcom", size: 0x57ea000, entry: 0xa8c1fa, layouts: CAPCOM, script: None },
    Game { id: "sfz3", title: "Street Fighter Zero 3", board: "NESiCAxLive", year: 2014, publisher: "Capcom", size: 0x37e0000, entry: 0xb1325f, layouts: CAPCOM, script: None },
    Game { id: "yatagarasu", title: "Yatagarasu", board: "NESiCAxLive", year: 2013, publisher: "Yatagarasu team / Nesica", size: 0x4d8000, entry: 0x669bfd, layouts: BLAZBLUE, script: None },
    Game { id: "eneins", title: "En-Eins Perfektewelt", board: "NESiCAxLive", year: 2012, publisher: "Eolia / Taito", size: 0x19df000, entry: 0x48059c, layouts: BLAZBLUE, script: None },
    Game { id: "raiden3", title: "Raiden III", board: "NESiCAxLive", year: 2011, publisher: "MOSS", size: 0x287000, entry: 0x452f28, layouts: PLAIN, script: None },
    Game { id: "raiden4", title: "Raiden IV", board: "NESiCAxLive", year: 2011, publisher: "MOSS", size: 0x4a95000, entry: 0x4e29f2, layouts: PLAIN, script: None },
    Game { id: "akaikatana", title: "Akai Katana Shin", board: "NESiCAxLive", year: 2012, publisher: "Cave", size: 0x29f3000, entry: 0x44538a, layouts: PLAIN, script: None },
    Game { id: "chaosbreaker", title: "Chaos Breaker", board: "NESiCAxLive", year: 2011, publisher: "Taito", size: 0x1e9000, entry: 0x44b5c6, layouts: BLAZBLUE, script: None },
    Game { id: "rastansaga", title: "Rastan Saga", board: "NESiCAxLive", year: 2014, publisher: "Taito / M2", size: 0xa54000, entry: 0x430822, layouts: PLAIN, script: None },
    Game { id: "rumblefish2", title: "The Rumble Fish 2", board: "NESiCAxLive", year: 2012, publisher: "Dimps", size: 0x6cf000, entry: 0x5ef9b5, layouts: PLAIN, script: None },
    Game { id: "battlefantasia", title: "Battle Fantasia", board: "NESiCAxLive", year: 2011, publisher: "Arc System Works", size: 0x28e000, entry: 0x4ea458, layouts: PLAIN, script: None },
    Game { id: "daemonbride", title: "Daemon Bride: Additional Gain", board: "NESiCAxLive", year: 2011, publisher: "Examu", size: 0x77b000, entry: 0x4f1573, layouts: PLAIN, script: None },
    Game { id: "senjinaleste", title: "Senjin Aleste", board: "ALL.Net P-ras Multi (port natif)", year: 2019, publisher: "M2", size: 0, entry: 0, layouts: PLAIN, script: Some("aleste-deck.sh") },
    Game { id: "gticlub3", title: "GTI Club: Supermini Festa!", board: "Konami PC (TeknoParrot)", year: 2008, publisher: "Konami", size: 0, entry: 0, layouts: PLAIN, script: Some("gticlub-deck.sh") },
    Game { id: "silenthill", title: "Silent Hill: The Arcade", board: "Konami PC (TeknoParrot)", year: 2007, publisher: "Konami", size: 0, entry: 0, layouts: PLAIN, script: Some("silenthill-deck.sh") },
    Game { id: "otomedius", title: "Otomedius", board: "Konami PC (TeknoParrot)", year: 2008, publisher: "Konami", size: 0, entry: 0, layouts: PLAIN, script: Some("otomedius-deck.sh") },
    Game { id: "mga", title: "Metal Gear Arcade", board: "Konami PC (TeknoParrot)", year: 2011, publisher: "Konami", size: 0, entry: 0, layouts: PLAIN, script: Some("mga-deck.sh") },
    // Neo-Geo MVS: native static recompilations (tmcleroy/neogecomp), local play only (online goes through our lobby)
    Game { id: "outrun2sdx", title: "OutRun 2 SP SDX", board: "Sega Lindbergh", year: 2006, publisher: "SEGA", size: 0, entry: 0, layouts: PLAIN, script: Some("outrun2.sh") },
    Game { id: "neo-androdun", title: "Andro Dunos", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("androdun-neo.sh") },
    Game { id: "neo-aof3", title: "Art of Fighting 3", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("aof3-neo.sh") },
    Game { id: "neo-blazstar", title: "Blazing Star", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("blazstar-neo.sh") },
    Game { id: "neo-breakers", title: "Breakers", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("breakers-neo.sh") },
    Game { id: "neo-breakrev", title: "Breakers Revenge", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("breakrev-neo.sh") },
    Game { id: "neo-garou", title: "Garou: Mark of the Wolves", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("garou-neo.sh") },
    Game { id: "neo-kizuna", title: "Kizuna Encounter", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kizuna-neo.sh") },
    Game { id: "neo-magdrop3", title: "Magical Drop III", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("magdrop3-neo.sh") },
    Game { id: "neo-mslug", title: "Metal Slug", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("mslug-neo.sh") },
    Game { id: "neo-mslug2", title: "Metal Slug 2", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("mslug2-neo.sh") },
    Game { id: "neo-mslugx", title: "Metal Slug X", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("mslugx-neo.sh") },
    Game { id: "neo-mslug3", title: "Metal Slug 3", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("mslug3-neo.sh") },
    Game { id: "neo-mslug4", title: "Metal Slug 4", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("mslug4-neo.sh") },
    Game { id: "neo-mslug5", title: "Metal Slug 5", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("mslug5-neo.sh") },
    Game { id: "neo-neodrift", title: "Neo Drift Out: New Technology", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("neodrift-neo.sh") },
    Game { id: "neo-turfmast", title: "Neo Turf Masters", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("turfmast-neo.sh") },
    Game { id: "neo-matrim", title: "Power Instinct Matrimelee", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("matrim-neo.sh") },
    Game { id: "neo-pulstar", title: "Pulstar", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("pulstar-neo.sh") },
    Game { id: "neo-samsho2", title: "Samurai Shodown II", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("samsho2-neo.sh") },
    Game { id: "neo-samsh5sp", title: "Samurai Shodown V Special", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("samsh5sp-neo.sh") },
    Game { id: "neo-sengoku3", title: "Sengoku 3", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("sengoku3-neo.sh") },
    Game { id: "neo-shocktro", title: "Shock Troopers", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("shocktro-neo.sh") },
    Game { id: "neo-strhoop", title: "Street Hoop", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("strhoop-neo.sh") },
    Game { id: "neo-ssideki", title: "Super Sidekicks", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("ssideki-neo.sh") },
    Game { id: "neo-ssideki2", title: "Super Sidekicks 2", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("ssideki2-neo.sh") },
    Game { id: "neo-ssideki3", title: "Super Sidekicks 3", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("ssideki3-neo.sh") },
    Game { id: "neo-ssideki4", title: "The Ultimate 11", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("ssideki4-neo.sh") },
    Game { id: "neo-s1945p", title: "Strikers 1945 Plus", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("s1945p-neo.sh") },
    Game { id: "neo-sdodgeb", title: "Super Dodge Ball", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("sdodgeb-neo.sh") },
    Game { id: "neo-kof94", title: "The King of Fighters '94", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof94-neo.sh") },
    Game { id: "neo-kof94te", title: "The King of Fighters '94: Team Edit Edition", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof94te-neo.sh") },
    Game { id: "neo-kof95", title: "The King of Fighters '95", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof95-neo.sh") },
    Game { id: "neo-kof96", title: "The King of Fighters '96", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof96-neo.sh") },
    Game { id: "neo-kof97", title: "The King of Fighters '97", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof97-neo.sh") },
    Game { id: "neo-kof98", title: "The King of Fighters '98", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof98-neo.sh") },
    Game { id: "neo-kof99", title: "The King of Fighters '99", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof99-neo.sh") },
    Game { id: "neo-kof2000", title: "The King of Fighters 2000", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof2000-neo.sh") },
    Game { id: "neo-kof2001", title: "The King of Fighters 2001", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof2001-neo.sh") },
    Game { id: "neo-kof2002", title: "The King of Fighters 2002", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof2002-neo.sh") },
    Game { id: "neo-kof2003", title: "The King of Fighters 2003", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("kof2003-neo.sh") },
    Game { id: "neo-svc", title: "SNK vs. Capcom: SVC Chaos", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("svc-neo.sh") },
    Game { id: "neo-rotd", title: "Rage of the Dragons", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("rotd-neo.sh") },
    Game { id: "neo-lastblad", title: "The Last Blade", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("lastblad-neo.sh") },
    Game { id: "neo-lastbld2", title: "The Last Blade 2", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("lastbld2-neo.sh") },
    Game { id: "neo-twinspri", title: "Twinkle Star Sprites", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("twinspri-neo.sh") },
    Game { id: "neo-wakuwak7", title: "Waku Waku 7", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("wakuwak7-neo.sh") },
    Game { id: "neo-wjammers", title: "Windjammers", board: "Neo-Geo MVS (neogecomp)", year: 0, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("wjammers-neo.sh") },
    // Hyper Neo-Geo 64: static recompilations (Windows programs run by Wine), rollback netcode built in
    Game { id: "hng-fatfurwa", title: "Fatal Fury: Wild Ambition", board: "Hyper Neo-Geo 64 (recomp)", year: 1998, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("fatfurwa-hng.sh") },
    Game { id: "hng-sams64", title: "Samurai Shodown 64", board: "Hyper Neo-Geo 64 (recomp)", year: 1997, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("sams64-hng.sh") },
    Game { id: "hng-sams64_2", title: "Samurai Shodown 64: Warriors Rage", board: "Hyper Neo-Geo 64 (recomp)", year: 1998, publisher: "SNK", size: 0, entry: 0, layouts: PLAIN, script: Some("sams64_2-hng.sh") },
    Game { id: "bg4tuned", title: "Battle Gear 4 Tuned", board: "Type X+ (TeknoParrot)", year: 2006, publisher: "Taito", size: 0, entry: 0, layouts: PLAIN, script: Some("bg4-deck.sh") },
];

impl Game {
    /// Its pack for the Android app (runtime/CMakeLists.txt `packs`, runtime/src/launcher.c).
    pub fn pack_name(&self) -> String {
        format!("x2-{:08x}-{:08x}.so", self.size, self.entry)
    }
}

/// Other versions of a listed game, identified as it: (id, SizeOfImage, entry). Chaos Breaker's
/// Type X release (2004); the catalog entry is its NESiCAxLive re-release (2011). Samurai
/// Shodown: Edge of Destiny's NESiCAxLive re-release (the entry is the Type X2 one).
pub const ALIASES: &[(&str, u32, u32)] = &[("chaosbreaker", 0x1c9000, 0x447091), ("sse", 0x3347000, 0x4dc88d)];

pub fn by_id(id: &str) -> Option<&'static Game> {
    GAMES.iter().find(|g| g.id == id)
}

/// ImageBase + AddressOfEntryPoint and SizeOfImage from a PE file's headers.
pub fn pe_identity(path: &Path) -> Option<(u32, u32)> {
    let mut head = vec![0u8; 4096];
    let n = File::open(path).ok()?.read(&mut head).ok()?;
    head.truncate(n);
    let u32_at = |o: usize| head.get(o..o + 4).map(|b| u32::from_le_bytes([b[0], b[1], b[2], b[3]]));
    if head.get(0..2)? != b"MZ" {
        return None;
    }
    let pe = u32_at(0x3c)? as usize;
    if head.get(pe..pe + 4)? != b"PE\0\0" {
        return None;
    }
    let opt = pe + 24;
    let entry = u32_at(opt + 16)?;
    let base = u32_at(opt + 28)?;
    let size = u32_at(opt + 56)?;
    Some((size, base.wrapping_add(entry)))
}

/// The executables a game folder may hold, in the order the runtime tries them (game_exe.h).
pub const EXE_NAMES: &[&str] = &["game.exe", "launcher.exe"];

/// `name` in `dir`, matched without case as on Windows (Goketsuji Ichizoku's dump has `Game.exe`;
/// Android's and Linux's storage is case-sensitive).
pub fn find_exe(dir: &Path, name: &str) -> Option<PathBuf> {
    let exact = dir.join(name);
    if exact.is_file() {
        return Some(exact);
    }
    std::fs::read_dir(dir).ok()?.flatten().map(|e| e.path()).find(|p| p.is_file() && p.file_name().and_then(|n| n.to_str()).is_some_and(|n| n.eq_ignore_ascii_case(name)))
}

/// OutRun 2 built on Windows by its kit (the kit's `Local` folder): no start script, the game itself.
pub fn outrun_kit(dir: &Path) -> Option<PathBuf> {
    let exe = dir.join("win64").join("or2.exe");
    (exe.is_file() && dir.join("test/disk0/Jennifer/Jennifer_VGA").is_file()).then_some(exe)
}

/// The supported game in `dir` and its executable.
pub fn identify(dir: &Path) -> Result<(&'static Game, PathBuf), String> {
    // a native port: its start script (the "executable" here)
    for game in GAMES {
        if let Some(script) = game.script.map(|s| dir.join(s)).filter(|s| s.is_file()) {
            return Ok((game, script));
        }
    }
    if cfg!(windows) {
        if let (Some(exe), Some(game)) = (outrun_kit(dir), by_id("outrun2sdx")) {
            return Ok((game, exe));
        }
    }
    let mut seen = false;
    for name in EXE_NAMES {
        let Some(exe) = find_exe(dir, name) else {
            continue;
        };
        seen = true;
        if let Some((size, entry)) = pe_identity(&exe) {
            if let Some(game) = GAMES.iter().find(|g| g.size == size && g.entry == entry) {
                return Ok((game, exe));
            }
            if let Some(game) = ALIASES.iter().find(|a| a.1 == size && a.2 == entry).and_then(|a| by_id(a.0)) {
                return Ok((game, exe));
            }
        }
    }
    Err(if seen {
        "This folder's game.exe is not one of the supported games (or is another version of one).".into()
    } else {
        "No game.exe or launcher.exe in this folder. Choose the folder that holds the game's executable.".into()
    })
}

/// A game folder as the library lists it: a supported game, or another game's executable (not
/// supported yet), kept as `other-<size>-<entry>` so each game is listed once.
pub struct Detected {
    pub id: String,
    pub game: Option<&'static Game>,
}

/// Any game in `dir`: a supported one first, else the first executable with a PE header.
pub fn detect(dir: &Path) -> Option<Detected> {
    if let Ok((game, _)) = identify(dir) {
        return Some(Detected { id: game.id.into(), game: Some(game) });
    }
    EXE_NAMES.iter().find_map(|name| find_exe(dir, name).and_then(|exe| pe_identity(&exe))).map(|(size, entry)| Detected { id: format!("other-{size:08x}-{entry:08x}"), game: None })
}

/// The name an unsupported game is listed under: its folder's, without ES-DE's `.x2`.
pub fn folder_title(path: &str) -> String {
    let name = Path::new(path).file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_else(|| path.into());
    name.strip_suffix(".x2").unwrap_or(&name).to_string()
}

/// The games under `root` (a folder holding the game folders, like a collection on
/// another disk), each with its folder: folders are searched breadth-first, at most `SCAN_DEPTH`
/// levels down, skipping hidden folders and links; a folder holding a game is not searched further,
/// and only the first copy of a game counts. `SCAN_MAX_DIRS` keeps a whole disk from being walked.
pub fn scan(root: &Path) -> Vec<(Detected, PathBuf)> {
    const SCAN_DEPTH: usize = 4;
    const SCAN_MAX_DIRS: usize = 20_000;
    let mut found: Vec<(Detected, PathBuf)> = Vec::new();
    let mut queue = std::collections::VecDeque::from([(root.to_path_buf(), 0usize)]);
    let mut visited = 0;
    while let Some((dir, depth)) = queue.pop_front() {
        visited += 1;
        if visited > SCAN_MAX_DIRS {
            break;
        }
        if let Some(game) = detect(&dir) {
            if !found.iter().any(|(g, _)| g.id == game.id) {
                found.push((game, dir));
            }
            continue;
        }
        if depth == SCAN_DEPTH {
            continue;
        }
        let Ok(entries) = std::fs::read_dir(&dir) else { continue };
        let mut subdirs: Vec<PathBuf> = entries
            .flatten()
            .filter(|e| e.file_type().is_ok_and(|t| t.is_dir()) && !e.file_name().to_string_lossy().starts_with('.'))
            .map(|e| e.path())
            .collect();
        subdirs.sort();
        queue.extend(subdirs.into_iter().map(|d| (d, depth + 1)));
    }
    found
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn outrun_built_by_the_windows_kit_is_found_by_its_layout() {
        let dir = std::env::temp_dir().join(format!("x2-outrun-kit-{}", std::process::id()));
        std::fs::create_dir_all(dir.join("win64")).unwrap();
        std::fs::write(dir.join("win64/or2.exe"), b"MZ").unwrap();
        assert_eq!(outrun_kit(&dir), None, "without the game files");
        std::fs::create_dir_all(dir.join("test/disk0/Jennifer")).unwrap();
        std::fs::write(dir.join("test/disk0/Jennifer/Jennifer_VGA"), b"x").unwrap();
        assert_eq!(outrun_kit(&dir), Some(dir.join("win64").join("or2.exe")));
        std::fs::remove_dir_all(&dir).unwrap();
    }

    /// A minimal PE header with the given image base, entry RVA and image size.
    fn pe(base: u32, entry: u32, size: u32) -> Vec<u8> {
        let mut b = vec![0u8; 512];
        b[0..2].copy_from_slice(b"MZ");
        b[0x3c..0x40].copy_from_slice(&0x80u32.to_le_bytes());
        b[0x80..0x84].copy_from_slice(b"PE\0\0");
        let opt = 0x80 + 24;
        b[opt + 16..opt + 20].copy_from_slice(&entry.to_le_bytes());
        b[opt + 28..opt + 32].copy_from_slice(&base.to_le_bytes());
        b[opt + 56..opt + 60].copy_from_slice(&size.to_le_bytes());
        b
    }

    #[test]
    fn games_are_identified_by_image_size_and_entry() {
        let dir = std::env::temp_dir().join(format!("x2-identify-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        assert!(identify(&dir).is_err());
        // BlazBlue CT ships its executable as launcher.exe
        std::fs::write(dir.join("launcher.exe"), pe(0x400000, 0x0d703e, 0x714000)).unwrap();
        assert_eq!(identify(&dir).unwrap().0.id, "bbct");
        std::fs::write(dir.join("game.exe"), pe(0x400000, 0x1000, 0x1000)).unwrap();
        assert_eq!(identify(&dir).unwrap().0.id, "bbct"); // unknown game.exe, known launcher.exe
        std::fs::remove_file(dir.join("launcher.exe")).unwrap();
        assert!(identify(&dir).is_err());
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn a_native_port_is_identified_by_its_script() {
        let dir = std::env::temp_dir().join(format!("x2-native-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("aleste-deck.sh"), "#!/bin/bash\n").unwrap();
        let (game, script) = identify(&dir).unwrap();
        assert_eq!(game.id, "senjinaleste");
        assert_eq!(script, dir.join("aleste-deck.sh"));
        assert_eq!(detect(&dir).unwrap().id, "senjinaleste");
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn the_executable_name_ignores_case() {
        let dir = std::env::temp_dir().join(format!("x2-case-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("Game.exe"), pe(0x400000, 0x0390a, 0x106a6000)).unwrap();
        let (game, exe) = identify(&dir).unwrap();
        assert_eq!(game.id, "goketsuji");
        assert!(exe.file_name().unwrap().eq_ignore_ascii_case("game.exe")); // as stored on a case-sensitive disk
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn a_collection_folder_is_scanned_for_games() {
        let root = std::env::temp_dir().join(format!("x2-scan-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let bbct = root.join("BlazBlue Calamity Trigger");
        let kof = root.join("SNK").join("KOF 98 UM").join("data"); // deeper, under a publisher folder
        let copy = root.join("Backups").join("BlazBlue CT copy");
        let hidden = root.join(".trash").join("BlazBlue");
        let other = root.join("Raiden IV.x2"); // a game not supported yet
        for d in [&bbct, &kof, &copy, &hidden, &other] {
            std::fs::create_dir_all(d).unwrap();
        }
        std::fs::write(bbct.join("launcher.exe"), pe(0x400000, 0x0d703e, 0x714000)).unwrap();
        std::fs::write(copy.join("launcher.exe"), pe(0x400000, 0x0d703e, 0x714000)).unwrap();
        std::fs::write(hidden.join("launcher.exe"), pe(0x400000, 0x0d703e, 0x714000)).unwrap();
        std::fs::write(kof.join("game.exe"), pe(0x400000, 0x1b5250, 0x18e5000)).unwrap();
        std::fs::write(other.join("game.exe"), pe(0x400000, 0x1000, 0x2000)).unwrap();
        let found = scan(&root);
        let ids: Vec<&str> = found.iter().map(|(g, _)| g.id.as_str()).collect();
        assert_eq!(ids, ["bbct", "other-00002000-00401000", "kof98um"]); // the first copy only, nothing hidden
        assert!(found[1].0.game.is_none());
        assert_eq!(folder_title(&found[1].1.to_string_lossy()), "Raiden IV");
        assert_eq!(found[0].1, bbct);
        assert_eq!(found[2].1, kof);
        std::fs::remove_dir_all(&root).unwrap();
    }
}
