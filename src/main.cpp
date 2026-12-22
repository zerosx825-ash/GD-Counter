#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>

using namespace geode::prelude;

// Uji 5 klik pertama "The Last Sun"
namespace probe {
    struct Input { int tick; bool down; };
    const Input macro[] = { {162, true}, {170, false}, {428, true}, {447, false}, {505, true}, {538, false}, {588, true}, {640, false}, {893, true}, {912, false}, {1300, true}, {1318, false}, {1457, true}, {1468, false}, {1640, true}, {1653, false}, {1733, true} };
    constexpr int clicks = 5, cap = 12;

    bool active = false, restart = false;
    int click = 0, offset = 0, early = 0, late = 0, phase = 0; // 0 asal, 1 awal, 2 lewat, 3 siap
    size_t next = 0;
    std::string results;
    CCLabelBMFont* label = nullptr;

    size_t target() { return click * 2; }               // indeks tekan yang diuji
    int endTick() { return macro[target() + 6].tick; }  // hidup 3 klik lagi = lulus
    int minOffset() {  // tak boleh lompat melepasi input sebelumnya
        int before = click == 0 ? 0 : macro[target() - 1].tick;
        return std::max(-cap, before + 1 - macro[target()].tick);
    }
    int maxOffset() {  // tak boleh lepasi masa lepas klik sendiri
        return std::min(cap, macro[target() + 1].tick - 1 - macro[target()].tick);
    }

    void show() {
        if (!label) return;
        auto text = results;
        if (phase < 3) text += fmt::format("Klik {}: uji {:+}", click + 1, offset);
        label->setString(text.c_str());
    }

    void nextClick() {
        int window = late - early + 1;
        results += window >= cap
            ? fmt::format("Klik {}: {}+\n", click + 1, cap)
            : fmt::format("Klik {}: {}\n", click + 1, window);
        early = late = offset = phase = 0;
        if (++click == clicks) phase = 3;
    }

    void startLate() {
        phase = 2;
        offset = 1;
        if (offset > maxOffset()) nextClick();
    }

    void finish(bool passed) {
        restart = true;
        if (phase == 0) {
            if (!passed) {
                phase = 3;
                results += "Gagal: macro asal mati";
            }
            else {
                phase = 1;
                offset = -1;
                if (offset < minOffset()) startLate();
            }
        }
        else if (phase == 1) {
            if (passed) early = offset;
            if (late - early + 1 >= cap) nextClick();
            else if (passed && offset > minOffset()) offset--;
            else startLate();
        }
        else if (phase == 2) {
            if (passed) late = offset;
            if (passed && offset < maxOffset() && late - early + 1 < cap) offset++;
            else nextClick();
        }
        show();
    }
}

class $modify(PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();

        probe::active = std::string(m_level->m_levelName) == "The Last Sun";
        probe::restart = false;
        probe::click = probe::offset = probe::early = probe::late = probe::phase = 0;
        probe::results.clear();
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
                int at = input.tick + (probe::next == probe::target() ? probe::offset : 0);
                if (tick < at) break;
                probe::next++;
                this->handleButton(input.down, 1, true);
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (run && m_player1) {
            if (m_player1->m_isDead) probe::finish(false);
            else if (m_gameState.m_currentProgress / 2 >= probe::endTick()) probe::finish(true);
        }
    }
};
