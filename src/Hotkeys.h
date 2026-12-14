#pragma once

// Two optional keys, both unset by default and set on the settings page:
//   - Open settings: opens the SNCasual page directly (it is also a card in Magelight's mod list).
//   - Toggle mod:    turns SNCasual on or off and shows a notification.
// Keys are DirectInput scan codes, read from SKSE's input events on the game thread.

namespace SNCasual
{
    class Hotkeys final : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
        static Hotkeys* Get();
        static void Register();

        RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event,
            RE::BSTEventSource<RE::InputEvent*>* a_source) override;

    private:
        Hotkeys() = default;
    };
}
