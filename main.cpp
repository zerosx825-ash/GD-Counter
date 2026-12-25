#include <Geode/Geode.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/async.hpp>
#include <asp/fs.hpp>
#include <bit>
#include <map>
#include <sstream>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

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

    enum class Mode { Off, Record, Playback, Test };
    Mode mode = Mode::Off;
    // .gdr lama ialah MessagePack: tukar jadi teks JSON
    bool packToJson(std::vector<uint8_t> const& d, size_t& p, std::string& out, int depth = 0) {
        if (p >= d.size() || depth > 16) return false;
        uint8_t t = d[p++];
        uint64_t n = 0;
        auto take = [&](int bytes) {
            if (size_t(bytes) > d.size() - p) return false;
            for (n = 0; bytes > 0; bytes--) n = (n << 8) | d[p++];
            return true;
        };
        auto text = [&](uint64_t len) {
            if (len > d.size() - p) return false;
            out += '"';
            for (; len > 0; len--) {
                char c = d[p++];
                if (c == '"' || c == '\\') out += '\\';
                out += (static_cast<unsigned char>(c) < 32) ? ' ' : c;
            }
            out += '"';
            return true;
        };
        auto list = [&](uint64_t count, bool map) {
            out += map ? '{' : '[';
            for (uint64_t i = 0; i < count; i++) {
                if (i) out += ',';
                if (map) {
                    if (!packToJson(d, p, out, depth + 1)) return false;
                    out += ':';
                }
                if (!packToJson(d, p, out, depth + 1)) return false;
            }
            out += map ? '}' : ']';
            return true;
        };
        if (t < 0x80) out += std::to_string(t);
        else if (t >= 0xe0) out += std::to_string(int8_t(t));
        else if (t < 0x90) return list(t & 15, true);
        else if (t < 0xa0) return list(t & 15, false);
        else if (t < 0xc0) return text(t & 31);
        else if (t == 0xc0) out += "null";
        else if (t == 0xc2) out += "false";
        else if (t == 0xc3) out += "true";
        else if (t >= 0xc4 && t <= 0xc6) {  // data binari, tak diperlukan
            if (!take(1 << (t - 0xc4)) || n > d.size() - p) return false;
            p += n;
            out += "null";
        }
        else if (t == 0xca) {
            if (!take(4)) return false;
            out += std::to_string(std::bit_cast<float>(uint32_t(n)));
        }
        else if (t == 0xcb) {
            if (!take(8)) return false;
            out += std::to_string(std::bit_cast<double>(n));
        }
        else if (t >= 0xcc && t <= 0xcf) {
            if (!take(1 << (t - 0xcc))) return false;
            out += std::to_string(n);
        }
        else if (t >= 0xd0 && t <= 0xd3) {
            int bytes = 1 << (t - 0xd0);
            if (!take(bytes)) return false;
            int shift = 64 - bytes * 8;
            out += std::to_string(int64_t(n << shift) >> shift);
        }
        else if (t >= 0xd9 && t <= 0xdb) return take(1 << (t - 0xd9)) && text(n);
        else if (t == 0xdc || t == 0xdd) return take(t == 0xdc ? 2 : 4) && list(n, false);
        else if (t == 0xde || t == 0xdf) return take(t == 0xde ? 2 : 4) && list(n, true);
        else return false;
        return true;
    }

    // Baca .gdr2, .gdr atau .gdr.json
    std::vector<Input> parseMacro(std::vector<uint8_t> const& d) {
        if (d.size() > 3 && d[0] == 'G' && d[1] == 'D' && d[2] == 'R') return parseGdr2(d);
        std::string text(d.begin(), d.end());
        auto start = text.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) return {};
        if (text[start] != '{') {
            size_t p = 0;
            text.clear();
            if (!packToJson(d, p, text)) return {};
        }
        auto parsed = matjson::parse(text);
        if (parsed.isErr()) return {};
        auto root = parsed.unwrap();
        double fps = root["framerate"].asDouble().unwrapOr(240.0);
        if (!(fps > 0) || !root["inputs"].isArray()) return {};

        std::vector<Input> groups[2];
        for (auto const& in : root["inputs"]) {
            auto frame = in["frame"].asInt();
            auto down = in["down"].asBool();
            if (!frame || !down || in["btn"].asInt().unwrapOr(1) != 1) continue;
            auto& g = groups[in["2p"].asBool().unwrapOr(false) ? 1 : 0];
            bool value = down.unwrap();
            if (value != (!g.empty() && g.back().down)) {
                g.push_back({ int(frame.unwrap() * 240.0 / fps + 0.5), value });
            }
        }
        auto out = groups[1].size() > groups[0].size() ? groups[1] : groups[0];
        if (!out.empty() && out.back().down) out.push_back({ out.back().tick + 100, false });
        return out;
    }

    bool restart = false;
    std::map<int, int> windows;  // tick klik -> window

    // Uji Cepat: checkpoint practice sebelum klik yang diuji
    bool fast = false, ours = false, marking = false;
    bool hasCp = false, noCp = false, verify = false, dropCp = false;
    size_t cpNext = 0;
    int cpClick = -1;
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

    int cpTick() {  // 2 saat sebelum klik, masa butang dilepas
        int t = macro[target()].tick - 480;
        for (size_t i = macro.size(); i-- > 0;) {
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
        windows[macro[target()].tick] = window;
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
        if (phase == 0 && fast && !passed && hasCp && !noCp) {  // checkpoint tak tepat
            dropCp = noCp = true;
            verify = false;
        }
        else if (phase == 0 && passed && verify) verify = false;  // sahkan dari checkpoint
        else if (phase == 0) {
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

namespace probe {
    void note(std::string const& text) { Notification::create(text)->show(); }

    auto path(PlayLayer* play) {  // Geode v6: asp::fs::Path
        return Mod::get()->getConfigDir() / (std::string(play->m_level->m_levelName) + ".gdr2");
    }

    // Hasil ujian disimpan sebagai <nama level>.fps: "tick window" setiap baris
    auto fpsPath(PlayLayer* play) {
        return Mod::get()->getConfigDir() / (std::string(play->m_level->m_levelName) + ".fps");
    }

    void loadWindows(PlayLayer* play) {
        windows.clear();
        auto text = utils::file::readString(fpsPath(play));
        if (!text) return;
        std::istringstream in(text.unwrap());
        for (int tick, window; in >> tick >> window;) windows[tick] = window;
    }

    void saveWindows(PlayLayer* play) {
        std::string text;
        for (auto [tick, window] : windows) text += fmt::format("{} {}\n", tick, window);
        if (!utils::file::writeString(fpsPath(play), text)) note("Gagal simpan hasil");
    }

    void showPlayback(int tick, size_t number) {
        if (!label) return;
        auto found = windows.find(tick);
        std::string window = found == windows.end() ? "belum diuji"
            : found->second >= cap ? fmt::format("{}+ frame", cap)
            : fmt::format("{} frame", found->second);
        label->setString(fmt::format("Klik {}/{}\n{}", number, clicks, window).c_str());
    }

    void load(PlayLayer* play) {
        auto data = utils::file::readBinary(path(play));
        macro.clear();
        if (data) macro = parseMacro(data.unwrap());
        clicks = macro.size() / 2;
    }

    void save(PlayLayer* play) {
        if (macro.empty()) return note("Tiada input untuk disimpan");
        std::vector<uint8_t> d = { 'G', 'D', 'R' };
        auto num = [&](uint64_t v) {
            do { d.push_back((v & 127) | (v > 127 ? 128 : 0)); v >>= 7; } while (v);
        };
        auto raw = [&](uint64_t v, int bytes) {
            for (int i = bytes - 1; i >= 0; i--) d.push_back(v >> (i * 8));
        };
        num(2); num(0); num(0); num(0);  // versi, tag, author, description
        raw(std::bit_cast<uint32_t>(macro.back().tick / 240.f), 4);
        num(22091);
        raw(std::bit_cast<uint64_t>(240.0), 8);
        num(0); num(0); d.push_back(0); d.push_back(0);  // seed, coins, ldm, platformer
        num(0); num(1); num(0); num(0); num(0); num(0);  // bot, level, extension, deaths
        num(macro.size()); num(macro.size());
        int last = 0;
        for (auto const& in : macro) {
            num((uint64_t(in.tick - last) << 1) | in.down);
            last = in.tick;
        }
        (void) asp::fs::removeFile(fpsPath(play));
        note(utils::file::writeBinary(path(play), d) ? "Macro disimpan" : "Gagal simpan");
    }

    void clearCp(PlayLayer* play) {
        while (play->m_checkpointArray->count() > 0) play->removeCheckpoint(false);
        hasCp = false;
    }

    void setMode(PlayLayer* play, Mode m, bool quick = false) {
        if (m == Mode::Test && play->m_isPracticeMode && !ours) return note("Keluar practice mode dulu");
        if (m == Mode::Playback || m == Mode::Test) {
            load(play);
            if (!clicks) return note("Tiada macro untuk level ni");
        }
        if (m == Mode::Record) macro.clear();
        else if (m != Mode::Off) loadWindows(play);
        mode = m;
        fast = quick;
        noCp = verify = dropCp = false;
        cpNext = 0;
        cpClick = -1;
        if (ours || fast) clearCp(play);
        click = offset = early = late = phase = tight = perfect = 0;
        results.clear();
        next = 0;
        restart = true;
        if (label) label->setString(
            m == Mode::Record ? "REC" : m == Mode::Playback ? "PLAY" :
            m == Mode::Test ? "Menguji..." : "");
        note("Tutup menu dan resume");
    }
}

namespace probe {
    // Pilih .gdr2 dari telefon, salin ke folder mod ikut nama level
    void upload() {
        async::spawn(
            file::pick(file::PickMode::OpenFile, file::FilePickOptions {}),
            [](auto result) {
                if (result.isErr()) return note("Gagal buka pemilih fail");
                auto picked = result.unwrap();
                if (!picked) return;  // dibatalkan
                auto play = PlayLayer::get();
                if (!play) return;
                auto data = utils::file::readBinary(*picked);
                if (!data) return note("Fail tak boleh dibaca");
                auto bytes = data.unwrap();
                if (parseMacro(bytes).size() < 2) return note("Format macro tak disokong");
                if (!utils::file::writeBinary(path(play), bytes)) return note("Gagal simpan");
                (void) asp::fs::removeFile(fpsPath(play));
                setMode(play, Mode::Off);
                note("Macro dimuat naik");
            });
    }
}

class MacroPopup : public geode::Popup {
    bool init() {
        if (!Popup::init(280.f, 250.f)) return false;
        this->setTitle("Macro");

        auto add = [this](char const* text, float x, float y, auto action) {
            auto button = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create(text), [action](auto) {
                    if (auto play = PlayLayer::get()) action(play);
                });
            button->setScale(0.75f);
            button->m_baseScale = 0.75f;
            m_buttonMenu->addChildAtPosition(button, Anchor::Center, { x, y });
        };
        using probe::Mode;
        add("Record", -65.f, 40.f, [](PlayLayer* p) { probe::setMode(p, Mode::Record); });
        add("Playback", 65.f, 40.f, [](PlayLayer* p) { probe::setMode(p, Mode::Playback); });
        add("Uji Frame", -65.f, 5.f, [](PlayLayer* p) { probe::setMode(p, Mode::Test); });
        add("Off", 65.f, 5.f, [](PlayLayer* p) { probe::setMode(p, Mode::Off); });
        add("Create New", -65.f, -30.f, [](PlayLayer* p) { probe::setMode(p, Mode::Record); });
        add("Save", 65.f, -30.f, [](PlayLayer* p) {
            if (probe::mode == Mode::Record) probe::save(p);
            else probe::note("Record dulu");
        });
        add("Uji Cepat", 0.f, -100.f, [](PlayLayer* p) { probe::setMode(p, Mode::Test, true); });
        add("Upload", -65.f, -65.f, [](PlayLayer*) { probe::upload(); });
        add("Delete Macro", 65.f, -65.f, [](PlayLayer*) {
            createQuickPopup("Delete", "Padam macro level ni?", "Batal", "Padam", [](auto, bool yes) {
                auto play = PlayLayer::get();
                if (!yes || !play) return;
                bool removed = asp::fs::removeFile(probe::path(play)).isOk();
                (void) asp::fs::removeFile(probe::fpsPath(play));
                probe::setMode(play, probe::Mode::Off);
                probe::note(removed ? "Macro dipadam" : "Tiada macro");
            });
        });
        return true;
    }

public:
    static MacroPopup* create() {
        auto popup = new MacroPopup();
        if (popup->init()) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }
};

class $modify(PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!PlayLayer::get()) return;
        auto menu = CCMenu::create();
        auto button = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Macro"), [](auto) { MacroPopup::create()->show(); });
        button->setScale(0.6f);
        button->m_baseScale = 0.6f;
        menu->addChild(button);
        menu->setPosition({ 40.f, CCDirector::get()->getWinSize().height * 0.4f });
        this->addChild(menu, 10);
    }
};

class $modify(PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        probe::mode = probe::Mode::Off;
        probe::restart = false;
        probe::fast = probe::ours = probe::hasCp = probe::dropCp = false;
        probe::macro.clear();
        probe::next = 0;

        probe::label = CCLabelBMFont::create("", "bigFont.fnt");
        probe::label->setAnchorPoint({ 0.f, 1.f });
        probe::label->setPosition({ 5.f, CCDirector::get()->getWinSize().height - 5.f });
        probe::label->setScale(0.35f);
        m_uiLayer->addChild(probe::label);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        int tick = m_gameState.m_currentProgress / 2;
        if (probe::mode == probe::Mode::Record) {  // buang input selepas titik respawn
            auto& m = probe::macro;
            while (!m.empty() && m.back().tick >= tick) m.pop_back();
            if (!m.empty() && m.back().down) m.push_back({ tick, false });
        }
        probe::next = 0;
        if (probe::mode == probe::Mode::Test && probe::fast) {
            probe::next = probe::hasCp ? probe::cpNext : 0;
            return;
        }
        while (probe::next < probe::macro.size() && probe::macro[probe::next].tick < tick) probe::next++;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (probe::restart) {
            probe::restart = false;
            bool quick = probe::mode == probe::Mode::Test && probe::fast;
            if (quick && !m_isPracticeMode) {
                probe::ours = true;
                this->togglePracticeMode(true);
            }
            else if (!quick && probe::ours) {
                probe::clearCp(this);
                probe::ours = false;
                this->togglePracticeMode(false);
            }
            if (probe::dropCp) {
                probe::clearCp(this);
                probe::dropCp = false;
            }
            this->resetLevel();
        }
    }

    void markCheckpoint() {  // semasa Uji Cepat, hanya mod yang letak checkpoint
        if (probe::mode == probe::Mode::Test && probe::fast && !probe::marking) return;
        PlayLayer::markCheckpoint();
    }

    void levelComplete() {
        if (probe::mode == probe::Mode::Record) probe::save(this);
        PlayLayer::levelComplete();
    }

    void onQuit() {
        probe::mode = probe::Mode::Off;
        probe::label = nullptr;
        PlayLayer::onQuit();
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        auto play = PlayLayer::get();
        if (probe::mode != probe::Mode::Record || probe::restart || button != 1
            || !play || static_cast<GJBaseGameLayer*>(play) != this) return;
        auto& m = probe::macro;
        if (down != (!m.empty() && m.back().down)) {
            m.push_back({ int(m_gameState.m_currentProgress / 2), down });
        }
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        using probe::Mode;
        auto play = PlayLayer::get();
        bool mine = play && static_cast<GJBaseGameLayer*>(play) == this && !probe::restart;
        bool testing = mine && probe::mode == Mode::Test && probe::phase < 3;

        if (testing || (mine && probe::mode == Mode::Playback)) {
            int tick = m_gameState.m_currentProgress / 2;
            if (testing && probe::fast && probe::phase == 0 && !probe::noCp
                && probe::cpClick != probe::click) {
                int at = probe::cpTick();
                if (at > 0 && tick >= at) {
                    probe::marking = true;
                    play->markCheckpoint();
                    probe::marking = false;
                    while (play->m_checkpointArray->count() > 1) play->removeCheckpoint(true);
                    probe::hasCp = play->m_checkpointArray->count() > 0;
                    probe::cpNext = probe::next;
                    probe::cpClick = probe::click;
                    probe::verify = probe::hasCp;
                }
            }
            while (probe::next < probe::macro.size()) {
                auto input = probe::macro[probe::next];
                int at = input.tick +
                    (testing && probe::next == probe::target() ? probe::offset : 0);
                if (tick < at) break;
                probe::next++;
                this->handleButton(input.down, 1, true);
                if (!testing && input.down) probe::showPlayback(input.tick, (probe::next + 1) / 2);
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (testing && m_player1) {
            int before = probe::click;
            if (m_player1->m_isDead) probe::finish(false);
            else if (m_gameState.m_currentProgress / 2 >= probe::endTick()) probe::finish(true);
            if (probe::click != before) probe::saveWindows(play);
        }
    }
};
