#include "SexLabBridge.h"

#include "Arousal.h"
#include <windows.h>

namespace SNCasual
{
    namespace
    {
        RE::TESFaction* g_animating{ nullptr };
        RE::TESFaction* g_gender{ nullptr };
        bool g_found{ false };

        bool Dispatch(std::string_view a_function, RE::BSScript::IFunctionArguments* a_args)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                delete a_args;
                return false;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            const bool ok = vm->DispatchStaticCall("SNCasual_SexLab"sv, a_function, a_args, callback);
            if (!ok) {
                logger::error("Could not call SNCasual_SexLab.{} (is SNCasual_SexLab.pex installed?)", a_function);
            }
            return ok;
        }
    }

    void SexLab::SetForms(RE::TESFaction* a_animating, RE::TESFaction* a_gender, bool a_found)
    {
        g_animating = a_animating;
        g_gender = a_gender;
        g_found = a_found;
        logger::info("SexLab {}; animating faction {}, gender faction {}",
            a_found ? "found" : "NOT found", a_animating ? "ok" : "missing", a_gender ? "ok" : "missing");
    }

    namespace
    {
        // Last IsLocked answer per actor. Written by the VM's callback, read on the game thread.
        std::mutex g_lockMutex;
        std::unordered_map<RE::FormID, bool> g_locked;

        class LockAnswer final : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit LockAnswer(RE::FormID a_actor) : _actor(a_actor) {}
            void operator()(RE::BSScript::Variable a_result) override
            {
                const bool locked = a_result.IsBool() && a_result.GetBool();
                std::scoped_lock lock(g_lockMutex);
                g_locked[_actor] = locked;
            }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            RE::FormID _actor;
        };
    }

    bool SexLab::LockerAvailable()
    {
        static const bool available = GetModuleHandleW(L"SkyrimNet_SexLab.dll") != nullptr;
        return available;
    }

    void SexLab::QueryLock(RE::Actor* a_actor)
    {
        if (!a_actor || !LockerAvailable()) {
            return;
        }
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) {
            return;
        }
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new LockAnswer(a_actor->GetFormID()) };
        RE::Actor* actor = a_actor;
        vm->DispatchStaticCall("SkyrimNet_SexLab_Locker"sv, "IsLocked"sv, RE::MakeFunctionArguments(std::move(actor)), callback);
    }

    bool SexLab::IsLocked(RE::FormID a_actor)
    {
        std::scoped_lock lock(g_lockMutex);
        const auto it = g_locked.find(a_actor);
        return it != g_locked.end() && it->second;
    }

    void SexLab::ForgetLock(RE::FormID a_actor)
    {
        std::scoped_lock lock(g_lockMutex);
        g_locked.erase(a_actor);
    }

    bool SexLab::Found() { return g_found; }
    bool SexLab::HasAnimatingFaction() { return g_animating != nullptr; }

    bool SexLab::IsAnimating(RE::Actor* a_actor)
    {
        return a_actor && g_animating && a_actor->IsInFaction(g_animating);
    }

    namespace
    {
        // Looked up once, after the data has loaded; OStim is optional.
        RE::TESFaction* OStimFaction()
        {
            static RE::TESFaction* faction = nullptr;
            static bool looked = false;
            if (!looked) {
                if (auto* dh = RE::TESDataHandler::GetSingleton(); dh && RE::PlayerCharacter::GetSingleton()) {
                    looked = true;
                    if (dh->LookupModByName("OStim.esp"sv)) {
                        faction = dh->LookupForm<RE::TESFaction>(0xECA, "OStim.esp"sv);
                    }
                    logger::info("OStim {}", faction ? "found: OStim scenes count as busy, and OStim can start scenes" : "not loaded");
                }
            }
            return faction;
        }
    }

    bool SexLab::InOStim(RE::Actor* a_actor)
    {
        auto* faction = OStimFaction();
        return a_actor && faction && a_actor->IsInFaction(faction);
    }

    bool SexLab::OStimLoaded() { return OStimFaction() != nullptr; }

    namespace
    {
        struct Evaluation
        {
            std::int32_t result{ 0 };
            std::chrono::steady_clock::time_point at{};
        };
        std::mutex g_ostimNetMutex;
        std::unordered_map<RE::FormID, Evaluation> g_evaluations;
        std::map<std::string, std::uint32_t> g_sceneTypes;

        void ReadFormIds(const json& a_list, std::vector<RE::FormID>& a_out)
        {
            if (!a_list.is_array()) {
                return;
            }
            for (const auto& id : a_list) {
                if (id.is_number_unsigned() || id.is_number_integer()) {
                    a_out.push_back(id.get<std::uint32_t>());
                } else if (id.is_string()) {
                    try {
                        a_out.push_back(static_cast<RE::FormID>(std::stoul(id.get<std::string>(), nullptr, 0)));
                    } catch (...) {
                    }
                }
            }
        }

        class OStimNetSink final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
        {
        public:
            static OStimNetSink* Get()
            {
                static OStimNetSink sink;
                return &sink;
            }

            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
            {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::string_view name{ a_event->eventName.c_str() ? a_event->eventName.c_str() : "" };
                if (name != "ostimnet_sexual_evaluation_finished" && name != "ostimnet_nonsexual_evaluation_finished") {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto result = static_cast<std::int32_t>(a_event->numArg);
                if (result != 1 && result != 2) {
                    return RE::BSEventNotifyControl::kContinue;  // 0: an LLM error, no answer either way
                }
                const auto j = json::parse(a_event->strArg.c_str() ? a_event->strArg.c_str() : "", nullptr, false);
                std::vector<RE::FormID> ids;
                if (!j.is_discarded() && j.is_object()) {
                    for (const char* key : { "main", "secondary", "originalParticipants" }) {
                        if (j.contains(key)) {
                            ReadFormIds(j[key], ids);
                        }
                    }
                }
                if (ids.empty()) {
                    logger::debug("{} ({}) named no actors", name, result == 1 ? "accepted" : "declined");
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto now = std::chrono::steady_clock::now();
                {
                    std::scoped_lock lock(g_ostimNetMutex);
                    for (auto id : ids) {
                        g_evaluations[id] = { result, now };
                    }
                    if (g_evaluations.size() > 256) {
                        std::erase_if(g_evaluations, [&](const auto& kv) { return now - kv.second.at > std::chrono::minutes(10); });
                    }
                }
                logger::info("OStimNet evaluation {} for {} actor(s) ({})", result == 1 ? "accepted" : "declined", ids.size(), name);
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class ThreadTypeAnswer final : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit ThreadTypeAnswer(std::uint32_t a_approachId) : _approachId(a_approachId) {}
            void operator()(RE::BSScript::Variable a_result) override
            {
                std::string type = a_result.IsString() ? std::string(a_result.GetString()) : std::string{};
                if (type.empty()) {
                    type = "unknown";
                }
                {
                    std::scoped_lock lock(g_ostimNetMutex);
                    ++g_sceneTypes[type];
                }
                logger::info("Approach #{}: the OStim scene is {}", _approachId,
                    type == "care" ? "a hug or kiss (care)" : type == "dance" ? "a dance" : type == "sexual" ? "sexual" : "of unknown type");
            }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            std::uint32_t _approachId;
        };

        class SceneIdAnswer final : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit SceneIdAnswer(std::uint32_t a_approachId) : _approachId(a_approachId) {}
            void operator()(RE::BSScript::Variable a_result) override
            {
                const std::int32_t thread = a_result.IsInt() ? a_result.GetSInt() : -1;
                auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                if (thread < 0 || !vm) {
                    logger::info("Approach #{}: OStim scene id not found", _approachId);
                    return;
                }
                RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new ThreadTypeAnswer(_approachId) };
                vm->DispatchStaticCall("OStimNet"sv, "GetThreadType"sv, RE::MakeFunctionArguments(std::int32_t{ thread }), callback);
            }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            std::uint32_t _approachId;
        };
    }

    void SexLab::ListenToOStimNet()
    {
        if (!OStimNetLoaded()) {
            return;
        }
        if (auto* mods = SKSE::GetModCallbackEventSource()) {
            static bool registered = false;
            if (!registered) {
                mods->AddEventSink(OStimNetSink::Get());
                registered = true;
                logger::info("OStimNet found: approaches wait for its evaluations, and OStim scene types are logged");
            }
        }
    }

    bool SexLab::OStimNetLoaded()
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        return dh && dh->LookupModByName("TT_OStimNet.esp"sv);
    }

    std::int32_t SexLab::OStimNetEvaluation(RE::FormID a_actor, std::chrono::steady_clock::time_point a_since)
    {
        std::scoped_lock lock(g_ostimNetMutex);
        const auto it = g_evaluations.find(a_actor);
        return it != g_evaluations.end() && it->second.at > a_since ? it->second.result : 0;
    }

    void SexLab::NoteOStimSceneType(std::uint32_t a_approachId, RE::Actor* a_actor)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!a_actor || !vm || !OStimNetLoaded()) {
            return;
        }
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new SceneIdAnswer(a_approachId) };
        RE::Actor* actor = a_actor;
        vm->DispatchStaticCall("OActor"sv, "GetSceneID"sv, RE::MakeFunctionArguments(std::move(actor)), callback);
    }

    std::map<std::string, std::uint32_t> SexLab::OStimSceneTypes()
    {
        std::scoped_lock lock(g_ostimNetMutex);
        return g_sceneTypes;
    }

    bool SexLab::StartOStimScene(std::uint32_t a_requestId, const std::vector<RE::Actor*>& a_actors, bool a_solo, bool a_preferBed)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm || a_actors.empty() || !OStimLoaded()) {
            return false;
        }
        std::vector<RE::Actor*> actors = a_actors;
        auto* args = RE::MakeFunctionArguments(static_cast<std::int32_t>(a_requestId), std::move(actors), std::move(a_solo), std::move(a_preferBed));
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
        const bool ok = vm->DispatchStaticCall("SNCasual_OStim"sv, "StartScene"sv, args, callback);
        if (!ok) {
            logger::error("Could not call SNCasual_OStim.StartScene (is SNCasual_OStim.pex installed?)");
        }
        return ok;
    }

    bool SexLab::IsCreature(RE::Actor* a_actor)
    {
        return a_actor && !a_actor->HasKeywordString("ActorTypeNPC"sv);
    }

    bool SexLab::IsMaleLike(SLGender a_gender)
    {
        return a_gender == SLGender::kMale || a_gender == SLGender::kFuta || a_gender == SLGender::kCreatureMale;
    }

    SLGender SexLab::GetGender(RE::Actor* a_actor)
    {
        const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
        const bool baseFemale = base && base->GetSex() == RE::SEX::kFemale;

        if (IsCreature(a_actor)) {
            return baseFemale ? SLGender::kCreatureFemale : SLGender::kCreatureMale;
        }

        // SexLab records a gender override ("treat as male/female") as the actor's
        // rank in its gender faction: 0 = male, 1 = female.
        if (g_gender && a_actor->IsInFaction(g_gender)) {
            const auto rank = a_actor->GetFactionRank(g_gender, a_actor->IsPlayerRef());
            if (rank == 0) {
                return baseFemale ? SLGender::kFuta : SLGender::kMale;
            }
            if (rank == 1) {
                return SLGender::kFemale;
            }
        }
        return baseFemale ? SLGender::kFemale : SLGender::kMale;
    }

    bool SexLab::StartScene(std::uint32_t a_requestId, const std::vector<RE::Actor*>& a_actors,
        bool a_solo, bool a_preferBed, float a_bedRadius)
    {
        if (a_actors.empty()) {
            return false;
        }
        std::vector<RE::Actor*> actors = a_actors;
        auto* args = RE::MakeFunctionArguments(
            static_cast<std::int32_t>(a_requestId), std::move(actors), std::move(a_solo), std::move(a_preferBed), std::move(a_bedRadius));
        return Dispatch("StartScene"sv, args);
    }

    void SexLab::RequestInit()
    {
        // Without SexLab.esm (an OStim-only game) SNCasual_SexLab cannot link, so it is never called:
        // the DLL says "not found" itself and looks up the arousal mod's faction here.
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (dh && !dh->LookupModByName("SexLab.esm"sv)) {
            SetForms(nullptr, nullptr, false);
            Arousal::SetArousalModFaction(dh->LookupModByName("SexLabAroused.esm"sv) ?
                                              dh->LookupForm<RE::TESFaction>(0x03FC36, "SexLabAroused.esm"sv) :
                                              nullptr);
            return;
        }
        Dispatch("Init"sv, RE::MakeFunctionArguments());
    }
}
