#pragma once
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Data behind the Add Game hub:
//  - Local: games found on this PC (Desktop shortcuts resolved to their .exe,
//    plus every game in the Steam library, launched via steam://rungameid).
//  - Cards: link cards for the Unofficial and PCS tabs, stored as editable
//    JSON in %APPDATA%\PCStation\unofficial.json and pcs.json. Files are
//    created with starter content on first use; users can add / remove /
//    edit entries with any text editor and the hub picks changes up the
//    next time it opens.
// ---------------------------------------------------------------------------

struct DetectedGame {
    std::string name;
    std::string path;    // .exe path, or steam://rungameid/<appid>
    std::string source;  // "Desktop" / "Steam"
};

struct LinkCard {
    std::string name;
    std::string url;
    std::string note;    // small subtitle (optional)
    std::string color;   // "#RRGGBB" accent (optional; hashed from name if empty)
    std::string icon;    // image URL for the card art (optional; downloaded + cached)
    // Optional per-game sources (PCS tab): [{label, url}, ...]. When a card
    // has more than one, clicking it asks which source to open.
    std::vector<std::pair<std::string, std::string>> links;
};

std::vector<DetectedGame> ScanLocalGames();

// Loads cards from %APPDATA%\PCStation\<fileName>, creating the file with
// starter content (or copying the one shipped next to the exe) if missing.
std::vector<LinkCard> LoadCards(const std::string& fileName);
void SaveCards(const std::string& fileName, const std::vector<LinkCard>& cards);
std::string CardsFilePath(const std::string& fileName);
