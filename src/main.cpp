#include <Geode/Geode.hpp>
#include <Geode/utils/file.hpp>
#include <bit>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>

using namespace geode::prelude;

// Uji semua klik guna <nama level>.gdr2 dalam folder config mod
namespace probe {
    struct Input { int tick; bool down; };
    std::vector<Input> macro;
    int clicks = 0;
    constexpr int cap = 12;

    // Baca macro .gdr2, pulangkan tekan/lepas butang lompat pada tick 240
    std::vector<Input> parseGdr2(std::vector<uint8_t> const& d) {
        size_t p = 0;
        bool ok = d.size() > 3 && d[0] == 'G' && d[1] == 'D' && d[2] == 'R';
        auto byte = [&]() -> uint8_t {
            if (p >= d.size()) { ok = false; return 0; }
            return d[p++];
        };
        auto num = [&]() {
            uint64_t r = 0;
            for (int s = 0; s < 64; s += 7) {
                uint8_t b = byte();
                r |= uint64_t(b & 127) << s;
                if (b < 128) break;
            }
            return r;
        };
        auto skip = [&](uint64_t n) {
            if (p > d.size() || n > d.size() - p) { ok = false; p = d.size(); }
            else p += n;
        };
        auto str = [&]() { skip(num()); };
        if (!ok) return {};
        p = 3;
        num();                            // versi
        auto tagSize = num(); skip(tagSize);
        str(); str();                     // author, description
        skip(4); num();                   // duration, game version
        uint64_t raw = 0;
        for (int i = 0; i < 8; i++) raw = (raw << 8) | byte();
        double fps = std::bit_cast<double>(raw);
        num(); num(); byte();             // seed, coins, ldm
        bool platformer = byte();
        str(); num(); num(); str();       // bot, versi bot, level id, nama level
        skip(num());                      // extension
        for (auto n = num(); ok && n > 0; n--) num();  // deaths
        auto total = num(), first = num();
        if (!ok || !(fps > 0) || first > total) return {};

        std::vector<Input> groups[2];
        uint64_t frame = 0;
        for (uint64_t i = 0; ok && i < total; i++) {
            if (i == first) frame = 0;
            auto v = num();
            frame += v >> (platformer ? 3 : 1);
            bool jump = !platformer || ((v >> 1) & 3) == 1;
            bool down = v & 1;
            auto& g = groups[i < first ? 0 : 1];
            bool held = !g.empty() && g.back().down;
            if (jump && down != held) g.push_back({ int(frame * 240.0 / fps + 0.5), down });
            if (tagSize) skip(num());
        }
        if (!ok) return {};
        auto out = groups[1].size() > groups[0].size() ? groups[1] : groups[0];
        if (!out.empty() && out.back().down) out.push_back({ out.back().tick + 100, false });
        return out;
    }

    bool active = false, restart = false;
    int click = 0, offset = 0, early = 0, late = 0, phase = 0; // 0 asal, 1 awal, 2 lewat, 3 siap
    size_t next = 0;
    std::string results;          // senarai klik ketat (bawah cap)
    int tight = 0, perfect = 0;
    CCLabelBMFont* label = nullptr;

    size_t target() { return click * 2; }               // indeks tekan yang diuji
    int endTick() {  // hidup 3 klik lagi = lulus
        size_t i = target() + 6;
        return i < std::size(macro) ? macro[i].tick : macro.back().tick + 200;
    }
    int minOffset() {  // tak boleh lompat melepasi input sebelumnya
        int before = click == 0 ? 0 : macro[target() - 1].tick;
        return std::max(-cap, before + 1 - macro[target()].tick);
    }
    int maxOffset() {  // tak boleh lepasi masa lepas klik sendiri
        return std::min(cap, macro[target() + 1].tick - 1 - macro[target()].tick);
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

        auto file = std::string(m_level->m_levelName) + ".gdr2";
        auto data = utils::file::readBinary(Mod::get()->getConfigDir() / file);
        probe::macro.clear();
        if (data) probe::macro = probe::parseGdr2(data.unwrap());
        probe::clicks = probe::macro.size() / 2;
        probe::active = probe::clicks > 0;
        probe::restart = false;
        probe::click = probe::offset = probe::early = probe::late = probe::phase = 0;
        probe::results.clear();
        probe::tight = probe::perfect = 0;
        probe::next = 0;
        probe::label = nullptr;
        auto hint = probe::active ? std::string("Menguji...") : "Tiada macro: " + file;
        probe::label = CCLabelBMFont::create(hint.c_str(), "bigFont.fnt");
        probe::label->setAnchorPoint({ 0.f, 1.f });
        probe::label->setPosition({ 5.f, CCDirector::get()->getWinSize().height - 5.f });
        probe::label->setScale(0.35f);
        m_uiLayer->addChild(probe::label);
        if (!probe::active) {  // tunjuk 3 saat sahaja
            probe::label->runAction(CCSequence::create(
                CCDelayTime::create(3.f), CCFadeOut::create(1.f), nullptr));
        }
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
