#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/utils/string.hpp>
#include <unordered_set>

using namespace geode::prelude;

class $modify(CounterPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* label = nullptr;
        std::unordered_set<int> fpTicks;
        int clicks = 0;
        int fpHits = 0;
        int lastTick = 0;
    };

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();

        auto text = Mod::get()->getSettingValue<std::string>("fp-ticks");
        for (auto part : utils::string::split(text, ",")) {
            std::erase(part, ' ');
            if (auto num = utils::numFromString<int>(part)) {
                m_fields->fpTicks.insert(num.unwrap());
            }
        }

        auto label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setAnchorPoint({ 0.f, 1.f });
        label->setPosition({ 5.f, CCDirector::get()->getWinSize().height - 5.f });
        label->setScale(0.35f);
        label->setOpacity(180);
        label->setID("counter-label"_spr);
        m_uiLayer->addChild(label);

        m_fields->label = label;
        updateLabel();
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->clicks = 0;
        m_fields->fpHits = 0;
        m_fields->lastTick = 0;
        updateLabel();
    }

    void addClick(int tick) {
        m_fields->clicks++;
        m_fields->lastTick = tick;
        if (m_fields->fpTicks.contains(tick)) m_fields->fpHits++;
        updateLabel();
    }

    void updateLabel() {
        if (!m_fields->label) return;
        auto text = fmt::format("Klik: {}\nFP: {}/{}",
            m_fields->clicks, m_fields->fpHits, m_fields->fpTicks.size());
        if (Mod::get()->getSettingValue<bool>("show-tick")) {
            text += fmt::format("\nTick: {}", m_fields->lastTick);
        }
        m_fields->label->setString(text.c_str());
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        // Hanya hitung tekanan tombol lompat saat main level
        auto play = PlayLayer::get();
        if (!down || button != 1 || !play) return;
        if (static_cast<GJBaseGameLayer*>(play) != this) return;
        if (play->m_player1 && play->m_player1->m_isDead) return;

        static_cast<CounterPlayLayer*>(play)->addClick(m_gameState.m_currentProgress);
    }
};
