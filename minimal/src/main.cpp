#include <Geode/Geode.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/CharacterColorPage.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr int CUSTOM_COLOR_BASE = 20000;
    constexpr int CUSTOM_COLOR_LIMIT = 256;

    struct PaletteColor {
        std::string name;
        std::string hex;
        cocos2d::ccColor3B rgb;
    };

    struct CustomAchievement {
        std::string id;
        std::string name;
        std::string description;
        std::string condition;
        int target = 1;
    };

    bool g_secondaryChannel = false;
    std::vector<PaletteColor> g_palette;
    std::vector<CustomAchievement> g_achievements;

    std::string readFile(const std::string& filename) {
        std::ifstream file((Mod::get()->getSaveDir() / filename).string());
        if (!file.is_open()) return {};
        std::stringstream buffer;
        buffer << file.rdbuf();
        return buffer.str();
    }

    std::string unescapeJson(std::string value) {
        std::string out;
        out.reserve(value.size());
        for (size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '\\' && i + 1 < value.size()) {
                ++i;
                switch (value[i]) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    default: out += value[i]; break;
                }
            } else {
                out += value[i];
            }
        }
        return out;
    }

    cocos2d::ccColor3B parseHex(const std::string& hex) {
        auto byteAt = [&hex](size_t pos) -> unsigned char {
            return static_cast<unsigned char>(std::stoi(hex.substr(pos, 2), nullptr, 16));
        };
        return { byteAt(1), byteAt(3), byteAt(5) };
    }

    bool validHex(const std::string& hex) {
        if (hex.size() != 7 || hex[0] != '#') return false;
        for (size_t i = 1; i < hex.size(); ++i) {
            if (!std::isxdigit(static_cast<unsigned char>(hex[i]))) return false;
        }
        return true;
    }

    void loadPalette() {
        g_palette.clear();
        const auto json = readFile("colors.json");
        if (json.empty()) return;

        const std::regex objectPattern(R"REGEX(\{([^{}]*)\})REGEX");
        const std::regex namePattern(R"REGEX("name"\s*:\s*"((?:\\.|[^"\\])*)")REGEX");
        const std::regex colorPattern(R"REGEX("color"\s*:\s*"(#[0-9a-fA-F]{6})")REGEX");

        for (std::sregex_iterator it(json.begin(), json.end(), objectPattern), end; it != end; ++it) {
            const auto object = (*it)[1].str();
            std::smatch nameMatch, colorMatch;
            if (!std::regex_search(object, nameMatch, namePattern) ||
                !std::regex_search(object, colorMatch, colorPattern)) continue;

            auto name = unescapeJson(nameMatch[1].str());
            auto hex = colorMatch[1].str();
            if (name.empty() || !validHex(hex) || g_palette.size() >= CUSTOM_COLOR_LIMIT) continue;

            try {
                g_palette.push_back({ name, hex, parseHex(hex) });
            } catch (...) {
                log::warn("Custom Colors: skipped invalid color entry '{}'.", name);
            }
        }
    }

    void loadAchievements() {
        g_achievements.clear();
        const auto json = readFile("achievements.json");
        if (json.empty()) return;

        const std::regex objectPattern(R"REGEX(\{([^{}]*)\})REGEX");
        const std::regex idPattern(R"REGEX("id"\s*:\s*"((?:\\.|[^"\\])*)")REGEX");
        const std::regex namePattern(R"REGEX("name"\s*:\s*"((?:\\.|[^"\\])*)")REGEX");
        const std::regex descPattern(R"REGEX("description"\s*:\s*"((?:\\.|[^"\\])*)")REGEX");
        const std::regex conditionPattern(R"REGEX("condition"\s*:\s*"((?:\\.|[^"\\])*)")REGEX");
        const std::regex targetPattern(R"REGEX("target"\s*:\s*(\d+))REGEX");

        for (std::sregex_iterator it(json.begin(), json.end(), objectPattern), end; it != end; ++it) {
            const auto object = (*it)[1].str();
            std::smatch id, name, desc, condition, target;
            if (!std::regex_search(object, id, idPattern) ||
                !std::regex_search(object, name, namePattern)) continue;

            CustomAchievement achievement;
            achievement.id = unescapeJson(id[1].str());
            achievement.name = unescapeJson(name[1].str());
            if (std::regex_search(object, desc, descPattern))
                achievement.description = unescapeJson(desc[1].str());
            if (std::regex_search(object, condition, conditionPattern))
                achievement.condition = unescapeJson(condition[1].str());
            if (std::regex_search(object, target, targetPattern))
                achievement.target = std::max(1, std::stoi(target[1].str()));

            if (!achievement.id.empty() && !achievement.name.empty())
                g_achievements.push_back(std::move(achievement));
        }
    }

    void ensureConfigFiles() {
        const auto dir = Mod::get()->getSaveDir();

        const auto colorsPath = dir / "colors.json";
        std::ifstream colorsCheck(colorsPath.string());
        if (!colorsCheck.good()) {
            std::ofstream colors(colorsPath.string());
            colors << R"JSON({
  "colors": [
    { "name": "Ocean Blue", "color": "#0080FF" },
    { "name": "Sunset Orange", "color": "#FF8000" },
    { "name": "Mint", "color": "#55DDAA" },
    { "name": "Violet", "color": "#A060FF" }
  ]
}
)JSON";
        }

        const auto achievementsPath = dir / "achievements.json";
        std::ifstream achievementsCheck(achievementsPath.string());
        if (!achievementsCheck.good()) {
            std::ofstream achievements(achievementsPath.string());
            achievements << R"JSON({
  "achievements": [
    {
      "id": "first_custom_color",
      "name": "A New Shade",
      "description": "Select your first custom color.",
      "condition": "colors_selected",
      "target": 1
    },
    {
      "id": "palette_explorer",
      "name": "Palette Explorer",
      "description": "Select custom colors 10 times.",
      "condition": "colors_selected",
      "target": 10
    }
  ]
}
)JSON";
        }
    }

    cocos2d::ccColor3B colorForCustomIndex(int index) {
        const int paletteIndex = index - CUSTOM_COLOR_BASE;
        if (paletteIndex >= 0 && paletteIndex < static_cast<int>(g_palette.size()))
            return g_palette[paletteIndex].rgb;
        return { 255, 255, 255 };
    }

    void updateAchievementProgress() {
        const int selectedCount = Mod::get()->getSavedValue<int>("stats/colors-selected", 0);
        for (size_t i = 0; i < g_achievements.size(); ++i) {
            const auto& achievement = g_achievements[i];
            if (achievement.condition != "colors_selected") continue;
            if (selectedCount >= achievement.target) {
                Mod::get()->setSavedValue<bool>("achievements/" + achievement.id, true);
            }
        }
    }

    void recordColorSelection() {
        const int count = Mod::get()->getSavedValue<int>("stats/colors-selected", 0) + 1;
        Mod::get()->setSavedValue<int>("stats/colors-selected", count);
        updateAchievementProgress();
    }

    std::string achievementSummary() {
        std::ostringstream out;
        if (g_achievements.empty()) {
            return "No custom achievements found. Add achievements to achievements.json in this mod's save folder.";
        }

        const int progress = Mod::get()->getSavedValue<int>("stats/colors-selected", 0);
        out << "Custom color selections: " << progress << "\n\n";
        for (const auto& achievement : g_achievements) {
            const bool unlocked = Mod::get()->getSavedValue<bool>("achievements/" + achievement.id, false);
            out << (unlocked ? "[UNLOCKED] " : "[LOCKED] ") << achievement.name << "\n";
            out << achievement.description << "\n";
            if (achievement.condition == "colors_selected")
                out << "Progress: " << std::min(progress, achievement.target)
                    << "/" << achievement.target << "\n";
            out << "\n";
        }
        return out.str();
    }

    void applySavedSelections() {
        auto gm = GameManager::sharedState();
        const int primary = Mod::get()->getSavedValue<int>("selected/primary", -1);
        const int secondary = Mod::get()->getSavedValue<int>("selected/secondary", -1);

        if (primary >= 0 && primary < static_cast<int>(g_palette.size()))
            gm->setPlayerColor(CUSTOM_COLOR_BASE + primary);
        if (secondary >= 0 && secondary < static_cast<int>(g_palette.size()))
            gm->setPlayerColor2(CUSTOM_COLOR_BASE + secondary);
    }
}

class $modify(CustomColorGameManager, GameManager) {
    cocos2d::ccColor3B colorForIdx(int index) {
        if (index >= CUSTOM_COLOR_BASE && index < CUSTOM_COLOR_BASE + CUSTOM_COLOR_LIMIT)
            return colorForCustomIndex(index);
        return GameManager::colorForIdx(index);
    }
};

class $modify(CustomColorPage, CharacterColorPage) {
    bool init() {
        if (!CharacterColorPage::init()) return false;

        loadPalette();
        loadAchievements();
        applySavedSelections();

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        if (!menu) return true;
        menu->setPosition({ 0.f, 0.f });
        menu->setID("custom-colors-menu"_spr);
        this->addChild(menu, 100);

        auto channelSprite = ButtonSprite::create(
            g_secondaryChannel ? "Editing: P2" : "Editing: P1",
            90, true, "goldFont.fnt", "GJ_button_01.png", 28.f, 0.7f
        );
        auto channelButton = CCMenuItemSpriteExtra::create(
            channelSprite, this, menu_selector(CustomColorPage::onCustomChannel)
        );
        if (channelButton) {
            channelButton->setPosition({ winSize.width / 2.f - 80.f, 27.f });
            menu->addChild(channelButton);
        }

        auto achievementsSprite = ButtonSprite::create(
            "Achievements", 90, true, "goldFont.fnt", "GJ_button_04.png", 28.f, 0.7f
        );
        auto achievementsButton = CCMenuItemSpriteExtra::create(
            achievementsSprite, this, menu_selector(CustomColorPage::onCustomAchievements)
        );
        if (achievementsButton) {
            achievementsButton->setPosition({ winSize.width / 2.f + 80.f, 27.f });
            menu->addChild(achievementsButton);
        }

        const size_t visibleCount = std::min<size_t>(g_palette.size(), 6);
        const float startX = visibleCount > 0
            ? winSize.width / 2.f - (visibleCount - 1) * 27.f
            : winSize.width / 2.f;
        for (size_t i = 0; i < g_palette.size() && i < 12; ++i) {
            const int row = static_cast<int>(i / 6);
            const int col = static_cast<int>(i % 6);
            auto sprite = ButtonSprite::create(
                g_palette[i].name.substr(0, 3).c_str(),
                36, true, "goldFont.fnt", "GJ_button_01.png", 25.f, 0.65f
            );
            if (!sprite) continue;
            sprite->setColor(g_palette[i].rgb);

            auto item = CCMenuItemSpriteExtra::create(
                sprite, this, menu_selector(CustomColorPage::onCustomColor)
            );
            if (!item) continue;
            item->setTag(static_cast<int>(i));
            item->setPosition({
                startX + col * 54.f,
                111.f - row * 43.f
            });
            menu->addChild(item);
        }

        return true;
    }

    void onCustomChannel(CCObject*) {
        g_secondaryChannel = !g_secondaryChannel;
        FLAlertLayer::create(
            "Custom Colors",
            g_secondaryChannel ? "Now selecting the secondary player color." :
                                 "Now selecting the primary player color.",
            "OK"
        )->show();
    }

    void onCustomColor(CCObject* sender) {
        const int index = sender->getTag();
        if (index < 0 || index >= static_cast<int>(g_palette.size())) return;

        auto gm = GameManager::sharedState();
        if (g_secondaryChannel) {
            gm->setPlayerColor2(CUSTOM_COLOR_BASE + index);
            Mod::get()->setSavedValue<int>("selected/secondary", index);
        } else {
            gm->setPlayerColor(CUSTOM_COLOR_BASE + index);
            Mod::get()->setSavedValue<int>("selected/primary", index);
        }

        recordColorSelection();
        this->updateIconColors();

        FLAlertLayer::create(
            "Custom Colors",
            fmt::format("{} applied to the {} color.",
                g_palette[index].name,
                g_secondaryChannel ? "secondary" : "primary"),
            "OK"
        )->show();
    }

    void onCustomAchievements(CCObject*) {
        FLAlertLayer::create("Custom Achievements", achievementSummary(), "OK")->show();
    }
};

$execute {
    ensureConfigFiles();
    loadPalette();
    loadAchievements();
    updateAchievementProgress();
}

