#include "Strictness.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "PoliticalEngineStrictAPI.h"

namespace SNCasual::Strictness
{
    namespace
    {
        namespace PE = PoliticalEngineStrictAPI;
        using Clock = std::chrono::steady_clock;

        enum class Path { kNone, kPoliticalEngine, kStandalone };
        Path g_path{ Path::kNone };
        std::unordered_map<std::uint32_t, std::uint64_t> g_requests;  // approach -> PE token (0: refused, or standalone)

        // ---- Through Political Engine ------------------------------------------------------------------

        constexpr std::uint32_t kOwner = 0x534E4341;  // "SNCA", reserved for SNCasual in PE's API
        PE::Acquire g_acquire{ nullptr };
        PE::Release g_release{ nullptr };
        PE::Query g_query{ nullptr };
        bool g_awaitConfirm{ false };
        int g_confirmTicks{ 0 };  // seconds of unpaused play

        void ConfirmOnce()
        {
            if (!g_awaitConfirm) {
                return;
            }
            const int waited = g_confirmTicks++;
            if (g_query(kOwner) & PE::ObservedStrict) {
                g_awaitConfirm = false;
                logger::info("Quiet bystanders: Political Engine confirms SkyrimNet is on strict ({} s)", waited);
            } else if (waited >= 20) {
                g_awaitConfirm = false;
                logger::warn("Quiet bystanders: Political Engine has not confirmed strict after {} s; carrying on", waited);
            }
        }

        // ---- Standalone: SNCasual is the only writer ---------------------------------------------------

        enum class Mode { kUnknown, kChatty, kBalanced, kStrict };

        const char* Name(Mode a_mode)
        {
            switch (a_mode) {
            case Mode::kChatty:
                return "chatty";
            case Mode::kBalanced:
                return "balanced";
            case Mode::kStrict:
                return "strict";
            default:
                return "unknown";
            }
        }

        Mode Parse(std::string_view a_text)
        {
            constexpr std::string_view junk = " \t\r\n\"'";
            const auto first = a_text.find_first_not_of(junk);
            if (first == std::string_view::npos) {
                return Mode::kUnknown;
            }
            std::string word(a_text.substr(first, a_text.find_last_not_of(junk) - first + 1));
            // Papyrus strings keep whichever capitals the game saw first.
            std::ranges::transform(word, word.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            for (const auto mode : { Mode::kChatty, Mode::kBalanced, Mode::kStrict }) {
                if (word == Name(mode)) {
                    return mode;
                }
            }
            return Mode::kUnknown;
        }

        // SkyrimNet's own saved settings, for when the Papyrus answer is unusable. Read only.
        Mode ModeOnDisk()
        {
            std::ifstream file("Data/SKSE/Plugins/SkyrimNet/config/SkyrimNet.yaml");
            std::string line;
            bool dialogue = false;
            bool selector = false;
            while (std::getline(file, line)) {
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                const auto indent = line.find_first_not_of(' ');
                if (indent == std::string::npos || line[indent] == '#') {
                    continue;
                }
                const auto text = std::string_view(line).substr(indent);
                if (indent == 0) {
                    dialogue = text == "dialogue:";
                    selector = false;
                } else if (dialogue && indent == 2) {
                    selector = text == "speakerSelector:";
                } else if (selector && indent == 4 && text.starts_with("strictness:")) {
                    return Parse(text.substr(std::strlen("strictness:")));
                }
            }
            return Mode::kUnknown;
        }

        // The recovery file, in Political Engine's format, so either mod can finish what the other left behind
        // after a crash: [Meeting] Previous=chatty|balanced while a change is in force.
        std::wstring JournalPath()
        {
            const auto dir = logger::log_directory();
            return dir ? (*dir / "PoliticalEngine-speaker-restore.ini").wstring() : std::wstring{};
        }

        Mode ReadJournal()
        {
            const auto path = JournalPath();
            if (path.empty()) {
                return Mode::kUnknown;
            }
            wchar_t text[32]{};
            GetPrivateProfileStringW(L"Meeting", L"Previous", L"", text, 32, path.c_str());
            const std::wstring_view value{ text };
            return value == L"chatty" ? Mode::kChatty : value == L"balanced" ? Mode::kBalanced : Mode::kUnknown;
        }

        // kUnknown removes the entry. True once the file says so.
        bool WriteJournal(Mode a_mode)
        {
            const auto path = JournalPath();
            if (path.empty()) {
                return false;
            }
            const wchar_t* value = a_mode == Mode::kChatty ? L"chatty" : a_mode == Mode::kBalanced ? L"balanced" : nullptr;
            WritePrivateProfileStringW(L"Meeting", L"Previous", value, path.c_str());
            return ReadJournal() == a_mode;
        }

        struct Call
        {
            bool read{ true };
            bool restoring{ false };
            std::uint32_t round{ 0 };
            Clock::time_point sentAt{};
            int ticks{ 0 };  // seconds of unpaused play since: a menu stops Papyrus as well
            Clock::time_point answeredAt{};
            std::atomic_int result{ -1 };  // -1 no answer yet; a read: the Mode; a write: 1 = SkyrimNet took it
        };

        class Answer final : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit Answer(std::shared_ptr<Call> a_call) : _call(std::move(a_call)) {}
            void operator()(RE::BSScript::Variable a_result) override
            {
                _call->answeredAt = Clock::now();  // before result, which publishes it
                _call->result = _call->read ? (a_result.IsString() ? static_cast<int>(Parse(a_result.GetString())) : 0) :
                                              (a_result.IsBool() && a_result.GetBool() ? 1 : 0);
            }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            std::shared_ptr<Call> _call;
        };

        constexpr int kAnswerTicks = 10;

        std::shared_ptr<Call> g_call;  // at most one in flight
        Mode g_original{ Mode::kUnknown };  // the player's setting, while ours is (or may be) in force
        bool g_wanted{ false };
        bool g_settled{ false };    // nothing more to do for this request
        bool g_restoring{ false };
        std::uint32_t g_round{ 0 };  // goes up when the demand changes, so an older read is not acted on
        Clock::time_point g_notBefore{};
        bool g_warned{ false };

        void Retry(std::chrono::seconds a_in, std::string_view a_why)
        {
            g_notBefore = Clock::now() + a_in;
            if (!g_warned) {
                g_warned = true;  // once per session; the retries stay quiet
                logger::warn("Quiet bystanders: {}; trying again later", a_why);
            }
        }

        bool Send(bool a_read, Mode a_mode = Mode::kUnknown)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                return false;
            }
            auto call = std::make_shared<Call>();
            call->read = a_read;
            call->restoring = !a_read && a_mode != Mode::kStrict;
            call->round = g_round;
            call->sentAt = Clock::now();
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new Answer(call) };
            bool sent = false;
            if (a_read) {
                sent = vm->DispatchStaticCall("SkyrimNetApi"sv, "GetConfigString"sv,
                    RE::MakeFunctionArguments(RE::BSFixedString{ "game" }, RE::BSFixedString{ "dialogue.speakerSelector.strictness" }, RE::BSFixedString{ "unknown" }),
                    callback);
            } else {
                const auto patch = std::format(R"({{"dialogue":{{"speakerSelector":{{"strictness":"{}"}}}}}})", Name(a_mode));
                sent = vm->DispatchStaticCall("SkyrimNetApi"sv, "PatchConfig"sv,
                    RE::MakeFunctionArguments(RE::BSFixedString{ "game" }, RE::BSFixedString{ patch }), callback);
            }
            if (sent) {
                g_call = std::move(call);
            }
            return sent;
        }

        // What SkyrimNet is on right now decides the next step.
        void OnMode(Mode a_now)
        {
            if (g_restoring) {
                if (a_now == Mode::kStrict) {
                    if (!Send(false, g_original)) {
                        Retry(5s, "could not call SkyrimNet to restore its setting");
                    }
                    return;
                }
                if (!WriteJournal(Mode::kUnknown)) {
                    Retry(10s, "could not clear the recovery file");
                    return;
                }
                if (a_now == g_original) {
                    logger::info("Quiet bystanders: SkyrimNet is back on {}", Name(a_now));
                } else {
                    logger::info("Quiet bystanders: the setting was changed to {} meanwhile; leaving it", Name(a_now));
                }
                g_original = Mode::kUnknown;
                g_restoring = false;
                return;
            }
            if (!g_wanted) {
                return;
            }
            if (g_original != Mode::kUnknown) {  // read back after our change
                g_settled = true;
                if (a_now == Mode::kStrict) {
                    logger::info("Quiet bystanders: SkyrimNet is on strict (was {})", Name(g_original));
                    return;
                }
                logger::info("Quiet bystanders: SkyrimNet is on {}, not strict; leaving it", Name(a_now));
                if (WriteJournal(Mode::kUnknown)) {
                    g_original = Mode::kUnknown;
                }
                return;
            }
            if (a_now == Mode::kStrict) {
                g_settled = true;
                logger::info("Quiet bystanders: SkyrimNet is already on strict; nothing to change");
                return;
            }
            // The original goes to disk first: SkyrimNet saves the change, so a crash would leave it on strict.
            if (!WriteJournal(a_now)) {
                g_settled = true;
                logger::warn("Quiet bystanders: could not write the recovery file; SkyrimNet's setting is left alone");
                return;
            }
            g_original = a_now;
            if (!Send(false, Mode::kStrict)) {
                // Nothing was changed. The next read finds the original still there and clears the file.
                g_restoring = true;
                g_settled = true;
                Retry(5s, "could not call SkyrimNet to switch to strict");
            }
        }

        void StepStandalone(bool a_wanted)
        {
            if (a_wanted != g_wanted) {
                g_wanted = a_wanted;
                g_settled = false;
                ++g_round;
                if (!a_wanted && g_original != Mode::kUnknown) {
                    g_restoring = true;
                }
            }
            const auto now = Clock::now();
            if (g_call) {
                const int result = g_call->result.load();
                if (result < 0 && ++g_call->ticks < kAnswerTicks) {
                    return;
                }
                const auto call = std::exchange(g_call, nullptr);
                if (call->read) {
                    if (call->round != g_round) {
                        return;  // asked for an older request; the next tick asks again
                    }
                    auto mode = result > 0 ? static_cast<Mode>(result) : ModeOnDisk();
                    if (mode != Mode::kUnknown) {
                        OnMode(mode);
                    } else if (g_restoring || g_original != Mode::kUnknown) {
                        Retry(30s, "could not read SkyrimNet's setting; the original stays in the recovery file");
                    } else {
                        g_settled = true;
                        logger::info("Quiet bystanders: this SkyrimNet has no speaker strictness setting; nothing to change");
                    }
                    return;
                }
                // SkyrimNet saves the file inside this call: the time shows whether a switch could be felt.
                logger::info("Quiet bystanders: the {} call {} after {} ms", call->restoring ? "restore" : "strict",
                    result < 0 ? "got no answer" : result == 1 ? "was taken" : "was refused",
                    std::chrono::duration_cast<std::chrono::milliseconds>((result < 0 ? now : call->answeredAt) - call->sentAt).count());
                if (call->restoring && result != 1) {
                    Retry(5s, "SkyrimNet did not take the restore");
                    return;
                }
            }
            if (now < g_notBefore || !(g_restoring || (g_wanted && !g_settled))) {
                return;
            }
            if (!Send(true)) {  // also after every change: only what SkyrimNet says now counts
                Retry(10s, "could not ask SkyrimNet for its setting");
            }
        }
    }

    void Init()
    {
        if (const auto pe = GetModuleHandleW(L"PoliticalLetters.dll")) {
            const auto version = reinterpret_cast<PE::Version>(GetProcAddress(pe, "PE_StrictApiVersion"));
            g_acquire = reinterpret_cast<PE::Acquire>(GetProcAddress(pe, "PE_AcquireStrict"));
            g_release = reinterpret_cast<PE::Release>(GetProcAddress(pe, "PE_ReleaseStrict"));
            g_query = reinterpret_cast<PE::Query>(GetProcAddress(pe, "PE_QueryStrict"));
            if (version && version() == PE::version && g_acquire && g_release && g_query) {
                g_path = Path::kPoliticalEngine;
                logger::info("Quiet bystanders: goes through Political Engine's shared strictness API v{}", PE::version);
            } else {
                logger::info("Quiet bystanders: off, this Political Engine has no shared strictness API v{} to coordinate with", PE::version);
            }
            return;
        }
        if (!GetModuleHandleW(L"SkyrimNet.dll")) {
            logger::info("Quiet bystanders: off, SkyrimNet is not loaded");
            return;
        }
        g_path = Path::kStandalone;
        logger::info("Quiet bystanders: Political Engine is not loaded; SNCasual switches SkyrimNet itself");
        g_original = ReadJournal();
        if (g_original != Mode::kUnknown) {
            g_restoring = true;
            logger::info("Quiet bystanders: the last session ended on strict; restoring {} once a save is loaded", Name(g_original));
        }
    }

    void Update(const std::vector<std::uint32_t>& a_approaches)
    {
        if (g_path == Path::kNone) {
            return;
        }
        std::erase_if(g_requests, [&](const auto& a_request) {
            const auto& [id, token] = a_request;
            if (std::ranges::find(a_approaches, id) != a_approaches.end()) {
                return false;
            }
            if (token) {
                const bool released = g_release(kOwner, token) == 1;
                logger::info("Quiet bystanders: approach #{} released its strict request{}", id, released ? "" : " (Political Engine no longer had it)");
            }
            return true;
        });
        for (const auto id : a_approaches) {
            if (g_requests.contains(id)) {
                continue;  // a refused one too: it is not asked for again
            }
            std::uint64_t token = 0;
            if (g_path == Path::kPoliticalEngine) {
                token = g_acquire(kOwner);
                logger::info("Quiet bystanders: approach #{} {}", id, token ? "asked Political Engine for strict" : "was refused strict by Political Engine; carrying on without");
                if (token && !g_awaitConfirm) {
                    g_awaitConfirm = true;
                    g_confirmTicks = 0;
                }
            } else {
                logger::info("Quiet bystanders: approach #{} wants SkyrimNet on strict", id);
            }
            g_requests.emplace(id, token);
        }
        if (g_path == Path::kPoliticalEngine) {
            g_awaitConfirm = g_awaitConfirm && !g_requests.empty();
            ConfirmOnce();
        } else {
            StepStandalone(!g_requests.empty());
        }
    }

    void Reset()
    {
        g_requests.clear();  // Political Engine drops its side too; old tokens must not be used again
        g_awaitConfirm = false;
        g_wanted = false;
        g_settled = false;
        ++g_round;
        g_restoring = g_original != Mode::kUnknown;
        g_notBefore = {};
    }
}
