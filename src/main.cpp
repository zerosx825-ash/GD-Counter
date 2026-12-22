#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>

using namespace geode::prelude;

// Ujian klik pertama "The Last Sun": tekan 162, lepas 170
namespace probe {
    struct Input { int tick; bool down; };
    const Input macro[] = {
        {162, true}, {170, false}, {428, true}, {447, false},
        {505, true}, {538, false}, {588, true}
    };
    constexpr int endTick = 588;  // hidup sampai sini = lulus

    bool active = false, restart = false;
    int offset = 0, early = 0, late = 0, phase = 0; // 0 asal, 1 awal, 2 lewat, 3 siap
    size_t next = 0;
    CCLabelBMFont* label = nullptr;

    void show(std::string const& text) {
        if (label) label->setString(text.c_str());
    }

    void finish(bool passed) {
        restart = true;
        if (phase == 0) {
            if (!passed) {
                phase = 3;
                show("Gagal: macro asal pun mati.\nPastikan bot dan noclip OFF");
                return;
            }
            phase = 1;
            offset = -1;
        }
        else if (phase == 1) {
            if (passed && offset > -12) { early = offset--; }
            else {
                if (passed) early = offset;
                phase = 2;
                offset = 1;
            }
        }
        else if (phase == 2) {
            if (passed) late = offset;
            if (passed && offset < 7) offset++;
            else phase = 3;
        }

        if (phase == 3) {
            show(fmt::format("Klik 1: window {}\nawal {} / lewat +{}",
                late - early + 1, early, late));
        }
        else show(fmt::format("Menguji... offset {}", offset));
    }
}

class $modify(PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();

        probe::active = std::string(m_level->m_levelName) == "The Last Sun";
        probe::restart = false;
        probe::offset = probe::early = probe::late = probe::phase = 0;
        probe::next = 0;
        probe::label = nullptr;
        if (!probe::active) return;

        probe::label = CCLabelBMFont::create("Menguji...", "bigFont.fnt");
        probe::label->setAnchorPoint({ 0.f, 1.f });
        probe::label->setPosition({ 5.f, CCDirector::get()->getWinSize().height - 5.f });
        probe::label->setScale(0.35f);
        m_uiLayer->addChild(probe::label);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        probe::next = 0;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (probe::active && probe::restart) {
            probe::restart = false;
            this->resetLevel();
        }
    }

    void onQuit() {
        probe::active = false;
        probe::label = nullptr;
        PlayLayer::onQuit();
    }
};

class $modify(GJBaseGameLayer) {
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto play = PlayLayer::get();
        bool run = probe::active && probe::phase < 3 && !probe::restart
            && play && static_cast<GJBaseGameLayer*>(play) == this;

        if (run) {
            int tick = m_gameState.m_currentProgress / 2;
            while (probe::next < std::size(probe::macro)) {
                auto input = probe::macro[probe::next];
                int at = input.tick + (probe::next == 0 ? probe::offset : 0);
                if (tick < at) break;
                probe::next++;
                this->handleButton(input.down, 1, true);
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (run && m_player1) {
            if (m_player1->m_isDead) probe::finish(false);
            else if (m_gameState.m_currentProgress / 2 >= probe::endTick) probe::finish(true);
        }
    }
};
