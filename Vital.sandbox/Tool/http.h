/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Tool: http.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: HTTP Tools
 ----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Tool/log.h>


////////////////////////
// Vital: Tool: HTTP //
////////////////////////

namespace Vital::Tool::HTTP {
    using http_headers = std::vector<std::string>;
    inline constexpr size_t DEFAULT_MAX_BODY = 64ull * 1024 * 1024;
    inline constexpr size_t DEFAULT_MAX_DOWNLOAD = 1024ull * 1024 * 1024;

    // Holds one of the limited request slots. The constructor throws when too many requests
    // are already running, and the slot is released automatically when the object is destroyed
    struct Slot {
        static constexpr int max_inflight = 64;
        inline static std::atomic<int> inflight { 0 };

        Slot() {
            if (inflight.fetch_add(1) >= max_inflight) {
                inflight.fetch_sub(1);
                throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "too many concurrent requests");
            }
        }
        ~Slot() { inflight.fetch_sub(1); }
        Slot(const Slot&) = delete;
        Slot& operator=(const Slot&) = delete;
    };
    
    inline httplib::Client make_client(const std::string& url, std::string& out_path, int connect_timeout = 10, int timeout = 30, bool follow_redirects = true) {
        size_t protocol_end = url.find("://");
        if (protocol_end == std::string::npos) throw Tool::Log::fetch("invalid-argument", Tool::Log::Type::error, "url missing protocol scheme");
        std::string scheme = url.substr(0, protocol_end);
        std::string rest = url.substr(protocol_end + 3);
        size_t path_start = rest.find("/");
        size_t port_pos = rest.find(":");
        std::string host_part = (path_start != std::string::npos) ? rest.substr(0, path_start) : rest;
        out_path = (path_start != std::string::npos) ? rest.substr(path_start) : "/";
        int port;
        std::string host;
        if (port_pos != std::string::npos && (path_start == std::string::npos || port_pos < path_start)) {
            host = host_part.substr(0, port_pos);
            try { port = std::stoi(host_part.substr(port_pos + 1)); }
            catch (const std::exception&) { throw Tool::Log::fetch("invalid-argument", Tool::Log::Type::error, "url contains malformed port number"); }
        }
        else {
            host = host_part;
            port = (scheme == "https") ? 443 : 80;
        }
        httplib::Client cli = (scheme == "https") ? httplib::Client(fmt::format("{}://{}:{}", scheme, host, port)) : httplib::Client(host, port);
        cli.set_connection_timeout(connect_timeout, 0);
        cli.set_read_timeout(timeout, 0);
        cli.set_follow_location(follow_redirects);
        return cli;
    }

    inline httplib::Headers make_headers(const http_headers& headers, std::string* out_content_type = nullptr) {
        httplib::Headers result;
        result.insert({ "User-Agent", fmt::format("Vital.sandbox/{}", Tool::Version::get("sdk")) });
        for (const auto& h : headers) {
            size_t colon_pos = h.find(":");
            if (colon_pos == std::string::npos) continue;
            std::string key = h.substr(0, colon_pos);
            std::string value = h.substr(colon_pos + 1);
            size_t value_start = value.find_first_not_of(" \t");
            if (value_start != std::string::npos) value = value.substr(value_start);
            if (out_content_type && (key == "Content-Type" || key == "content-type")) *out_content_type = value;
            else result.insert({key, value});
        }
        return result;
    }

    inline bool stream(const std::string& url, const http_headers& headers, int timeout, bool follow_redirects, const std::atomic<bool>* cancelled, size_t max_bytes, const std::function<bool(const char*, size_t)>& sink) {
        std::string path;
        auto cli = make_client(url, path, 10, timeout, follow_redirects);
        auto httplib_headers = make_headers(headers);
        size_t received = 0;
        bool exceeded = false;
        httplib::ResponseHandler on_response = [&](const httplib::Response& res) {
            if (res.status != 200 || !res.has_header("Content-Length")) return true;
            try { exceeded = std::stoull(res.get_header_value("Content-Length")) > max_bytes; }
            catch (const std::exception&) { exceeded = true; }
            return !exceeded;
        };
        httplib::ContentReceiver on_data = [&](const char* data, size_t len) {
            if (cancelled && cancelled -> load()) return false;
            if (len > max_bytes - received) { exceeded = true; return false; }
            received += len;
            return sink(data, len);
        };
        auto res = cli.Get(path.c_str(), httplib_headers, on_response, on_data);
        if (exceeded) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("response exceeds {} byte limit", max_bytes));
        if (!res) {
            if (res.error() == httplib::Error::Canceled) return false;
            throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, httplib::to_string(res.error()));
        }
        if (res -> status != 200) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, Tool::to_std_string(res -> status));
        return true;
    }

    inline std::string get(const std::string& url, const http_headers& headers = {}, int timeout = 60, bool follow_redirects = true, const std::atomic<bool>* cancelled = nullptr, size_t max_bytes = DEFAULT_MAX_BODY) {
        std::string buffer;
        if (!stream(url, headers, timeout, follow_redirects, cancelled, max_bytes, [&buffer](const char* data, size_t len) { buffer.append(data, len); return true; })) return "";
        return buffer;
    }

    inline bool download(const std::string& url, const std::string& dest_path, size_t max_bytes, const http_headers& headers = {}, int timeout = 60, const std::atomic<bool>* cancelled = nullptr) {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(dest_path).parent_path(), ec);
        std::ofstream out(dest_path, std::ios::binary | std::ios::trunc);
        if (!out) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "cannot open output file");
        bool write_failed = false;
        const bool completed = stream(url, headers, timeout, true, cancelled, max_bytes, [&](const char* data, size_t len) {
            out.write(data, static_cast<std::streamsize>(len));
            write_failed = !out;
            return !write_failed;
        });
        out.close();
        if (write_failed || out.fail()) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "failed to write output file");
        return completed;
    }

    inline std::string post(const std::string& url, const std::string& body, const http_headers& headers = {}, int timeout = 60) {
        std::string path;
        auto cli = make_client(url, path, 10, timeout, false);
        std::string content_type = "application/json";
        auto httplib_headers = make_headers(headers, &content_type);
        auto res = cli.Post(path.c_str(), httplib_headers, body.c_str(), body.size(), content_type.c_str());
        if (!res) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, httplib::to_string(res.error()));
        if (res -> status != 200) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, Tool::to_std_string(res -> status));
        return res -> body;
    }

    inline std::string del(const std::string& url, const std::string& body, const http_headers& headers = {}, int timeout = 60) {
        std::string path;
        auto cli = make_client(url, path, 10, timeout, false);
        std::string content_type = "application/json";
        auto httplib_headers = make_headers(headers, &content_type);
        auto res = cli.Delete(path.c_str(), httplib_headers, body.c_str(), body.size(), content_type.c_str());
        if (!res) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, httplib::to_string(res.error()));
        if (res -> status != 200) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, Tool::to_std_string(res -> status));
        return res -> body;
    }

    class Server {
        private:
            std::unique_ptr<httplib::Server> server;
            std::thread thread;
            std::atomic<bool> running { false };
            std::string bind_address = "127.0.0.1";
            int port = 0;
            std::string label = "HTTP";
        public:
            Server() = default;
            ~Server() { stop(); }
            Server(const Server&) = delete;
            Server& operator=(const Server&) = delete;

            bool is_running() const { 
                return running.load();
            }

            void set_bind_address(const std::string& address) { 
                bind_address = address;
            }

            void set_port(int p) { 
                port = p;
            }

            void set_label(const std::string& l) { 
                label = l;
            }

            int get_port() const { 
                return port;
            }

            std::string get_url(const std::string& path = "") const {
                std::string base = fmt::format("http://{}:{}", bind_address, port);
                if (path.empty()) return base;
                return path.front() == '/' ? fmt::format("{}{}", base, path) : fmt::format("{}/{}", base, path);
            }
        private:
            bool is_port_taken(int check_port) const {
                const std::string probe_host = (bind_address == "0.0.0.0") ? "127.0.0.1" : bind_address;
                httplib::Client probe(probe_host, check_port);
                probe.set_connection_timeout(0, 200000);
                probe.set_read_timeout(0, 200000);
                auto res = probe.Get("/");
                return res.error() == httplib::Error::Success;
            }
        public:
            template<typename Handler>
            void get(const std::string& pattern, Handler handler) {
                if (!server) server = std::make_unique<httplib::Server>();
                server -> Get(pattern, std::move(handler));
            }
            
            void set_filter(std::function<bool(const std::string&)> allow) {
                if (!server) server = std::make_unique<httplib::Server>();
                server -> set_pre_routing_handler([allow](const httplib::Request& req, httplib::Response& res) {
                    if (allow(req.path)) return httplib::Server::HandlerResponse::Unhandled;
                    res.status = 404;
                    res.set_content("Not found", "text/plain");
                    return httplib::Server::HandlerResponse::Handled;
                });
            }

            void add_mount(const std::string& prefix, const std::string& directory) {
                if (!server) server = std::make_unique<httplib::Server>();
                server -> set_mount_point(prefix, directory);
                server -> set_file_request_handler([](const httplib::Request& req, httplib::Response& res) {
                    if (req.path.rfind("/resources/", 0) != 0) return;
                    res.set_header("Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
                    res.set_header("Pragma", "no-cache");
                });
            }
    
            bool start(bool random_port = false) {
                if (running.load()) return true;
                if (!server) server = std::make_unique<httplib::Server>();

                if (random_port) {
                    int bound_port = server -> bind_to_any_port(bind_address);
                    if (bound_port <= 0) {
                        Tool::log("error", label, "HTTP server failed to bind — no available port");
                        return false;
                    }
                    port = bound_port;
                }
                else {
                    if (is_port_taken(port)) {
                        Tool::log("error", label, fmt::format("HTTP server failed to bind port {} — already in use", port));
                        return false;
                    }
                    if (!server -> bind_to_port(bind_address, port)) {
                        Tool::log("error", label, fmt::format("HTTP server failed to bind port {}", port));
                        return false;
                    }
                }

                running.store(true);
                thread = std::thread([this]() {
                    Tool::log("sbox", label, fmt::format("HTTP server starting on port {}", port));
                    server -> listen_after_bind();
                    Tool::log("sbox", label, "HTTP server stopped");
                });
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                Tool::log("sbox", label, fmt::format("HTTP server running on port {}", port));
                return true;
            }

            void stop() {
                if (!running.load()) return;
                running.store(false);
                if (server) server -> stop();
                if (thread.joinable()) thread.join();
                server.reset();
            }
    };
}