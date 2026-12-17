#include "Hotkeys.h"

#include "ConfigUI.h"
#include "Core.h"
#include "Settings.h"

namespace SNCasual
{
    namespace
    {
        bool InputBlocked()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return true;
            }
            // Not while a menu pauses the game, the console is open, or any
            // Magelight page (ours included) holds the keyboard.
            if (ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME)) {
                return true;
            }
            return ConfigUI::Get().IsUIModeActive();
        }
    }

    Hotkeys* Hotkeys::Get()
    {
        static Hotkeys sink;
        return &sink;
    }

    void Hotkeys::Register()
    {
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink(Get());
            logger::info("Hotkey listener registered");
        }
    }

    RE::BSEventNotifyControl Hotkeys::ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*)
    {
        if (!a_event) {
            return RE::BSEventNotifyControl::kContinue;
        }
        auto& general = Settings::Get().general;
        if (general.hotkeyOpenSettings == 0 && general.hotkeyToggleMod == 0) {
            return RE::BSEventNotifyControl::kContinue;
        }

        for (auto* event = *a_event; event; event = event->next) {
            if (event->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) {
                continue;
            }
            auto* button = event->AsButtonEvent();
            if (!button || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard || !button->IsDown()) {
                continue;
            }
            const auto key = button->GetIDCode();
            if (key == 0) {
                continue;
            }
            if (key != general.hotkeyOpenSettings && key != general.hotkeyToggleMod) {
                continue;
            }
            if (InputBlocked()) {
                continue;
            }
            if (key == general.hotkeyOpenSettings) {
                ConfigUI::Get().OpenSettings();
            } else {
                general.enabled = !general.enabled;
                // Always shown, whatever the notification setting: the player pressed a key.
                RE::SendHUDMessage::ShowHUDMessage(general.enabled ? "SNCasual enabled" : "SNCasual disabled");
                logger::info("SNCasual {} by hotkey", general.enabled ? "enabled" : "disabled");
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }
}
