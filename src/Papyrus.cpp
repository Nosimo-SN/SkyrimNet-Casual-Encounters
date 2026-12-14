#include "Papyrus.h"

#include "Arousal.h"
#include "ConfigUI.h"
#include "Core.h"
#include "Rules.h"
#include "SexLabBridge.h"

namespace SNCasual::Papyrus
{
    namespace
    {
        constexpr std::string_view kClass = "SNCasual_Native"sv;

        void OnSceneResult(RE::StaticFunctionTag*, std::int32_t a_requestId, std::int32_t a_threadId)
        {
            Core::Get().OnSceneResult(a_requestId, a_threadId);
        }

        void SetSexLabForms(RE::StaticFunctionTag*, RE::TESFaction* a_animating, RE::TESFaction* a_gender, bool a_found)
        {
            SexLab::SetForms(a_animating, a_gender, a_found);
        }

        void SetArousalFaction(RE::StaticFunctionTag*, RE::TESFaction* a_faction)
        {
            Arousal::SetArousalModFaction(a_faction);
        }

        RE::BSFixedString GetVersion(RE::StaticFunctionTag*)
        {
            return SNCASUAL_VERSION_STRING;
        }

        void SetSexLabVersion(RE::StaticFunctionTag*, std::int32_t a_version)
        {
            Core::Get().SetSexLabVersion(a_version);
        }

        void SetSexuality(RE::StaticFunctionTag*, RE::Actor* a_actor, std::int32_t a_value)
        {
            Rules::SetSexuality(a_actor, a_value);
        }

        void SetExcluded(RE::StaticFunctionTag*, RE::Actor* a_actor, bool a_excluded)
        {
            Rules::SetExcluded(a_actor, a_excluded);
        }

        bool IsExcluded(RE::StaticFunctionTag*, RE::Actor* a_actor)
        {
            return Rules::IsExcluded(a_actor);
        }

        void OpenSettings(RE::StaticFunctionTag*)
        {
            ConfigUI::Get().OpenSettings();
        }
    }

    bool Register(RE::BSScript::IVirtualMachine* a_vm)
    {
        a_vm->RegisterFunction("OnSceneResult"sv, kClass, OnSceneResult);
        a_vm->RegisterFunction("SetSexLabForms"sv, kClass, SetSexLabForms);
        a_vm->RegisterFunction("SetArousalFaction"sv, kClass, SetArousalFaction);
        a_vm->RegisterFunction("GetVersion"sv, kClass, GetVersion);
        a_vm->RegisterFunction("OpenSettings"sv, kClass, OpenSettings);
        a_vm->RegisterFunction("SetSexLabVersion"sv, kClass, SetSexLabVersion);
        a_vm->RegisterFunction("SetSexuality"sv, kClass, SetSexuality);
        a_vm->RegisterFunction("SetExcluded"sv, kClass, SetExcluded);
        a_vm->RegisterFunction("IsExcluded"sv, kClass, IsExcluded);
        return true;
    }
}
