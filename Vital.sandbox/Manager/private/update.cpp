/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: update.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 02/11/2026
     Desc: Update Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#include <Vital.sandbox/Manager/public/update.h>


////////////////////////////
// Vital: Manager: Update //
////////////////////////////

// TODO: Improve
namespace Vital::Manager {
    // Helpers //
    std::string Update::Internal::to_native(std::string path) {
        #if defined(_WIN32)
        std::replace(path.begin(), path.end(), '/', '\\');
        #endif
        return path;
    }

    bool Update::Internal::is_safe_name(const std::string& value) {
        if (value.empty() || value.size() > 128 || value.front() == '.') return false;
        for (const char c : value) {
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-')) return false;
        }
        return true;
    }

    const char* Update::Internal::get_system() {
        #if defined(_WIN32)
            return "windows";
        #elif defined(__APPLE__)
            return "macos";
        #else
            return "linux";
        #endif
    }

    std::filesystem::path Update::Internal::get_directory() {
        return std::filesystem::path(Tool::get_directory("updates"));
    }

    void Update::Internal::set_pending(const std::string& tag, const std::string& file) {
        rapidjson::Document doc;
        doc.SetObject();
        auto& a = doc.GetAllocator();
        doc.AddMember("name", "Vital.sandbox", a);
        doc.AddMember("tag", rapidjson::Value(tag.c_str(), a), a);
        doc.AddMember("file", rapidjson::Value(file.c_str(), a), a);
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        doc.Accept(writer);
        std::ofstream out(Internal::get_directory() / "pending.json", std::ios::binary | std::ios::trunc);
        if (out) out << buffer.GetString();
    }

    void Update::Internal::log(const std::string& mode, const std::string& message) {
        Tool::print(mode, fmt::format("{}: {}", Name, message));
    }

    bool Update::Internal::launch(const std::filesystem::path& src, const std::filesystem::path& zip, const std::filesystem::path& pending) {
        auto* os = godot::OS::get_singleton();
        const std::string exe = Internal::to_native(Tool::to_std_string(os -> get_executable_path()));
        const std::string dst = Internal::to_native(Tool::to_std_string(os -> get_executable_path().get_base_dir()));
        const int64_t pid = os -> get_process_id();
        const auto dir = Internal::get_directory();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::string src_s = src.empty() ? "" : Internal::to_native(src.string());
        const std::string zip_s = zip.empty() ? "" : Internal::to_native(zip.string());
        const std::string pending_s = Internal::to_native(pending.string());

        #if defined(_WIN32)
            auto esc = [](std::string v) {
                std::string out;
                for (const char c : v) { out += c; if (c == '%') out += '%'; }
                return out;
            };
            const auto script = dir / "apply_update.bat";
            std::ofstream f(script, std::ios::binary | std::ios::trunc);
            if (!f) return false;
            f << "@echo off\r\n"
            << "setlocal\r\n"
            << "set \"PID=" << pid << "\"\r\n"
            << "set \"SRC=" << esc(src_s) << "\"\r\n"
            << "set \"ZIP=" << esc(zip_s) << "\"\r\n"
            << "set \"PENDING=" << esc(pending_s) << "\"\r\n"
            << "set \"DST=" << esc(dst) << "\"\r\n"
            << "set \"EXE=" << esc(exe) << "\"\r\n"
            << "set tries=0\r\n"
            << ":wait\r\n"
            << "tasklist /FI \"PID eq %PID%\" /FO CSV /NH 2>nul | find \"\"\"%PID%\"\"\" >nul\r\n"
            << "if not errorlevel 1 (\r\n"
            << "  timeout /t 1 /nobreak >nul\r\n"
            << "  goto wait\r\n"
            << ")\r\n"
            << "if not defined SRC goto launch\r\n"
            << "if not exist \"%SRC%\" goto launch\r\n"
            << ":copy\r\n"
            << "robocopy \"%SRC%\" \"%DST%\" /E /IS /IT /R:5 /W:1 /NFL /NDL /NJH /NJS /NP >nul\r\n"
            << "if %ERRORLEVEL% LSS 8 goto done\r\n"
            << "set /a tries+=1\r\n"
            << "if %tries% GEQ 5 goto launch\r\n"
            << "timeout /t 2 /nobreak >nul\r\n"
            << "goto copy\r\n"
            << ":done\r\n"
            << "rmdir /s /q \"%SRC%\" 2>nul\r\n"
            << "if defined ZIP del /q \"%ZIP%\" 2>nul\r\n"
            << "del /q \"%PENDING%\" 2>nul\r\n"
            << ":launch\r\n"
            << "start \"\" /D \"%DST%\" \"%EXE%\"\r\n"
            << "(goto) 2>nul & del \"%~f0\"\r\n";
            f.close();
            godot::PackedStringArray args;
            args.push_back("/c");
            args.push_back(Tool::to_godot_string(Internal::to_native(script.string())));
            return os -> create_process("cmd.exe", args, false) > 0;
        #else
            auto quote = [](const std::string& v) {
                std::string out = "'";
                for (const char c : v) { if (c == '\'') out += "'\\''"; else out += c; }
                return out + "'";
            };
            const auto script = dir / "apply_update.sh";
            std::ofstream f(script, std::ios::binary | std::ios::trunc);
            if (!f) return false;
            f << "#!/bin/sh\n"
            << "while kill -0 " << pid << " 2>/dev/null; do sleep 1; done\n"
            << "if [ -n " << quote(src_s) << " ] && [ -d " << quote(src_s) << " ]; then\n"
            << "  cp -Rf " << quote(src_s) << "/. " << quote(dst) << "/ && rm -rf " << quote(src_s) << " " << quote(zip_s) << " " << quote(pending_s) << "\n"
            << "fi\n"
            << "cd " << quote(dst) << " && nohup " << quote(exe) << " >/dev/null 2>&1 &\n"
            << "rm -f -- \"$0\"\n";
            f.close();
            godot::PackedStringArray args;
            args.push_back(Tool::to_godot_string(script.string()));
            return os -> create_process("/bin/sh", args, false) > 0;
        #endif
    }


    // Checkers //
    bool Update::is_outdated(const std::string& local, const std::string& remote) {
        return !local.empty() && !remote.empty() && local != remote;
    }

    bool Update::is_dev_build() {
        const auto& sdk = Tool::Version::SDK;
        return sdk.major == 0 && sdk.minor == 0 && sdk.patch == 0 && sdk.label == "dev";
    }


    // Getters //
    Update::Release Update::get_release() {
        Release out;
        try {
            rapidjson::Document doc;
            doc.Parse(Manager::Kit::get_release_json(sandbox_repo, Tool::Version::SDK.is_prerelease()).c_str());
            if (doc.HasParseError() || !doc.IsObject()) return out;
            if (doc.HasMember("tag_name") && doc["tag_name"].IsString()) out.tag = doc["tag_name"].GetString();
            const std::string suffix = fmt::format("-{}-{}.zip", Internal::get_system(), Tool::get_platform());
            if (doc.HasMember("assets") && doc["assets"].IsArray()) {
                for (const auto& asset : doc["assets"].GetArray()) {
                    if (!asset.IsObject() || !asset.HasMember("name") || !asset["name"].IsString()) continue;
                    if (!asset.HasMember("browser_download_url") || !asset["browser_download_url"].IsString()) continue;
                    const std::string name = asset["name"].GetString();
                    if (name.rfind("Vital.sandbox-", 0) != 0 || name.size() <= suffix.size()) continue;
                    if (name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
                    if (!Internal::is_safe_name(name)) continue;
                    out.asset_name = name;
                    out.asset_url = asset["browser_download_url"].GetString();
                    if (asset.HasMember("size") && asset["size"].IsUint64()) out.size = asset["size"].GetUint64();
                    if (asset.HasMember("digest") && asset["digest"].IsString()) out.digest = asset["digest"].GetString();
                    break;
                }
            }
        }
        catch (...) { /* offline / rate limited: no update info */ }
        return out;
    }

    Update::Status Update::get_status() {
        Status out;
        out.current = Tool::Version::SDK.to_string();
        out.release = get_release();
        out.kit_tag = std::get<0>(Manager::Kit::get_singleton() -> get_release());
        out.kit_local = Manager::Kit::get_singleton() -> get_version();
        out.sandbox_old = is_outdated(out.current, out.release.tag);
        out.kit_old = is_outdated(out.kit_local, out.kit_tag);
        return out;
    }

    Update::Pending Update::get_pending() {
        std::ifstream in(Internal::get_directory() / "pending.json", std::ios::binary);
        if (!in) return {};
        std::string raw{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        rapidjson::Document doc;
        doc.Parse(raw.c_str());
        if (doc.HasParseError() || !doc.IsObject()) return {};
        if (!doc.HasMember("tag") || !doc["tag"].IsString() || !doc.HasMember("file") || !doc["file"].IsString()) return {};
        Pending out{ doc["tag"].GetString(), doc["file"].GetString() };
        std::error_code ec;
        if (out.tag == Tool::Version::SDK.to_string()) {
            in.close();
            std::filesystem::remove_all(Internal::get_directory(), ec); // update was applied: drop the leftovers
            return {};
        }
        if (!Internal::is_safe_name(out.file) || !std::filesystem::exists(Internal::get_directory() / out.file, ec)) return {};
        return out;
    }


    // Managers //
    uint64_t Update::download(const Release& release, const std::function<void(uint64_t)>& progress) {
        if (busy.exchange(true)) throw std::runtime_error("another update is already downloading");
        struct Guard { ~Guard() { busy.store(false); } } guard;

        std::error_code ec;
        const auto dir = Internal::get_directory();
        std::filesystem::create_directories(dir, ec);
        const auto part = dir / (release.asset_name + ".part");
        const auto dest = dir / release.asset_name;
        try {
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("cannot write to the updates folder");
            uint64_t received = 0;
            bool write_failed = false;
            const bool completed = Tool::HTTP::stream(release.asset_url, {}, 120, true, nullptr, Tool::HTTP::DEFAULT_MAX_DOWNLOAD, [&](const char* data, size_t len) {
                out.write(data, static_cast<std::streamsize>(len));
                if (!out) { write_failed = true; return false; }
                received += len;
                if (progress) progress(received);
                return true;
            });
            out.close();
            if (write_failed) throw std::runtime_error("disk write failed");
            if (!completed) throw std::runtime_error("download interrupted");
            if (release.digest.rfind("sha256:", 0) == 0) {
                std::string expected = release.digest.substr(7);
                std::string actual = Tool::Crypto::hash_file("sha256", part.string());
                for (auto& c : expected) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                for (auto& c : actual) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (expected != actual) throw std::runtime_error("checksum mismatch, download discarded");
            }
            else if (release.size > 0 && received != release.size) throw std::runtime_error("incomplete download, size mismatch");

            std::filesystem::remove(dest, ec);
            ec.clear();
            std::filesystem::rename(part, dest, ec);
            if (ec) throw std::runtime_error("cannot finalise the download");
            Internal::set_pending(release.tag, release.asset_name);
            return received;
        }
        catch (...) {
            std::filesystem::remove(part, ec);
            throw;
        }
    }

    bool Update::extract(const std::string& file) {
        std::error_code ec;
        const auto dir = Internal::get_directory();
        const auto zip = dir / file;
        if (std::filesystem::exists(zip, ec) && Manager::Kit::get_singleton() -> extract(zip.string(), (dir / "extracted").string())) return true;
        std::filesystem::remove(zip, ec);
        std::filesystem::remove(dir / "pending.json", ec);
        return false;
    }

    bool Update::restart(const std::string& file) {
        const auto dir = Internal::get_directory();
        const auto zip = file.empty() ? std::filesystem::path() : dir / file;
        const auto src = file.empty() ? std::filesystem::path() : dir / "extracted";
        if (!Internal::launch(src, zip, dir / "pending.json")) return false;
        Engine::Core::get_singleton() -> shutdown();
        return true;
    }

    void Update::apply() {
        if (is_dev_build()) {
            Internal::log("warn", "this is a development build, nothing to update");
            return;
        }
        if (applying.exchange(true)) {
            Internal::log("warn", "an update is already in progress");
            return;
        }

        Internal::log("sbox", "checking for updates...");
        Tool::Thread::create([](Tool::Thread*) {
            auto fail = [](const std::string& message) {
                Internal::log("error", fmt::format("update failed ~ {}", message));
                applying.store(false);
            };
            const Status status = get_status();
            const Release& release = status.release;
            if (release.tag.empty() && status.kit_tag.empty()) return fail("could not reach GitHub");
            if (!status.sandbox_old && !status.kit_old) {
                Internal::log("sbox", fmt::format("already up to date ~ {}", status.current));
                applying.store(false);
                return;
            }

            std::string file;
            if (status.sandbox_old) {
                if (release.asset_name.empty() || release.asset_url.empty()) return fail(fmt::format("no {} {} download in release {}", Internal::get_system(), Tool::get_platform(), release.tag));
                file = release.asset_name;

                const Pending pending = get_pending();
                if (pending.tag != release.tag || pending.file != release.asset_name) {
                    Internal::log("sbox", fmt::format("downloading {}...", release.tag));
                    try {
                        int step = 0;
                        download(release, [&](uint64_t received) {
                            const int now = release.size > 0 ? static_cast<int>(std::min<uint64_t>(received * 4 / release.size, 4)) : 0;
                            if (now <= step) return;
                            step = now;
                            Internal::log("sbox", fmt::format("downloading {} ~ {}%", release.tag, step * 25));
                        });
                    }
                    catch (const std::exception& ex) { return fail(ex.what()); }
                }
                Internal::log("sbox", "extracting update...");
                if (!extract(file)) return fail("extraction failed, run `update` again");
            }
            Internal::log("sbox", status.sandbox_old ? fmt::format("restarting into {}...", release.tag) : fmt::format("restarting to apply Vital.kit {}...", status.kit_tag));
            if (!restart(file)) return fail("could not start the updater");
        });
    }


    // Misc //
    #if !defined(VSDK_Client)
    void Update::watch() {
        if (timer || is_dev_build()) return;
        check();
        timer = Tool::Timer::create([](Tool::Timer*, int) { check(); }, check_interval_ms, 0);
    }

    void Update::halt() {
        if (!timer) return;
        timer -> stop();
        timer = nullptr;
    }

    void Update::check() {
        if (is_dev_build() || applying.load() || checking.exchange(true)) return;
        Tool::Thread::create([](Tool::Thread*) {
            const Status status = get_status();
            get_pending();

            std::string sandbox_notice, kit_notice;
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (status.sandbox_old && announced_sandbox != status.release.tag) {
                    announced_sandbox = status.release.tag;
                    sandbox_notice = fmt::format("new Vital.sandbox version available ~ {} (running {}), type `update` to install it: {}", status.release.tag, status.current, sandbox_releases);
                }
                if (status.kit_old && announced_kit != status.kit_tag) {
                    announced_kit = status.kit_tag;
                    kit_notice = fmt::format("new Vital.kit version available ~ {} (running {}), it is applied on the next restart", status.kit_tag, status.kit_local);
                }
            }
            if (!sandbox_notice.empty()) Internal::log("warn", sandbox_notice);
            if (!kit_notice.empty()) Internal::log("warn", kit_notice);
            checking.store(false);
        });
    }
    #endif
}
