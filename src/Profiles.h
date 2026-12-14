#pragma once

// Named settings profiles: JSON files in
// Documents/My Games/Skyrim Special Edition/SKSE/SNCasual/Profiles/<name>.json.
// They carry settings between characters. A profile named "Default" is applied
// automatically when a new game starts.

namespace SNCasual
{
    class Profiles
    {
    public:
        static std::vector<std::string> List();
        static bool Save(const std::string& a_name, std::string& a_error);
        static bool Load(const std::string& a_name, std::string& a_error);
        static bool Delete(const std::string& a_name, std::string& a_error);
        static void ApplyDefaultIfPresent();

        // Letters, digits, space, '-' and '_' only, 1..40 characters; "" if nothing is left.
        static std::string Sanitize(const std::string& a_name);

    private:
        static std::optional<std::filesystem::path> Directory();
    };
}
