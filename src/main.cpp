#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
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

class $modify(PlayerObject) {
    bool pushButton(PlayerButton button) {
        bool result = PlayerObject::pushButton(button);
        auto play = PlayLayer::get();
        if (play && play->m_player1 == this && !m_isDead
            && button == PlayerButton::Jump) {
            static_cast<CounterPlayLayer*>(play)->addClick(
                play->m_gameState.m_currentProgress / 2);
        }
        return result;
    }
};
