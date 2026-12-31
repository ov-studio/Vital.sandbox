/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Tool: index.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Vital Tools
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Vital/pch.h>
#include <Vital.sandbox/Tool/version.h>
#include <Vital.sandbox/Tool/log.h>
#include <Vital.sandbox/Tool/stack.h>


////////////
// Vital //
////////////

namespace Vital::Tool {
    inline std::thread::id main_thread_id;
    inline std::function<void(const std::string&, const std::string&)> print_sink;

    inline godot::String to_godot_string(const std::string& input) {
        return godot::String::utf8(input.c_str());
    }

    inline std::string to_std_string(const godot::String& input) {
        return std::string(input.utf8().get_data());
    }

    template<typename T, std::enable_if_t<std::is_arithmetic_v<T>, int> = 0>
    inline std::string to_std_string(T value) {
        return std::to_string(value);
    }

    inline std::string to_lower(std::string value) {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }
    
    inline std::vector<std::string> to_std_vector(const godot::PackedStringArray& input) {
        std::vector<std::string> result;
        result.reserve(input.size());
        for (int i = 0; i < input.size(); ++i) result.push_back(to_std_string(input[i]));
        return result;
    }

    inline godot::PackedStringArray to_godot_string_array(const std::vector<std::string>& input) {
        godot::PackedStringArray result;
        for (const auto& value : input) result.push_back(to_godot_string(value));
        return result;
    }

    inline bool is_main_thread() {
        return std::this_thread::get_id() == Tool::main_thread_id;
    }

    inline void assert_main_thread(const char* fn_name) {
        if (is_main_thread()) return;
        throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("`{}()` called off the main thread. Wrap the call in `Engine::Core::execute()`.", fn_name));
    }

    inline bool is_runtime() { 
        if (godot::Engine::get_singleton() -> is_editor_hint()) return false;
        godot::PackedStringArray args = godot::OS::get_singleton() -> get_cmdline_args();
        for (int i = 0; i < args.size(); i++) {
            if (args[i] == "--headless" || args[i] == "--export-release" || args[i] == "--export-debug") return false;
        }
        return true;
    }

    inline uint64_t get_tick() {
        return godot::Time::get_singleton() -> get_ticks_msec();
    }

    inline const std::string get_platform() { 
        #if defined(VSDK_Client)
            return "client";
        #else
            return "server";
        #endif
    }

    inline const std::string get_device() {
        return Tool::to_std_string(godot::OS::get_singleton() -> get_name().to_lower());
    }

    #if defined(VSDK_Client)
    inline std::string get_username() {
        godot::String username;
        #if defined(_WIN32)
            username = godot::OS::get_singleton() -> get_environment("USERNAME");
        #else
            username = godot::OS::get_singleton() -> get_environment("USER");
            if (username.is_empty()) username = godot::OS::get_singleton() -> get_environment("LOGNAME");
        #endif
        return username.is_empty() ? "Unnamed" : Tool::to_std_string(username);
    }
    #endif

    inline Tool::Stack get_timestamp() {
        Tool::Stack timestamp;
        godot::Dictionary datetime = godot::Time::get_singleton() -> get_datetime_dict_from_system();
        timestamp.object["hour"] = int(datetime["hour"]);
        timestamp.object["minute"] = int(datetime["minute"]);
        timestamp.object["second"] = int(datetime["second"]);
        timestamp.object["day"] = int(datetime["day"]);
        timestamp.object["month"] = int(datetime["month"]);
        timestamp.object["year"] = int(datetime["year"]);
        return timestamp;
    }

    inline std::string get_timestamp_clock() {
        auto timestamp = get_timestamp();
        return fmt::format(
            "{:02d}:{:02d}:{:02d}",
            timestamp.object.at("hour").as<int32_t>(),
            timestamp.object.at("minute").as<int32_t>(),
            timestamp.object.at("second").as<int32_t>()
        );
    }

    inline std::string get_timestamp_tag() {
        auto timestamp = get_timestamp();
        return fmt::format(
            "{:04d}{:02d}{:02d}_{:02d}{:02d}{:02d}",
            timestamp.object.at("year").as<int32_t>(),
            timestamp.object.at("month").as<int32_t>(),
            timestamp.object.at("day").as<int32_t>(),
            timestamp.object.at("hour").as<int32_t>(),
            timestamp.object.at("minute").as<int32_t>(),
            timestamp.object.at("second").as<int32_t>()
        );
    }

    template<typename... Args>
    inline std::string get_directory(Args&&... args) {
        std::string base = Tool::to_std_string(godot::OS::get_singleton() -> get_executable_path().get_base_dir());
        ((base += fmt::format("/{}", std::forward<Args>(args))), ...);
        return base;
    }

    static std::string indent(int level) {
        #if defined(VSDK_Client)
            return std::string(level, '\t');
        #else
            return std::string(level*2, ' ');
        #endif
    }

    template<typename... Args>
    inline void print(const std::string& mode, Args&&... args) {
        std::ostringstream oss;
        bool first = true;
        ((oss << (first ? (first = false, "") : " ") << std::forward<Args>(args)), ...);
        if (print_sink) print_sink(mode, oss.str());
    }

    inline void log(const std::string& mode, std::string_view source, const std::string& message) {
        print(mode, fmt::format("{}: {}", source, message));
    }

    inline bool contains_wildcard(const std::string& input) {
        return input.find('*') != std::string::npos;
    }

    inline bool match_wildcard(const std::string& pattern, const std::string& input) {
        const char* p = pattern.c_str();
        const char* n = input.c_str();
        const char* star = nullptr;
        const char* match = n;
        while (*n) {
            if (*p == '*') { star = p++; match = n; }
            else if (*p == *n) { p++; n++; }
            else if (star) { p = star + 1; n = ++match; }
            else return false;
        }
        while (*p == '*') p++;
        return *p == '\0';
    }
}