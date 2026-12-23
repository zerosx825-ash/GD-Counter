#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>

using namespace geode::prelude;

// Uji semua 80 klik "The Last Sun"
namespace probe {
    struct Input { int tick; bool down; };
    const Input macro[] = { {162, true}, {170, false}, {428, true}, {447, false}, {505, true}, {538, false}, {588, true}, {640, false}, {893, true}, {912, false}, {1300, true}, {1318, false}, {1457, true}, {1468, false}, {1640, true}, {1653, false}, {1733, true}, {1763, false}, {2030, true}, {2042, false}, {2140, true}, {2155, false}, {2335, true}, {2353, false}, {2505, true}, {2520, false}, {2663, true}, {2682, false}, {3183, true}, {3194, false}, {3373, true}, {3384, false}, {3427, true}, {3444, false}, {3582, true}, {3593, false}, {3642, true}, {3652, false}, {3963, true}, {3972, false}, {4111, true}, {4131, false}, {4156, true}, {4173, false}, {4198, true}, {4216, false}, {4290, true}, {4299, false}, {4371, true}, {4385, false}, {4434, true}, {4446, false}, {4498, true}, {4507, false}, {4607, true}, {4615, false}, {4762, true}, {4768, false}, {4850, true}, {4858, false}, {4922, true}, {4936, false}, {4999, true}, {5007, false}, {5097, true}, {5103, false}, {5216, true}, {5222, false}, {5256, true}, {5260, false}, {5290, true}, {5294, false}, {5500, true}, {5514, false}, {5568, true}, {5585, false}, {5683, true}, {5707, false}, {5729, true}, {5744, false}, {5783, true}, {5798, false}, {5852, true}, {5872, false}, {5922, true}, {5962, false}, {5985, true}, {6002, false}, {6080, true}, {6110, false}, {6314, true}, {6327, false}, {6524, true}, {6539, false}, {6678, true}, {6686, false}, {6746, true}, {6752, false}, {6792, true}, {6801, false}, {7052, true}, {7056, false}, {7148, true}, {7158, false}, {7327, true}, {7337, false}, {7398, true}, {7408, false}, {7458, true}, {7466, false}, {7553, true}, {7560, false}, {7602, true}, {7611, false}, {7693, true}, {7746, false}, {7789, true}, {7823, false}, {7845, true}, {7869, false}, {7948, true}, {7968, false}, {8031, true}, {8090, false}, {8123, true}, {8168, false}, {8227, true}, {8236, false}, {8340, true}, {8347, false}, {8470, true}, {8509, false}, {8533, true}, {8547, false}, {8592, true}, {8603, false}, {8627, true}, {8640, false}, {8677, true}, {8689, false}, {8721, true}, {8737, false}, {8773, true}, {8801, false}, {8819, true}, {8835, false}, {8866, true}, {8877, false}, {9285, true}, {9367, false}, {9442, true}, {9479, false}, {9509, true}, {9569, false}, {9640, true}, {9685, false}, {9781, true}, {9868, false}, {9881, true}, {9977, false} };
    constexpr int clicks = 80, cap = 12;

    bool active = false, restart = false;
    int click = 0, offset = 0, early = 0, late = 0, phase = 0; // 0 asal, 1 awal, 2 lewat, 3 siap
    size_t next = 0;
    std::string results;          // senarai klik ketat (bawah cap)
    int tight = 0, perfect = 0;
    CCLabelBMFont* label = nullptr;

    // checkpoint automatik, 2 saat (480 tick) sebelum klik diuji
    Ref<CheckpointObject> cp = nullptr;
    size_t cpNext = 0;
    int cpClick = -1;
    bool noCp = false, verify = false;

    size_t target() { return click * 2; }               // indeks tekan yang diuji
    int endTick() {  // hidup 3 klik lagi = lulus
        size_t i = target() + 6;
        return i < std::size(macro) ? macro[i].tick : 10083;
    }
    int minOffset() {  // tak boleh lompat melepasi input sebelumnya
        int before = click == 0 ? 0 : macro[target() - 1].tick;
        return std::max(-cap, before + 1 - macro[target()].tick);
    }
    int maxOffset() {  // tak boleh lepasi masa lepas klik sendiri
        return std::min(cap, macro[target() + 1].tick - 1 - macro[target()].tick);
    }

    int cpTick() {  // mesti masa butang tengah dilepas
        int t = macro[target()].tick - 480;
        for (size_t i = std::size(macro); i-- > 0;) {
            if (macro[i].tick <= t) {
                if (!macro[i].down) break;
                t = macro[i].tick - 1;
            }
        }
        return t;
    }

    void show() {
        if (!label) return;
        auto text = fmt::format("Siap {}/{}\nFP: {}\nBawah {}: {}\n", click, clicks, perfect, cap, tight);
        text += results;
        if (phase < 3) text += fmt::format("Klik {}: uji {:+}", click + 1, offset);
        label->setString(text.c_str());
    }

    void nextClick() {
        int window = late - early + 1;
        log::info("Klik {} (tick {}): window {}", click + 1, macro[target()].tick, window);
        if (window < cap) {
            results += fmt::format("#{}={}{}", click + 1, window, ++tight % 5 == 0 ? "\n" : "  ");
            if (window == 1) perfect++;
        }
        early = late = offset = phase = 0;
        noCp = verify = false;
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
            if (!passed && cp && !noCp) {  // checkpoint tak tepat: uji klik ni dari 0%
                cp = nullptr;
                noCp = true;
                verify = false;
            }
            else if (passed && verify) {  // sahkan sekali lagi dari checkpoint baru
                verify = false;
            }
            else if (!passed) {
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
        probe::tight = probe::perfect = 0;
        probe::next = 0;
        probe::label = nullptr;
        probe::cp = nullptr;
        probe::cpNext = 0;
        probe::cpClick = -1;
        probe::noCp = probe::verify = false;
        if (!probe::active) return;

        probe::label = CCLabelBMFont::create("Menguji...", "bigFont.fnt");
        probe::label->setAnchorPoint({ 0.f, 1.f });
        probe::label->setPosition({ 5.f, CCDirector::get()->getWinSize().height - 5.f });
        probe::label->setScale(0.35f);
        m_uiLayer->addChild(probe::label);
        probe::restart = true;  // hidupkan practice pada frame pertama
    }

    void resetLevel() {
        if (probe::active) {
            m_checkpointArray->removeAllObjects();
            if (probe::cp) m_checkpointArray->addObject(probe::cp);
        }
        PlayLayer::resetLevel();
        probe::next = probe::cp ? probe::cpNext : 0;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (probe::active && probe::restart) {
            probe::restart = false;
            if (!m_isPracticeMode) this->togglePracticeMode(true);
            this->resetLevel();
        }
    }

    void onQuit() {
        probe::active = false;
        probe::label = nullptr;
        probe::cp = nullptr;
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
            int at0 = probe::cpTick();
            if (probe::phase == 0 && !probe::noCp && probe::cpClick != probe::click
                && at0 > 0 && tick >= at0) {
                probe::cp = play->createCheckpoint();
                probe::cpNext = probe::next;
                probe::cpClick = probe::click;
                probe::verify = true;
            }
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
