#include "ConfigUI.h"
#include "Core.h"
#include "Hotkeys.h"
#include "Papyrus.h"
#include "Persistence.h"
#include "SexLabBridge.h"
#include "Settings.h"
#include "SkyrimNet.h"
#include "Strictness.h"

namespace
{
    void SetupLog()
    {
        auto dir = logger::log_directory();
        if (!dir) {
            return;
        }
        auto path = *dir / "SNCasual.log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.string(), true);
        auto log = std::make_shared<spdlog::logger>("SNCasual", std::move(sink));
        log->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
        spdlog::set_default_logger(std::move(log));
        spdlog::flush_every(std::chrono::seconds(2));  // readable while the game runs
        SNCasual::Settings::OnChanged();  // applies the default log level
        spdlog::set_level(spdlog::level::info);  // startup lines always land; saves set the real level
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        switch (a_msg->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            SNCasual::ConfigUI::Get().Init();
            SNCasual::SkyrimNet::Init();
            SNCasual::Strictness::Init();
            SNCasual::SkyrimNet::OnPrivatePicked([](RE::FormID a_actor) { SNCasual::Core::Get().GoPrivate(a_actor); });
            SNCasual::SexLab::ListenToOStimNet();
            SNCasual::Hotkeys::Register();
            SNCasual::Core::Get().StartTimer();
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            SNCasual::Strictness::Reset();
            SNCasual::Core::Get().SetGameReady(false);
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            if (a_msg->type == SKSE::MessagingInterface::kNewGame) {
                SNCasual::Strictness::Reset();  // no kPreLoadGame before a new game
            }
            SNCasual::SexLab::RequestInit();
            SNCasual::Core::Get().SetGameReady(true);
            SNCasual::ConfigUI::Get().PushState();
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse, { .log = false });  // SetupLog makes our own
    SetupLog();
    spdlog::info("SNCasual {} loading", SNCASUAL_VERSION_STRING);

    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        spdlog::error("Could not register for SKSE messages");
        return false;
    }
    if (!SKSE::GetPapyrusInterface()->Register(SNCasual::Papyrus::Register)) {
        spdlog::error("Could not register Papyrus natives");
        return false;
    }
    SNCasual::Persistence::Register();
    return true;
}
