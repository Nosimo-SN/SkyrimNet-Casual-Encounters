#include "ConfigUI.h"

#include "Arousal.h"
#include "Core.h"
#include "Profiles.h"
#include "Relationships.h"
#include "SexLabBridge.h"
#include "Settings.h"
#include "Rules.h"
#include "SkyrimNet.h"

namespace SNCasual
{
    namespace ML = MAGELIGHT_API;

    namespace
    {
        constexpr const char* kModId = "SNCasual";
        constexpr const char* kViewName = "config";
        constexpr const char* kToastViewName = "toast";
        constexpr const char* kConsentViewName = "consent";

        // Listener names; their addresses are the listeners' user pointers.
        constexpr const char* kListeners[] = { "sncasual_request", "sncasual_save", "sncasual_profile", "sncasual_debug", "sncasual_close", "sncasual_location" };

        std::string Dump(const json& a_data)
        {
            return a_data.dump(-1, ' ', false, json::error_handler_t::replace);
        }
    }

    ConfigUI& ConfigUI::Get()
    {
        static ConfigUI ui;
        return ui;
    }

    void ConfigUI::Init()
    {
        _api = ML::RequestApi4();
        if (!_api) {
            logger::error("Magelight UI not found: the SNCasual settings page is unavailable");
            _problem = "Magelight UI was not found. The settings page and SNCasual's popups are unavailable; SNCasual keeps running with the settings saved in your game.";
            return;
        }
        ML::ModDesc desc{};
        desc.size = sizeof(ML::ModDesc);
        desc.modId = kModId;
        desc.displayName = "SkyrimNet Casual Encounters";
        desc.modVersion = ML::PackVersion(0, 9, 0);
        desc.minHostVersion = ML::PackVersion(1, 11, 0);
        desc.callbackThread = ML::CallbackThread::GameThread;
        desc.onEvent = &ConfigUI::OnEvent;
        desc.onLog = &ConfigUI::OnLog;
        desc.user = this;
        desc.sessionName = nullptr;

        // Same modId as Data/Magelight/SNCasual/manifest.json: this adopts that manifest mod.
        const auto result = _api->RegisterMod(&desc, &_mod);
        if (result != ML::Result::Ok) {
            logger::error("Magelight RegisterMod failed ({}); is Magelight UI 1.11.0 or newer installed?", static_cast<int>(result));
            _problem = fmt::format("Magelight UI {} could not load SNCasual's pages (SNCasual needs 1.11.0 or newer). The settings page and popups are unavailable.", _api->hostVersion ? _api->hostVersion : "?");
            _mod = 0;
            return;
        }
        ML::ViewId view = 0;
        if (_api->FindView(_mod, kViewName, &view) == ML::Result::Ok && view != 0) {
            BindView(view);
        } else {
            logger::info("Settings view not created yet; binding on its DOM ready");
        }
        _api->FindView(_mod, kToastViewName, &_toastView);
        logger::info("Magelight {} ready", _api->hostVersion ? _api->hostVersion : "?");
    }

    bool ConfigUI::IsUIModeActive() const
    {
        return _api && _api->IsUIModeActive();
    }

    void ConfigUI::BindView(ML::ViewId a_view)
    {
        if (_view == a_view) {
            return;
        }
        _view = a_view;
        for (const auto& name : kListeners) {
            const auto r = _api->RegisterJSListenerEx(_view, name, &ConfigUI::OnListener, const_cast<char*>(name));
            if (r != ML::Result::Ok) {
                logger::error("Could not register page listener {} ({})", name, static_cast<int>(r));
            }
        }
    }

    void ConfigUI::OpenSettings()
    {
        if (!Available()) {
            Core::Get().Notify(NotifyLevel::kErrors, "SNCasual: Magelight UI is not available");
            return;
        }
        if (_view == 0) {
            ML::ViewId view = 0;
            if (_api->FindView(_mod, kViewName, &view) == ML::Result::Ok && view != 0) {
                BindView(view);
            }
        }
        if (_view == 0) {
            Core::Get().Notify(NotifyLevel::kErrors, "SNCasual: settings page not loaded yet");
            return;
        }
        // RequestUIMode does not show a hidden view; show it first, hide it again on failure.
        _api->ShowView(_view, true);
        const auto r = _api->RequestUIMode(_view, ML::kUIModeFlagPause);
        if (r != ML::Result::Ok) {
            logger::warn("Could not open the settings page ({})", static_cast<int>(r));
            _api->ShowView(_view, false);
        }
    }

    bool ConfigUI::ViewVisible() const
    {
        if (!_api || _view == 0) {
            return false;
        }
        ML::ViewDesc info{};
        info.size = sizeof(ML::ViewDesc);
        return _api->GetViewInfo(_view, &info) == ML::Result::Ok && info.startVisible;
    }

    void ConfigUI::HideView()
    {
        _orphanTicks = 0;
        if (_api && _view != 0 && _api->GetUIModeOwner() != _mod) {
            _api->ShowView(_view, false);
        }
    }

    void ConfigUI::CheckToastReceipt()
    {
        if (_toastSentAt == 0 || _toastAcked || _toastFallback) {
            return;
        }
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto waited = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::duration(now - _toastSentAt)).count();
        if (waited >= 5) {
            logger::warn("Scene popup page never confirmed a popup; switching to vanilla notifications for this session");
            _toastFallback = true;
            RE::DebugNotification(_lastToastText.c_str());
        }
    }

    void ConfigUI::HideIfOrphaned()
    {
        CheckToastReceipt();
        // The consent page never said it showed the question: fall back to the vanilla box.
        if (_consentActive && !_consentAcked && std::chrono::steady_clock::now() - _consentAskedAt > 5s) {
            logger::warn("Consent #{}: the box never confirmed it was shown; using the vanilla message box", _consentId);
            _consentActive = false;
            if (_api->GetUIModeOwner() == _mod) {
                _api->ReleaseUIMode(_mod);
            }
            _api->ShowView(_consentView, false);
            VanillaConsent(_consentId, _consentText);
        }
        if (!_api || _view == 0) {
            return;
        }
        if (_api->GetUIModeOwner() == _mod || !ViewVisible()) {
            _orphanTicks = 0;
            return;
        }
        // Two ticks in a row, so a launcher hand-over in flight is never cut short.
        if (++_orphanTicks >= 2) {
            logger::info("Settings page was left on screen without UI mode; hiding it");
            HideView();
        }
    }

    // Game thread (callbackThread = GameThread).
    void ConfigUI::OnEvent(const ML::EventData* a_event, void* a_user)
    {
        auto* self = static_cast<ConfigUI*>(a_user);
        if (!self || !a_event) {
            return;
        }
        switch (a_event->type) {
        case ML::Event::ViewDomReady:
        case ML::Event::ViewReloaded:
            {
                ML::ViewId toast = 0;
                if (self->_api->FindView(self->_mod, kToastViewName, &toast) == ML::Result::Ok && toast == a_event->view) {
                    self->_toastView = toast;
                    self->_toastReady = true;
                    auto pending = std::move(self->_pendingToasts);
                    self->_pendingToasts.clear();
                    for (const auto& p : pending) {
                        self->SendToast(p);
                    }
                    break;
                }
                ML::ViewId consent = 0;
                if (self->_api->FindView(self->_mod, kConsentViewName, &consent) == ML::Result::Ok && consent == a_event->view) {
                    self->_consentView = consent;
                    break;  // its listener is bound when a question is asked
                }
            }
            self->BindView(a_event->view);
            if (a_event->view == self->_view) {
                self->PushState();
            }
            break;
        case ML::Event::UIModeExited:
        case ML::Event::UIModeRefused:
            if (self->_consentActive) {
                if (a_event->type == ML::Event::UIModeRefused) {
                    // The box could not take the screen: ask with the vanilla message box instead.
                    logger::warn("Consent box: UI mode refused ({}); using the vanilla message box", a_event->detail ? a_event->detail : "");
                    self->_consentActive = false;
                    if (self->_consentView != 0) {
                        self->_api->ShowView(self->_consentView, false);
                    }
                    self->VanillaConsent(self->_consentId, self->_consentText);
                } else {
                    self->FinishConsent(false, "closed without an answer (Escape)");
                }
                break;
            }
            // Every way out (our Close button, Escape, the toggle key, a load) hides the page.
            self->HideView();
            if (self->_consentView != 0 && self->_api->GetUIModeOwner() != self->_mod) {
                self->_api->ShowView(self->_consentView, false);
            }
            break;
        case ML::Event::ViewLoadFailed:
            logger::error("Settings page failed to load: {}", a_event->detail ? a_event->detail : "");
            break;
        case ML::Event::ConsoleMessage:
            if (a_event->x >= 2) {
                logger::error("Settings page error: {}", a_event->detail ? a_event->detail : "");
            }
            break;
        default:
            break;
        }
    }

    void ConfigUI::OnLog(int a_level, const char* a_message, void*)
    {
        if (a_level >= 2) {
            logger::error("Magelight: {}", a_message ? a_message : "");
        } else if (a_level == 1) {
            logger::warn("Magelight: {}", a_message ? a_message : "");
        } else {
            logger::info("Magelight: {}", a_message ? a_message : "");
        }
    }

    // Render (or page) thread: copy the text and hand it to the game thread.
    void ConfigUI::OnListener(ML::ViewId, const char* a_argument, void* a_user)
    {
        auto* msg = new Message{ static_cast<const char*>(a_user), a_argument ? a_argument : "" };
        auto& self = Get();
        if (!self._api || self._api->PostGameTask(&ConfigUI::OnGameTask, msg) != ML::Result::Ok) {
            delete msg;
        }
    }

    void ConfigUI::OnGameTask(void* a_user)
    {
        std::unique_ptr<Message> msg{ static_cast<Message*>(a_user) };
        Get().Handle(*msg);
    }

    void ConfigUI::ShowToast(const std::string& a_text, const std::string& a_title)
    {
        const auto& fx = Settings::Get().effects;
        const json payload{ { "text", a_text }, { "title", a_title }, { "seconds", fx.toastSeconds }, { "x", fx.popupX }, { "y", fx.popupY } };
        auto text = Dump(payload);
        // Settings and the view ids belong to the game thread.
        SKSE::GetTaskInterface()->AddTask([text = std::move(text), plain = a_title + ": " + a_text]() {
            auto& self = Get();
            if (!self.Available() || self._toastFallback) {
                // No Magelight, or its popup page never confirmed one: use the vanilla corner message.
                RE::DebugNotification(plain.c_str());
                return;
            }
            self._lastToastText = plain;
            if (self._toastView == 0 || !self._api->IsViewValid(self._toastView)) {
                self._toastView = 0;
                self._api->FindView(self._mod, kToastViewName, &self._toastView);
            }
            if (self._toastView == 0) {
                logger::warn("Scene popup: the toast view does not exist (see Magelight.log); using vanilla notifications");
                self._toastFallback = true;
                RE::DebugNotification(plain.c_str());
                return;
            }
            if (!self._toastAckBound) {
                const auto r = self._api->RegisterJSListenerEx(self._toastView, "sncasual_toast_ack", &ConfigUI::OnListener,
                    const_cast<char*>("sncasual_toast_ack"));
                self._toastAckBound = r == ML::Result::Ok;
                if (!self._toastAckBound) {
                    logger::warn("Could not listen for popup receipts ({})", static_cast<int>(r));
                }
            }
            // The host holds calls made before the page is ready and delivers them after it loads.
            self.SendToast(text);
        });
    }

    void ConfigUI::SendToast(const std::string& a_payload)
    {
        if (_api && _toastView != 0) {
            _api->ShowView(_toastView, true);  // the player may have hidden it
            _api->InteropCall(_toastView, "sncasual_toast", a_payload.c_str());
            logger::info("Scene popup sent to view {}: {}", _toastView, a_payload);
            if (_toastAckBound && !_toastAcked && _toastSentAt == 0) {
                _toastSentAt = std::chrono::steady_clock::now().time_since_epoch().count();
            }
        }
    }

    json ConfigUI::StateJson() const
    {
        json meta;
        meta["version"] = SNCASUAL_VERSION_STRING;
        meta["sexlabFound"] = SexLab::Found();
        meta["ostimFound"] = SexLab::OStimLoaded();
        meta["arousalModFound"] = Arousal::ArousalModFound();
        meta["usingArousalMod"] = Arousal::UsingArousalMod();
        meta["skyrimnetFound"] = SkyrimNet::Available();
        meta["skyrimnetProblem"] = SkyrimNet::Problem();
        meta["profiles"] = Profiles::List();
        meta["activeEncounters"] = Core::Get().ActiveEncounters();
        meta["slenFound"] = Relationships::SlenLoaded();
        meta["bondCount"] = Relationships::BondCount();
        return { { "settings", Settings::ToJson() }, { "defaults", json(SettingsData{}) }, { "meta", std::move(meta) } };
    }

    void ConfigUI::PushState()
    {
        Send("sncasual_state", StateJson());
    }

    void ConfigUI::Send(const char* a_channel, const json& a_data)
    {
        if (!_api || _view == 0) {
            return;
        }
        const auto text = Dump(a_data);
        _api->InteropCall(_view, a_channel, text.c_str());
    }

    void ConfigUI::Handle(const Message& a_message)
    {
        const auto& channel = a_message.channel;
        const auto data = json::parse(a_message.payload, nullptr, false);

        if (channel == "sncasual_request") {
            PushState();
            return;
        }
        if (channel == "sncasual_toast_ack") {
            if (!_toastAcked) {
                logger::info("Scene popup page confirmed it received a popup");
            }
            _toastAcked = true;
            return;
        }
        if (channel == "sncasual_consent") {
            const auto id = data.is_object() ? data.value("id", 0u) : 0u;
            const auto answer = data.is_object() ? data.value("answer", std::string{}) : std::string{};
            if (!_consentActive || id != _consentId) {
                return;
            }
            if (answer == "shown") {
                _consentAcked = true;
            } else {
                FinishConsent(answer == "yes", "consent box");
            }
            return;
        }
        if (channel == "sncasual_location") {
            // "Add current location" on the Filters tab.
            Send("sncasual_location_result", { { "entry", Rules::CurrentLocationEntry() } });
            return;
        }
        if (channel == "sncasual_close") {
            if (_api && _mod) {
                if (_api->CancelUIModeRequest) {
                    _api->CancelUIModeRequest(_mod);  // a close before our entry ran
                }
                _api->ReleaseUIMode(_mod);
                if (_view != 0) {
                    _api->ShowView(_view, false);  // ReleaseUIMode never hides the view
                }
            }
            return;
        }
        if (channel == "sncasual_save") {
            std::string error;
            bool ok = false;
            if (data.is_object() && data.contains("settings")) {
                ok = Settings::ApplyJson(data["settings"], error);
            } else {
                error = "Malformed save message";
            }
            Send("sncasual_saved", { { "ok", ok }, { "error", error }, { "settings", Settings::ToJson() } });
            if (ok) {
                logger::info("Settings saved from the settings page");
            }
            return;
        }
        if (channel == "sncasual_profile") {
            const auto action = data.is_object() ? data.value("action", std::string{}) : std::string{};
            const auto name = data.is_object() ? data.value("name", std::string{}) : std::string{};
            std::string error;
            bool ok = true;
            if (action == "save") {
                ok = Profiles::Save(name, error);
            } else if (action == "load") {
                ok = Profiles::Load(name, error);
            } else if (action == "delete") {
                ok = Profiles::Delete(name, error);
            } else if (action == "reset") {
                Settings::ResetToDefaults();  // the built-in values, never the Default profile
                logger::info("Settings restored to the built-in defaults from the settings page");
            } else if (action != "list") {
                ok = false;
                error = "Unknown profile action";
            }
            Send("sncasual_profile_result", { { "ok", ok }, { "error", error }, { "action", action },
                                            { "profiles", Profiles::List() }, { "settings", Settings::ToJson() } });
            return;
        }
        if (channel == "sncasual_debug") {
            const auto cmd = data.is_object() ? data.value("cmd", std::string{}) : std::string{};
            if (cmd == "poll") {
                Core::Get().DebugPollNow();
            } else if (cmd == "clearScenes") {
                Core::Get().ClearActiveScenes();
            } else if (cmd == "toast") {
                ShowToast("Rina and Saga (test popup)");
            } else if (cmd == "clearBonds") {
                Relationships::ClearBonds();
            }
            Send("sncasual_debug_result", Core::Get().DebugScan());
            return;
        }
        logger::warn("Unknown page message on {}", channel);
    }
}

namespace SNCasual
{
    namespace
    {
        // The vanilla message box's answer: button 0 is the first button ("Yes").
        class ConsentCallback : public RE::IMessageBoxCallback
        {
        public:
            explicit ConsentCallback(std::uint32_t a_id) :
                _id(a_id) {}
            ~ConsentCallback() override = default;

            void Run(Message a_msg) override
            {
                const auto raw = static_cast<std::int32_t>(a_msg);
                const bool yes = raw == 0 || raw == 4;  // some runtimes report buttons from 4
                logger::info("Consent #{}: vanilla message box answered (button {}) -> {}", _id, raw, yes ? "yes" : "no");
                SKSE::GetTaskInterface()->AddTask([id = _id, yes]() { Core::Get().OnConsent(id, yes); });
            }

        private:
            std::uint32_t _id;
        };

        bool ShowVanillaBox(const std::string& a_text, std::uint32_t a_id)
        {
            RE::BSString body{ a_text.c_str() };
            RE::BSTArray<RE::BSString> buttons;
            buttons.push_back(RE::BSString{ "Yes" });
            buttons.push_back(RE::BSString{ "No" });
            RE::BSTSmartPointer<RE::IMessageBoxCallback> callback{ new ConsentCallback(a_id) };
            if (!REL::Module::IsVR()) {
                // MessageBoxData is not registered with the UI-data factory on AE: use the engine's
                // typed message-box entry (SE 51421, AE 52270, AE 1.6.1130+ 442726).
                using Create = bool (*)(RE::BSString&, const RE::BSTSmartPointer<RE::IMessageBoxCallback>&, std::uint8_t, std::int32_t, std::int32_t,
                    const RE::BSTArray<RE::BSString>&);
                const auto aeId = REL::Module::get().version() >= REL::Version{ 1, 6, 1130, 0 } ? 442726ULL : 52270ULL;
                static REL::Relocation<Create> create{ REL::RelocationID{ 51421ULL, aeId } };
                return create(body, callback, std::uint8_t{ 0 }, std::int32_t{ 4 }, std::int32_t{ 10 }, buttons);
            }
            auto* queue = RE::UIMessageQueue::GetSingleton();
            auto* strings = RE::InterfaceStrings::GetSingleton();
            if (!queue || !strings) {
                return false;
            }
            auto* data = static_cast<RE::MessageBoxData*>(queue->CreateUIMessageData(strings->messageBoxData));
            if (!data) {
                return false;
            }
            data->bodyText = body;
            data->buttonText = buttons;
            data->callback = callback;
            data->unk38 = 4;
            data->unk3C = 1;
            data->unk48 = 10;
            data->unk4C = 0;
            data->unk4D = 0;
            data->unk4E = 0;
            data->unk4F = 1;
            data->QueueMessage();
            return true;
        }
    }

    void ConfigUI::AskConsent(std::uint32_t a_id, const std::string& a_text)
    {
        _consentId = a_id;
        _consentText = a_text;
        _consentAcked = false;
        _consentActive = false;
        if (!Available()) {
            VanillaConsent(a_id, a_text);
            return;
        }
        if (_consentView == 0 || !_api->IsViewValid(_consentView)) {
            _consentView = 0;
            _api->FindView(_mod, kConsentViewName, &_consentView);
        }
        if (_consentView == 0) {
            logger::warn("Consent box: the consent view does not exist (see Magelight.log); using the vanilla message box");
            VanillaConsent(a_id, a_text);
            return;
        }
        if (_consentBoundView != _consentView) {
            const auto r = _api->RegisterJSListenerEx(_consentView, "sncasual_consent", &ConfigUI::OnListener, const_cast<char*>("sncasual_consent"));
            if (r != ML::Result::Ok) {
                logger::warn("Consent box: could not listen for answers ({}); using the vanilla message box", static_cast<int>(r));
                VanillaConsent(a_id, a_text);
                return;
            }
            _consentBoundView = _consentView;
        }
        _api->ShowView(_consentView, true);
        const auto r = _api->RequestUIMode(_consentView, ML::kUIModeFlagPause | ML::kUIModeFlagNoTextEntry);
        if (r != ML::Result::Ok) {
            logger::warn("Consent box: UI mode not available ({}); using the vanilla message box", static_cast<int>(r));
            _api->ShowView(_consentView, false);
            VanillaConsent(a_id, a_text);
            return;
        }
        _consentActive = true;
        _consentAskedAt = std::chrono::steady_clock::now();
        const json payload{ { "id", a_id }, { "text", a_text }, { "title", "SkyrimNet Casual Encounters" } };
        _api->InteropCall(_consentView, "sncasual_consent_ask", Dump(payload).c_str());
        logger::info("Consent #{}: box shown", a_id);
    }

    void ConfigUI::VanillaConsent(std::uint32_t a_id, const std::string& a_text)
    {
        if (!ShowVanillaBox(a_text, a_id)) {
            logger::error("Consent #{}: the vanilla message box could not be shown either; treating it as no", a_id);
            Core::Get().OnConsent(a_id, false);
        }
    }

    void ConfigUI::FinishConsent(bool a_yes, const char* a_how)
    {
        if (!_consentActive) {
            return;
        }
        _consentActive = false;
        logger::info("Consent #{}: {} ({})", _consentId, a_yes ? "yes" : "no", a_how);
        if (_api && _mod) {
            if (_api->GetUIModeOwner() == _mod) {
                _api->ReleaseUIMode(_mod);
            }
            if (_consentView != 0) {
                _api->ShowView(_consentView, false);
            }
        }
        Core::Get().OnConsent(_consentId, a_yes);
    }
}
