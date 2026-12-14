#pragma once

#include <MagelightUI_API.h>

// Drives the settings page at Data/Magelight/SNCasual/ (manifest view "config").
// The DLL adopts the manifest mod at kDataLoaded, so the page is plugin-owned and
// no Papyrus is involved. The page appears as a card in Magelight's mod list
// ("launcher" in manifest.json); an optional SNCasual hotkey opens it directly.
//
// Page -> DLL (listeners):  sncasual_request, sncasual_save, sncasual_profile, sncasual_debug, sncasual_close
// DLL -> page (channels):   sncasual_state, sncasual_saved, sncasual_profile_result, sncasual_debug_result

namespace SNCasual
{
    class ConfigUI
    {
    public:
        static ConfigUI& Get();

        void Init();
        [[nodiscard]] bool Available() const { return _api != nullptr && _mod != 0; }
        [[nodiscard]] bool IsUIModeActive() const;

        void OpenSettings();
        void PushState();
        // Once a second from Core's tick: hide the page if it is still on screen
        // while SNCasual no longer holds UI mode (a safety net for any close path).
        void HideIfOrphaned();
        // Popup in the toast view (a click-through HUD page). Any thread.
        void ShowToast(const std::string& a_text, const std::string& a_title = "Scene started");
        // "" when Magelight UI is usable, else a sentence for the load-time popup.
        [[nodiscard]] std::string Problem() const { return _problem; }
        // Classic consent: SNCasual's own Yes/No box (view "consent"), or the vanilla message box when
        // that view cannot be shown. The answer goes to Core::OnConsent.
        void AskConsent(std::uint32_t a_id, const std::string& a_text);

    private:
        struct Message
        {
            std::string channel;
            std::string payload;
        };

        ConfigUI() = default;

        static void OnEvent(const MAGELIGHT_API::EventData* a_event, void* a_user);
        static void OnLog(int a_level, const char* a_message, void* a_user);
        static void OnListener(MAGELIGHT_API::ViewId a_view, const char* a_argument, void* a_user);
        static void OnGameTask(void* a_user);

        void BindView(MAGELIGHT_API::ViewId a_view);
        // ReleaseUIMode never hides a view; every way out must hide it too.
        void HideView();
        [[nodiscard]] bool ViewVisible() const;
        void Handle(const Message& a_message);
        void Send(const char* a_channel, const json& a_data);
        json StateJson() const;

        const MAGELIGHT_API::MagelightApi4* _api{ nullptr };
        MAGELIGHT_API::ModId _mod{ 0 };
        MAGELIGHT_API::ViewId _view{ 0 };
        std::uint32_t _orphanTicks{ 0 };
        MAGELIGHT_API::ViewId _toastView{ 0 };
        bool _toastReady{ false };
        std::vector<std::string> _pendingToasts;  // sent once the toast page is ready
        void SendToast(const std::string& a_payload);
        void CheckToastReceipt();
        bool _toastAckBound{ false };
        bool _toastAcked{ false };      // the page confirmed a popup this session
        bool _toastFallback{ false };   // use vanilla notifications instead
        std::int64_t _toastSentAt{ 0 };  // steady_clock ticks of the first unconfirmed send
        std::string _lastToastText;
        std::string _problem;
        // Consent box state.
        void VanillaConsent(std::uint32_t a_id, const std::string& a_text);
        void FinishConsent(bool a_yes, const char* a_how);
        MAGELIGHT_API::ViewId _consentView{ 0 };
        MAGELIGHT_API::ViewId _consentBoundView{ 0 };
        bool _consentActive{ false };
        bool _consentAcked{ false };
        std::uint32_t _consentId{ 0 };
        std::string _consentText;
        std::chrono::steady_clock::time_point _consentAskedAt{};
    };
}
