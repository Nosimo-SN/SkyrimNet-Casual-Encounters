#include "Profiles.h"

#include "Settings.h"

namespace SNCasual
{
    std::optional<std::filesystem::path> Profiles::Directory()
    {
        auto base = logger::log_directory();
        if (!base) {
            return std::nullopt;
        }
        auto dir = *base / "SNCasual" / "Profiles";
        std::error_code ec;
        if (!std::filesystem::exists(dir, ec)) {
            std::filesystem::create_directories(dir, ec);
            // First run after the rename from SNCE: copy the profiles saved under SKSE/SNCE/Profiles.
            for (const auto& entry : std::filesystem::directory_iterator(*base / "SNCE" / "Profiles", ec)) {
                if (entry.is_regular_file() && entry.path().extension() == ".json") {
                    std::error_code copyEc;
                    std::filesystem::copy_file(entry.path(), dir / entry.path().filename(), std::filesystem::copy_options::skip_existing, copyEc);
                    if (!copyEc) {
                        logger::info("Copied profile {} from the old SKSE/SNCE/Profiles folder", entry.path().filename().string());
                    }
                }
            }
        }
        return dir;
    }

    std::string Profiles::Sanitize(const std::string& a_name)
    {
        std::string out;
        for (char ch : a_name) {
            const auto u = static_cast<unsigned char>(ch);
            if (std::isalnum(u) || ch == ' ' || ch == '-' || ch == '_') {
                out.push_back(ch);
            }
            if (out.size() >= 40) {
                break;
            }
        }
        while (!out.empty() && out.back() == ' ') {
            out.pop_back();
        }
        while (!out.empty() && out.front() == ' ') {
            out.erase(out.begin());
        }
        return out;
    }

    std::vector<std::string> Profiles::List()
    {
        std::vector<std::string> names;
        auto dir = Directory();
        if (!dir) {
            return names;
        }
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(*dir, ec)) {
            if (entry.is_regular_file() && entry.path().extension() == ".json") {
                names.push_back(entry.path().stem().string());
            }
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    bool Profiles::Save(const std::string& a_name, std::string& a_error)
    {
        const auto name = Sanitize(a_name);
        auto dir = Directory();
        if (name.empty() || !dir) {
            a_error = name.empty() ? "Profile name is empty" : "Profile folder not available";
            return false;
        }
        std::ofstream file(*dir / (name + ".json"), std::ios::trunc);
        if (!file) {
            a_error = "Could not write the profile file";
            return false;
        }
        file << Settings::ToJson().dump(2);
        return true;
    }

    bool Profiles::Load(const std::string& a_name, std::string& a_error)
    {
        const auto name = Sanitize(a_name);
        auto dir = Directory();
        if (name.empty() || !dir) {
            a_error = "Profile not found";
            return false;
        }
        std::ifstream file(*dir / (name + ".json"));
        if (!file) {
            a_error = "Profile not found";
            return false;
        }
        const auto data = json::parse(file, nullptr, false);
        if (data.is_discarded()) {
            a_error = "Profile file is not valid JSON";
            return false;
        }
        return Settings::ApplyJson(data, a_error);
    }

    bool Profiles::Delete(const std::string& a_name, std::string& a_error)
    {
        const auto name = Sanitize(a_name);
        auto dir = Directory();
        std::error_code ec;
        if (name.empty() || !dir || !std::filesystem::remove(*dir / (name + ".json"), ec)) {
            a_error = "Profile not found";
            return false;
        }
        return true;
    }

    void Profiles::ApplyDefaultIfPresent()
    {
        auto dir = Directory();
        if (!dir || !std::filesystem::exists(*dir / "Default.json")) {
            return;
        }
        std::string error;
        if (Load("Default", error)) {
            logger::info("Applied the Default profile (allowPlayer={})", Settings::Get().participants.allowPlayer);
        } else {
            logger::warn("Default profile not applied: {}", error);
        }
    }
}
